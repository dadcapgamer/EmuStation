/* video.c - core frames to the screen.
 *
 * The core (on the emulation thread, see emu_thread.c) writes each frame into the back one of two
 * CPU buffers; video_publish() makes it the front one. The main thread uploads the front buffer to
 * the GPU only when a new frame arrived, into the one texture the current filter needs:
 *   - Nearest / Bilinear: copied to a streaming texture at the core's size.
 *   - Sharp bilinear: pre-scaled k times with nearest filtering on the CPU into a larger streaming
 *     texture, which the GPU then scales with bilinear: crisp pixels, no shimmer, no shader. (It
 *     used to pre-scale into a render target, but switching render targets every frame stalls
 *     SDL's GXM backend on the Vita.)
 * Screen effects (scanlines, LCD grid) are drawn over the game as tiny pattern textures with one
 * texel row (or column) per game line, stretched over the game image with bilinear filtering, so
 * they follow the game's lines at any size, rotation included.
 * No SDL call ever happens on the emulation thread. */
#include "runner.h"
#include "../common/settings.h"
#include "../common/util.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

uint32_t g_frame_hash;

static SDL_PixelFormatEnum sdl_format(enum retro_pixel_format f) {
    /* 0RGB1555 is converted to RGB565 on arrival: GXM's SDL backend has no 1555 texture format. */
    return f == RETRO_PIXEL_FORMAT_XRGB8888 ? SDL_PIXELFORMAT_RGB888 : SDL_PIXELFORMAT_RGB565;
}

static int bpp_of(const Runner *r) { return r->fmt == RETRO_PIXEL_FORMAT_XRGB8888 ? 4 : 2; }

/* Main thread, with the emulation thread paused (or not started). */
void video_init(Runner *r) {
    SDL_Renderer *ren = as_gfx_renderer();
    if (!r->video_lock) r->video_lock = SDL_CreateMutex();
    int w = MAX((int)r->av.geometry.max_width, 16), h = MAX((int)r->av.geometry.max_height, 16);
    size_t cap = (size_t)w * h * 4;
    if (cap > r->fbuf_cap) {
        for (int i = 0; i < 2; i++) { free(r->fbuf[i]); r->fbuf[i] = calloc(1, cap); }
        r->fbuf_cap = (r->fbuf[0] && r->fbuf[1]) ? cap : 0;
    }
    if (!r->fb_w) { r->fb_w = r->av.geometry.base_width; r->fb_h = r->av.geometry.base_height; }
    r->av_changed = false;
    if (r->tex && w == r->tex_w && h == r->tex_h) return;
    if (r->tex) SDL_DestroyTexture(r->tex);
    r->tex = SDL_CreateTexture(ren, sdl_format(r->fmt), SDL_TEXTUREACCESS_STREAMING, w, h);
    if (!r->tex) LOG("video texture %dx%d: %s", w, h, SDL_GetError());
    r->tex_w = w;
    r->tex_h = h;
    r->uploaded_mode = 0;
}

static void convert_1555(uint16_t *dst, const uint16_t *src, unsigned w) {
    for (unsigned x = 0; x < w; x++) {
        uint16_t p = src[x];
        dst[x] = (uint16_t)(((p & 0x7FE0) << 1) | ((p & 0x0200) >> 4) | (p & 0x1F));
    }
}

/* Core callback (emulation thread): one copy into the back buffer, packed, in our texture format. */
void video_refresh(const void *data, unsigned w, unsigned h, size_t pitch) {
    Runner *r = &g_run;
    if (!data) { r->frames_skipped++; r->null_total++; return; }   /* NULL = duplicate or skipped frame */
    int bpp = bpp_of(r), b = r->front ^ 1;
    size_t row = (size_t)w * bpp;
    if (!r->fbuf[b] || row * h > r->fbuf_cap) return;   /* bigger than announced: wait for video_init */
    if ((r->frame_seq & 31) == 0) g_frame_hash = fnv1a(data, pitch * (h / 2));   /* log only */
    const uint8_t *src = data;
    uint8_t *dst = r->fbuf[b];
    for (unsigned y = 0; y < h; y++, src += pitch, dst += row) {
        if (r->fmt == RETRO_PIXEL_FORMAT_0RGB1555) convert_1555((uint16_t *)dst, (const uint16_t *)src, w);
        else memcpy(dst, src, row);
    }
    r->fbuf_w[b] = (int)w;
    r->fbuf_h[b] = (int)h;
    r->back_ready = true;
}

/* After each core.run() (emulation thread): the new frame, if any, becomes the front buffer. */
void video_publish(Runner *r) {
    if (!r->back_ready) return;
    r->back_ready = false;
    SDL_LockMutex(r->video_lock);
    r->front ^= 1;
    r->frame_seq++;
    SDL_UnlockMutex(r->video_lock);
}

/* Nearest-neighbour upscale by k of the front buffer into r->sharp_tex (main thread, video lock held). */
static bool sharp_fill(Runner *r, const uint8_t *src, int fw, int fh, int k) {
    SDL_Renderer *ren = as_gfx_renderer();
    int bpp = bpp_of(r);
    int sw = fw * k, sh = fh * k;
    if (sw > 4096 || sh > 4096) return false;
    if (!r->sharp_tex || sw > r->sharp_w || sh > r->sharp_h) {
        if (r->sharp_tex) SDL_DestroyTexture(r->sharp_tex);
        r->sharp_w = MAX(sw, r->sharp_w); r->sharp_h = MAX(sh, r->sharp_h);
        r->sharp_tex = SDL_CreateTexture(ren, sdl_format(r->fmt), SDL_TEXTUREACCESS_STREAMING, r->sharp_w, r->sharp_h);
        if (!r->sharp_tex) { r->sharp_w = r->sharp_h = 0; return false; }
        SDL_SetTextureScaleMode(r->sharp_tex, SDL_ScaleModeLinear);
    }
    void *pixels;
    int tpitch;
    SDL_Rect rect = { 0, 0, sw, sh };
    if (SDL_LockTexture(r->sharp_tex, &rect, &pixels, &tpitch) != 0) return false;
    uint8_t *dst = pixels;
    for (int y = 0; y < fh; y++, src += (size_t)fw * bpp) {
        uint8_t *row = dst;
        if (bpp == 2) {
            const uint16_t *s16 = (const uint16_t *)src;
            if (k == 2) {   /* the common cases write two or three pixels per step */
                uint32_t *d32 = (uint32_t *)row;
                for (int x = 0; x < fw; x++) { uint32_t p = s16[x]; d32[x] = p | (p << 16); }
            } else if (k == 3) {
                uint16_t *d = (uint16_t *)row;
                for (int x = 0; x < fw; x++, d += 3) { uint16_t p = s16[x]; d[0] = p; d[1] = p; d[2] = p; }
            } else {
                uint16_t *d = (uint16_t *)row;
                for (int x = 0; x < fw; x++) { uint16_t p = s16[x]; for (int i = 0; i < k; i++) *d++ = p; }
            }
        } else {
            const uint32_t *s32 = (const uint32_t *)src;
            uint32_t *d = (uint32_t *)row;
            for (int x = 0; x < fw; x++) { uint32_t p = s32[x]; for (int i = 0; i < k; i++) *d++ = p; }
        }
        dst += tpitch;
        for (int i = 1; i < k; i++, dst += tpitch) memcpy(dst, row, (size_t)sw * bpp);
    }
    SDL_UnlockTexture(r->sharp_tex);
    return true;
}

/* Copy of the front buffer into r->tex (main thread, video lock held). */
static bool tex_fill(Runner *r, const uint8_t *src, int fw, int fh) {
    if (!r->tex || fw > r->tex_w || fh > r->tex_h) return false;
    void *pixels;
    int tpitch;
    SDL_Rect rect = { 0, 0, fw, fh };
    if (SDL_LockTexture(r->tex, &rect, &pixels, &tpitch) != 0) return false;
    size_t row = (size_t)fw * bpp_of(r);
    uint8_t *dst = pixels;
    for (int y = 0; y < fh; y++, src += row, dst += tpitch) memcpy(dst, src, row);
    SDL_UnlockTexture(r->tex);
    return true;
}

/* Works out where the game image goes for the current aspect/scale settings. */
static void dest_rect(Runner *r, SDL_FRect *d);

/* Screen effect patterns. Each game line is FX_SUB texels, darkest at its last one, so with bilinear
 * filtering the dark band sits between lines and fades into them. Rebuilt only when the effect, its
 * strength or the game's resolution changes. */
#define FX_SUB 4
static SDL_Texture *fx_pattern(int lines, bool vertical, const float *alpha) {
    SDL_Renderer *ren = as_gfx_renderer();
    int n = lines * FX_SUB, w = vertical ? 2 : n, h = vertical ? n : 2;
    SDL_Texture *t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h);
    if (!t) return NULL;
    uint32_t *px = malloc((size_t)w * h * 4);
    if (!px) { SDL_DestroyTexture(t); return NULL; }
    for (int i = 0; i < n; i++) {
        uint32_t v = (uint32_t)(alpha[i % FX_SUB] * 255.f + 0.5f) << 24;   /* black, see-through */
        if (vertical) { px[i * 2] = px[i * 2 + 1] = v; }
        else { px[i] = px[n + i] = v; }
    }
    SDL_UpdateTexture(t, NULL, px, w * 4);
    free(px);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
    return t;
}

static void fx_free(Runner *r) {
    if (r->fx_rows) SDL_DestroyTexture(r->fx_rows);
    if (r->fx_cols) SDL_DestroyTexture(r->fx_cols);
    r->fx_rows = r->fx_cols = NULL;
    memset(r->fx_key, 0, sizeof(r->fx_key));
}

/* Draws the screen effect over the game image (dd and angle as the game was drawn). */
static void fx_draw(Runner *r, const SDL_FRect *dd, double angle, uint8_t a) {
    int fx = settings_get("display.effect", r->sys->id);   /* 0 off, 1 scanlines, 2 LCD grid */
    if (!fx || !r->fb_w || !r->fb_h) return;
    int pw = settings_get("display.effect_strength", r->sys->id);
    if (r->fx_key[0] != fx || r->fx_key[1] != pw || r->fx_key[2] != r->fb_w || r->fx_key[3] != r->fb_h) {
        fx_free(r);
        static const float scan[3] = { 0.35f, 0.55f, 0.75f }, grid[3] = { 0.3f, 0.45f, 0.65f };
        float s = fx == 1 ? scan[pw] : grid[pw];
        float rows[FX_SUB], cols[FX_SUB] = { 0, 0, 0, s };
        if (fx == 1) { rows[0] = 0; rows[1] = 0; rows[2] = s * 0.5f; rows[3] = s; }
        else { rows[0] = 0; rows[1] = 0; rows[2] = 0; rows[3] = s; }
        r->fx_rows = fx_pattern(r->fb_h, true, rows);
        if (fx == 2) r->fx_cols = fx_pattern(r->fb_w, false, cols);
        r->fx_key[0] = fx; r->fx_key[1] = pw; r->fx_key[2] = r->fb_w; r->fx_key[3] = r->fb_h;
    }
    SDL_Renderer *ren = as_gfx_renderer();
    if (r->fx_rows) { SDL_SetTextureAlphaMod(r->fx_rows, a); SDL_RenderCopyExF(ren, r->fx_rows, NULL, dd, angle, NULL, SDL_FLIP_NONE); }
    if (r->fx_cols) { SDL_SetTextureAlphaMod(r->fx_cols, a); SDL_RenderCopyExF(ren, r->fx_cols, NULL, dd, angle, NULL, SDL_FLIP_NONE); }
}

static void dest_rect(Runner *r, SDL_FRect *d) {
    const char *sid = r->sys->id;
    int aspect = settings_get("display.aspect", sid);
    int scale = settings_get("display.scale", sid);
    float fw = (float)r->fb_w, fh = (float)r->fb_h;
    bool rot = r->rotation & 1;
    float ar;
    switch (aspect) {
    case 1: ar = 4.0f / 3.0f; break;
    case 2: ar = fw / fh; break;
    case 3: ar = (float)SCREEN_W / SCREEN_H; break;
    default: ar = r->av.geometry.aspect_ratio > 0 ? r->av.geometry.aspect_ratio : fw / fh; break;
    }
    if (rot && aspect != 3) { ar = 1.0f / ar; float t = fw; fw = fh; fh = t; }
    float w, h;
    if (aspect == 3) { w = SCREEN_W; h = SCREEN_H; }
    else if (scale == 1) {
        int k = (int)(SCREEN_H / fh);
        if (k < 1) k = 1;
        h = fh * k;
        w = (aspect == 2) ? fw * k : roundf(h * ar);
        if (w > SCREEN_W) { w = SCREEN_W; }
    } else {
        h = SCREEN_H;
        w = h * ar;
        if (w > SCREEN_W) { w = SCREEN_W; h = w / ar; }
    }
    d->w = roundf(w);
    d->h = roundf(h);
    d->x = roundf((SCREEN_W - d->w) * 0.5f);
    d->y = roundf((SCREEN_H - d->h) * 0.5f);
}

void video_draw(Runner *r, float alpha) {
    if (r->av_changed) video_init(r);   /* the caller paused emulation around this (runner_main.c) */
    if (!r->video_lock || !r->fbuf[0]) return;
    SDL_Renderer *ren = as_gfx_renderer();
    int filter = settings_get("display.filter", r->sys->id); /* 0 sharp, 1 nearest, 2 linear */

    /* take the newest frame: upload it once, into whichever texture this filter draws from */
    SDL_LockMutex(r->video_lock);
    int f = r->front, fw = r->fbuf_w[f], fh = r->fbuf_h[f];
    if (fw && fh) { r->fb_w = fw; r->fb_h = fh; }
    SDL_FRect d;
    dest_rect(r, &d);
    bool integer_fit = r->fb_h && fmodf(d.h, (float)((r->rotation & 1) ? r->fb_w : r->fb_h)) == 0;
    int k = 0;
    if (filter == 0 && !integer_fit && r->fb_h)
        k = MAX(2, (int)floorf(((r->rotation & 1) ? d.w : d.h) / r->fb_h));   /* whole-number prescale */
    int mode = k ? 2 : 1;
    if (fw && fh && (r->uploaded_seq != r->frame_seq || r->uploaded_mode != mode || (mode == 2 && r->sharp_k != k))) {
        bool ok = mode == 2 ? sharp_fill(r, r->fbuf[f], fw, fh, k) : tex_fill(r, r->fbuf[f], fw, fh);
        if (!ok && mode == 2) { mode = 1; ok = tex_fill(r, r->fbuf[f], fw, fh); }
        if (ok) { r->uploaded_seq = r->frame_seq; r->uploaded_mode = mode; r->sharp_k = mode == 2 ? k : 0; }
    }
    SDL_UnlockMutex(r->video_lock);
    if (!r->uploaded_mode) return;

    uint8_t a = (uint8_t)CLAMP(alpha * 255, 0, 255);
    double angle = r->rotation * -90.0;
    SDL_FRect dd = d;
    if (r->rotation & 1) { /* RenderCopyEx rotates around the centre of the unrotated rect */
        dd.w = d.h; dd.h = d.w;
        dd.x = d.x + (d.w - dd.w) * 0.5f; dd.y = d.y + (d.h - dd.h) * 0.5f;
    }
    if (r->uploaded_mode == 2) {
        SDL_Rect ssrc = { 0, 0, r->fb_w * r->sharp_k, r->fb_h * r->sharp_k };
        SDL_SetTextureBlendMode(r->sharp_tex, SDL_BLENDMODE_BLEND);
        SDL_SetTextureAlphaMod(r->sharp_tex, a);
        SDL_RenderCopyExF(ren, r->sharp_tex, &ssrc, &dd, angle, NULL, SDL_FLIP_NONE);
        fx_draw(r, &dd, angle, a);
        return;
    }
    SDL_Rect src = { 0, 0, r->fb_w, r->fb_h };
    SDL_SetTextureScaleMode(r->tex, filter == 2 ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
    SDL_SetTextureBlendMode(r->tex, SDL_BLENDMODE_BLEND);
    SDL_SetTextureAlphaMod(r->tex, a);
    SDL_RenderCopyExF(ren, r->tex, &src, &dd, angle, NULL, SDL_FLIP_NONE);
    fx_draw(r, &dd, angle, a);
}

uint8_t *video_snapshot(Runner *r, int *w, int *h) {
    /* Built on the CPU from the newest frame (emulation paused). Reading pixels back from the GPU
     * (SDL_RenderReadPixels) returns garbage on the Vita's GXM backend. */
    if (!r->fbuf[0]) return NULL;
    int f = r->front, fw = r->fbuf_w[f], fh = r->fbuf_h[f];
    const uint8_t *fb = r->fbuf[f];
    if (!fw || !fh) return NULL;
    uint8_t *px = malloc((size_t)fw * fh * 4);
    if (!px) return NULL;
    bool x8888 = r->fmt == RETRO_PIXEL_FORMAT_XRGB8888;
    for (int i = 0; i < fw * fh; i++) {
        uint8_t *o = px + i * 4;
        if (x8888) {
            uint32_t p = ((const uint32_t *)fb)[i];
            o[0] = (uint8_t)(p >> 16); o[1] = (uint8_t)(p >> 8); o[2] = (uint8_t)p;
        } else {
            uint16_t p = ((const uint16_t *)fb)[i]; /* RGB565 */
            o[0] = (uint8_t)(((p >> 11) & 31) * 255 / 31);
            o[1] = (uint8_t)(((p >> 5) & 63) * 255 / 63);
            o[2] = (uint8_t)((p & 31) * 255 / 31);
        }
        o[3] = 255;
    }
    *w = fw;
    *h = fh;
    return px;
}

void video_shutdown(Runner *r) {
    if (r->tex) SDL_DestroyTexture(r->tex);
    if (r->sharp_tex) SDL_DestroyTexture(r->sharp_tex);
    r->tex = r->sharp_tex = NULL;
    r->sharp_w = r->sharp_h = r->sharp_k = 0;
    fx_free(r);
    for (int i = 0; i < 2; i++) { free(r->fbuf[i]); r->fbuf[i] = NULL; }
    r->fbuf_cap = 0;
    if (r->video_lock) SDL_DestroyMutex(r->video_lock);
    r->video_lock = NULL;
}
