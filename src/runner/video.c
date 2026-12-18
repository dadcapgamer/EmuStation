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
 * Screen effects are drawn over the game as tiny pattern textures, one for rows and one for
 * columns, stretched over the game image so they follow its lines at any size, rotation included.
 * Scanlines and LCD grid darken with black; LCD3x and CRT multiply the picture by coloured
 * stripes, with the game drawn a second time (added) underneath to win back the brightness.
 * Both CRTs add a glow: a tiny, blurred copy of the frame made on the CPU (bright parts only) and
 * added over the picture, so highlights bloom into the scanline gaps.
 * CRT (TV) draws everything (game and patterns) as a grid of triangles bowed outward, so the
 * picture bulges like a tube, with rounded, darker corners; its mask is a 2D slot mask and the
 * game is drawn twice, half a pixel apart, to soften it side to side.
 * Colour (GBA screen, or a tint by brightness) is a lookup table applied to each frame as it uploads.
 * LCD ghosting keeps the previous frame in a second texture and draws it faintly over the new one.
 * All of it is plain SDL drawing: no GPU programs of our own.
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
static void colour_build(Runner *r, int mode);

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
    if (r->tex_prev) SDL_DestroyTexture(r->tex_prev);
    r->tex_prev = NULL;
    r->prev_ready = false;
    if (r->lut_mode) colour_build(r, r->lut_mode);   /* the pixel format may have changed */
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

/* Colour. Each output channel c is enc[c][ mix[c][R] + mix[c][G] + mix[c][B] ] with the shares
 * summing to 0-4095, so a frame costs a few table reads per pixel; RGB565 frames take one read
 * from a 65536-entry table built from the same function. The numbers are our own. */
#define MIX(r, c, i) ((r)->lut_mix + ((c) * 3 + (i)) * 256)

static void colour_free(Runner *r) {
    free(r->lut565); free(r->lut_mix); free(r->lut_enc);
    r->lut565 = NULL; r->lut_mix = NULL; r->lut_enc = NULL;
    r->lut_mode = 0;
}

static inline uint32_t colour_px(const Runner *r, int R, int G, int B) {
    uint32_t o = 0;
    for (int c = 0; c < 3; c++) {
        int sum = MIX(r, c, 0)[R] + MIX(r, c, 1)[G] + MIX(r, c, 2)[B];
        o = (o << 8) | r->lut_enc[c * 4096 + (sum > 4095 ? 4095 : sum)];
    }
    return o;   /* 0x00RRGGBB */
}

static void colour_build(Runner *r, int mode) {
    colour_free(r);
    if (mode < 1 || mode > 7) return;
    r->lut_mix = malloc(9 * 256 * sizeof(uint16_t));
    r->lut_enc = malloc(3 * 4096);
    if (!r->lut_mix || !r->lut_enc) { colour_free(r); return; }
    if (mode == 1) {
        /* GBA screen: the unlit LCD shows midtones darker (a steeper gamma) and lets each colour
         * bleed a little into the others, so colours come out softer. */
        static const float m[3][3] = { { 0.80f, 0.17f, 0.03f }, { 0.10f, 0.76f, 0.14f }, { 0.06f, 0.16f, 0.78f } };
        for (int v = 0; v < 256; v++) {
            float lin = powf(v / 255.f, 2.6f) * 4095.f * 0.97f;
            for (int c = 0; c < 3; c++)
                for (int i = 0; i < 3; i++) MIX(r, c, i)[v] = (uint16_t)(m[c][i] * lin + 0.5f);
        }
        for (int x = 0; x < 4096; x++) {
            uint8_t e = (uint8_t)(powf(x / 4095.f, 1.f / 2.2f) * 255.f + 0.5f);
            r->lut_enc[x] = r->lut_enc[4096 + x] = r->lut_enc[8192 + x] = e;
        }
    } else {
        /* Tints: brightness mapped onto a ramp of four colours, blended between them, darkest first */
        static const float w[3] = { 0.299f, 0.587f, 0.114f };
        static const uint8_t tints[6][4][3] = {
            { { 15, 56, 15 }, { 48, 98, 48 }, { 139, 172, 15 }, { 155, 188, 15 } },      /* Game Boy green */
            { { 32, 32, 28 }, { 84, 88, 70 }, { 148, 156, 122 }, { 200, 208, 176 } },    /* Game Boy Pocket */
            { { 0, 36, 48 }, { 0, 98, 112 }, { 40, 168, 160 }, { 130, 226, 206 } },      /* Game Boy Light */
            { { 0, 0, 0 }, { 90, 0, 0 }, { 180, 10, 10 }, { 255, 40, 30 } },             /* Red on black */
            { { 34, 22, 12 }, { 104, 74, 46 }, { 178, 144, 104 }, { 240, 220, 186 } },   /* Sepia */
            { { 0, 0, 0 }, { 85, 85, 85 }, { 170, 170, 170 }, { 255, 255, 255 } },       /* Greyscale */
        };
        const uint8_t (*pal)[3] = tints[mode - 2];
        for (int v = 0; v < 256; v++)
            for (int c = 0; c < 3; c++)
                for (int i = 0; i < 3; i++) MIX(r, c, i)[v] = (uint16_t)(w[i] * v * 4095.f / 255.f + 0.5f);
        for (int x = 0; x < 4096; x++) {
            float t = x / 4095.f * 3.f;
            int k = t >= 3.f ? 2 : (int)t;
            float f = t - k;
            for (int c = 0; c < 3; c++) r->lut_enc[c * 4096 + x] = (uint8_t)(pal[k][c] + (pal[k + 1][c] - pal[k][c]) * f + 0.5f);
        }
    }
    if (r->fmt != RETRO_PIXEL_FORMAT_XRGB8888) {
        r->lut565 = malloc(65536 * sizeof(uint16_t));
        if (!r->lut565) { colour_free(r); return; }
        for (int p = 0; p < 65536; p++) {
            int R = ((p >> 11) & 31) * 255 / 31, G = ((p >> 5) & 63) * 255 / 63, B = (p & 31) * 255 / 31;
            uint32_t o = colour_px(r, R, G, B);
            r->lut565[p] = (uint16_t)(((o >> 8) & 0xF800) | ((o >> 5) & 0x07E0) | ((o >> 3) & 0x001F));
        }
    }
    r->lut_mode = mode;
}

/* One row of the frame through the colour tables, in the texture's format. */
static void colour_row(const Runner *r, void *dst, const void *src, int w) {
    if (r->lut565) {
        const uint16_t *s = src; uint16_t *d = dst;
        for (int x = 0; x < w; x++) d[x] = r->lut565[s[x]];
    } else {
        const uint32_t *s = src; uint32_t *d = dst;
        for (int x = 0; x < w; x++) { uint32_t p = s[x]; d[x] = colour_px(r, (p >> 16) & 255, (p >> 8) & 255, p & 255); }
    }
}

static uint32_t g_row[4096];   /* one colour-converted row for sharp_fill */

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
        const uint8_t *rs = src;
        if (r->lut_mode && fw <= 4096) { colour_row(r, g_row, src, fw); rs = (const uint8_t *)g_row; }
        if (bpp == 2) {
            const uint16_t *s16 = (const uint16_t *)rs;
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
            const uint32_t *s32 = (const uint32_t *)rs;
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
    for (int y = 0; y < fh; y++, src += row, dst += tpitch) {
        if (r->lut_mode) colour_row(r, dst, src, fw);
        else memcpy(dst, src, row);
    }
    SDL_UnlockTexture(r->tex);
    return true;
}

/* Works out where the game image goes for the current aspect/scale settings. */
static void dest_rect(Runner *r, SDL_FRect *d);

/* Screen effect patterns: a texture two texels thick, n long, stretched along the game's rows
 * (vertical) or columns. Rebuilt only when the effect, its strength or the game's size changes. */
static SDL_Texture *fx_texture(const uint32_t *argb, int n, bool vertical, SDL_BlendMode blend, bool linear) {
    SDL_Renderer *ren = as_gfx_renderer();
    int w = vertical ? 2 : n, h = vertical ? n : 2;
    SDL_Texture *t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h);
    if (!t) return NULL;
    uint32_t *px = malloc((size_t)w * h * 4);
    if (!px) { SDL_DestroyTexture(t); return NULL; }
    for (int i = 0; i < n; i++) {
        if (vertical) { px[i * 2] = px[i * 2 + 1] = argb[i]; }
        else { px[i] = px[n + i] = argb[i]; }
    }
    SDL_UpdateTexture(t, NULL, px, w * 4);
    free(px);
    SDL_SetTextureBlendMode(t, blend);
    SDL_SetTextureScaleMode(t, linear ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
    return t;
}

/* Darkening pattern (scanlines, LCD grid): each game line is FX_SUB texels of see-through black,
 * darkest at its last one, so with bilinear filtering the dark band sits between lines. */
#define FX_SUB 4
static SDL_Texture *fx_pattern(int lines, bool vertical, const float *alpha) {
    int n = lines * FX_SUB;
    uint32_t *px = malloc((size_t)n * 4);
    if (!px) return NULL;
    for (int i = 0; i < n; i++) px[i] = (uint32_t)(alpha[i % FX_SUB] * 255.f + 0.5f) << 24;
    SDL_Texture *t = fx_texture(px, n, vertical, SDL_BLENDMODE_BLEND, true);
    free(px);
    return t;
}

static uint32_t fx_rgb(float r, float g, float b) {
    return 0xFF000000u | (uint32_t)(CLAMP(r, 0.f, 1.f) * 255.f + 0.5f) << 16 |
           (uint32_t)(CLAMP(g, 0.f, 1.f) * 255.f + 0.5f) << 8 | (uint32_t)(CLAMP(b, 0.f, 1.f) * 255.f + 0.5f);
}

/* Multiplying pattern of n texels from f(i): the picture is multiplied by its colour. */
static SDL_Texture *fx_mul(int n, bool vertical, bool linear, uint32_t (*f)(int i, const float *k), const float *k) {
    if (n < 1 || n > 4096) return NULL;
    uint32_t *px = malloc((size_t)n * 4);
    if (!px) return NULL;
    for (int i = 0; i < n; i++) px[i] = f(i, k);
    SDL_Texture *t = fx_texture(px, n, vertical, SDL_BLENDMODE_MOD, linear);
    free(px);
    return t;
}

#define FX_PI 3.14159265f
/* LCD3x (after Gigaherz's public-domain shader): each game pixel fades through red, green and blue
 * across its width (6 texels), and each line darkens towards its edges (4 texels).
 * k[0]: how bright the stripes stay (higher is subtler). */
static uint32_t lcd3x_col(int i, const float *k) {
    float a = 2.f * FX_PI * (i + 0.5f) / 6.f, b = k[0];
    return fx_rgb((b + sinf(a + FX_PI * 0.5f)) / (b + 1.f), (b + sinf(a + FX_PI * (0.5f - 2.f / 3.f))) / (b + 1.f),
                  (b + sinf(a + FX_PI * (0.5f - 4.f / 3.f))) / (b + 1.f));
}
static uint32_t lcd3x_row(int i, const float *k) {
    float v = (k[0] + sinf(2.f * FX_PI * (i + 0.5f) / 4.f)) / (k[0] + 1.f);
    return fx_rgb(v, v, v);
}
/* CRT: an aperture grille of red, green and blue stripes, one per screen pixel (k[0]: how much of
 * the other two colours each stripe lets through), and scanlines (k[0]: their depth). */
static uint32_t crt_col(int i, const float *k) {
    float m = k[0];
    return fx_rgb(i % 3 == 0 ? 1.f : m, i % 3 == 1 ? 1.f : m, i % 3 == 2 ? 1.f : m);
}
static uint32_t crt_row(int i, const float *k) {
    static const float prof[FX_SUB] = { 0.f, 0.f, 0.5f, 1.f };
    float v = 1.f - k[0] * prof[i % FX_SUB];
    return fx_rgb(v, v, v);
}

/* CRT (TV): a slot mask, one texel per screen pixel: red, green and blue columns (m: how much of
 * the other two each lets through) in cells broken by a darker row every 4, alternate cells offset. */
static SDL_Texture *slot_mask(int w, int h, float m, float gap) {
    if (w < 1 || h < 1 || w > 4096 || h > 4096) return NULL;
    uint32_t *px = malloc((size_t)w * h * 4);
    if (!px) return NULL;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int c = x % 3, g = (((y + ((x / 3) & 1) * 2) & 3) == 3);
            float v = g ? gap : 1.f;
            px[y * w + x] = fx_rgb((c == 0 ? 1.f : m) * v, (c == 1 ? 1.f : m) * v, (c == 2 ? 1.f : m) * v);
        }
    SDL_Texture *t = SDL_CreateTexture(as_gfx_renderer(), SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h);
    if (t) {
        SDL_UpdateTexture(t, NULL, px, w * 4);
        SDL_SetTextureBlendMode(t, SDL_BLENDMODE_MOD);
        SDL_SetTextureScaleMode(t, SDL_ScaleModeNearest);
    }
    free(px);
    return t;
}

/* CRT glow: the frame shrunk at least 4 times (box average of every other pixel), through the
 * colour tables, blurred, then squared so only the bright parts glow. Main thread, lock held. */
#define GLOW_MAX 256
static int g_glow[GLOW_MAX * GLOW_MAX * 3], g_glow_t[GLOW_MAX * GLOW_MAX * 3];
static uint32_t g_glow_px[GLOW_MAX * GLOW_MAX];

static void glow_fill(Runner *r, const uint8_t *src, int fw, int fh) {
    int q = MAX(4, MAX((fw + GLOW_MAX - 1) / GLOW_MAX, (fh + GLOW_MAX - 1) / GLOW_MAX));
    int gw = (fw + q - 1) / q, gh = (fh + q - 1) / q;
    bool x8 = r->fmt == RETRO_PIXEL_FORMAT_XRGB8888;
    memset(g_glow, 0, (size_t)gw * gh * 3 * sizeof(int));
    memset(g_glow_t, 0, (size_t)gw * gh * sizeof(int));   /* sample counts, first gw*gh entries */
    for (int y = 0; y < fh; y += 2) {
        const uint8_t *row = src + (size_t)y * fw * (x8 ? 4 : 2);
        int *o = g_glow + (y / q) * gw * 3, *n = g_glow_t + (y / q) * gw;
        for (int x = 0; x < fw; x += 2) {
            int R, G, B;
            if (x8) { uint32_t p = ((const uint32_t *)row)[x]; R = (p >> 16) & 255; G = (p >> 8) & 255; B = p & 255; }
            else { uint16_t p = ((const uint16_t *)row)[x]; R = ((p >> 11) & 31) << 3; G = ((p >> 5) & 63) << 2; B = (p & 31) << 3; }
            int c = x / q;
            o[c * 3] += R; o[c * 3 + 1] += G; o[c * 3 + 2] += B; n[c]++;
        }
    }
    for (int i = 0; i < gw * gh; i++) {
        int k = MAX(g_glow_t[i], 1), R = g_glow[i * 3] / k, G = g_glow[i * 3 + 1] / k, B = g_glow[i * 3 + 2] / k;
        if (r->lut_mode) { uint32_t c = colour_px(r, R, G, B); R = (c >> 16) & 255; G = (c >> 8) & 255; B = c & 255; }
        g_glow[i * 3] = R; g_glow[i * 3 + 1] = G; g_glow[i * 3 + 2] = B;
    }
    /* [1 2 1] blur across, then down (into g_glow_t, then back) */
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++)
            for (int c = 0; c < 3; c++) {
                int *rw = g_glow + y * gw * 3;
                int l = rw[MAX(x - 1, 0) * 3 + c], m = rw[x * 3 + c], rr = rw[MIN(x + 1, gw - 1) * 3 + c];
                g_glow_t[(y * gw + x) * 3 + c] = (l + 2 * m + rr) >> 2;
            }
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++) {
            int v[3];
            for (int c = 0; c < 3; c++) {
                int u = g_glow_t[(MAX(y - 1, 0) * gw + x) * 3 + c], m = g_glow_t[(y * gw + x) * 3 + c],
                    d = g_glow_t[(MIN(y + 1, gh - 1) * gw + x) * 3 + c];
                int b = (u + 2 * m + d) >> 2;
                v[c] = b * b / 255;
            }
            g_glow_px[y * gw + x] = 0xFF000000u | (uint32_t)v[0] << 16 | (uint32_t)v[1] << 8 | (uint32_t)v[2];
        }
    if (!r->glow_tex || r->glow_w != gw || r->glow_h != gh) {
        if (r->glow_tex) SDL_DestroyTexture(r->glow_tex);
        r->glow_tex = SDL_CreateTexture(as_gfx_renderer(), SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, gw, gh);
        r->glow_w = gw; r->glow_h = gh;
        if (!r->glow_tex) { r->glow_ok = false; return; }
        SDL_SetTextureScaleMode(r->glow_tex, SDL_ScaleModeLinear);
    }
    SDL_UpdateTexture(r->glow_tex, NULL, g_glow_px, gw * 4);
    r->glow_seq = r->frame_seq;
    r->glow_ok = true;
}

static void glow_free(Runner *r) {
    if (r->glow_tex) SDL_DestroyTexture(r->glow_tex);
    r->glow_tex = NULL;
    r->glow_w = r->glow_h = 0;
    r->glow_ok = false;
}

static void fx_free(Runner *r) {
    if (r->fx_rows) SDL_DestroyTexture(r->fx_rows);
    if (r->fx_cols) SDL_DestroyTexture(r->fx_cols);
    r->fx_rows = r->fx_cols = NULL;
    r->fx_boost = 0;
    memset(r->fx_key, 0, sizeof(r->fx_key));
}

/* Builds the patterns for the current effect, if it changed. Returns the effect (0 off). */
static int fx_prepare(Runner *r, const SDL_FRect *dd) {
    int fx = settings_get("display.effect", r->sys->id);   /* 0 off, 1 scanlines, 2 LCD grid, 3 LCD3x, 4 CRT (PVM), 5 CRT (TV) */
    if (!fx || !r->fb_w || !r->fb_h) return 0;
    int pw = settings_get("display.effect_strength", r->sys->id);
    if (pw < 0 || pw > 2) pw = 1;
    int sw = fx >= 4 ? (int)roundf(dd->w) : 0, sh = fx == 5 ? (int)roundf(dd->h) : 0;   /* CRT masks follow screen pixels */
    if (r->fx_key[0] != fx || r->fx_key[1] != pw || r->fx_key[2] != r->fb_w || r->fx_key[3] != r->fb_h || r->fx_key[4] != sw ||
        r->fx_key[5] != sh) {
        fx_free(r);
        r->fx_blend = fx >= 3 ? SDL_BLENDMODE_MOD : SDL_BLENDMODE_BLEND;
        if (fx <= 2) {
            static const float scan[3] = { 0.35f, 0.55f, 0.75f }, grid[3] = { 0.3f, 0.45f, 0.65f };
            float s = fx == 1 ? scan[pw] : grid[pw];
            float rows[FX_SUB], cols[FX_SUB] = { 0, 0, 0, s };
            if (fx == 1) { rows[0] = 0; rows[1] = 0; rows[2] = s * 0.5f; rows[3] = s; }
            else { rows[0] = 0; rows[1] = 0; rows[2] = 0; rows[3] = s; }
            r->fx_rows = fx_pattern(r->fb_h, true, rows);
            if (fx == 2) r->fx_cols = fx_pattern(r->fb_w, false, cols);
        } else if (fx == 3) {
            static const float stripes[3] = { 6.f, 4.f, 2.5f }, lines[3] = { 24.f, 16.f, 10.f };
            float kc = stripes[pw], kr = lines[pw];
            r->fx_cols = fx_mul(r->fb_w * 6, false, true, lcd3x_col, &kc);
            r->fx_rows = fx_mul(r->fb_h * FX_SUB, true, true, lcd3x_row, &kr);
            float avg = (kc / (kc + 1.f)) * (kr / (kr + 1.f));
            r->fx_boost = (1.f / avg - 1.f) * 0.6f;
        } else if (fx == 4) {
            static const float mask[3] = { 0.75f, 0.6f, 0.45f }, scan[3] = { 0.35f, 0.5f, 0.65f };
            float km = mask[pw], ks = scan[pw];
            r->fx_cols = fx_mul(sw, false, false, crt_col, &km);
            r->fx_rows = fx_mul(r->fb_h * FX_SUB, true, true, crt_row, &ks);
            float avg = ((1.f + 2.f * km) / 3.f) * (1.f - 0.375f * ks);
            r->fx_boost = MIN((1.f / avg - 1.f) * 0.7f, 1.f);
        } else {
            static const float mask[3] = { 0.8f, 0.65f, 0.5f }, gap[3] = { 0.85f, 0.75f, 0.65f }, scan[3] = { 0.3f, 0.45f, 0.6f };
            float km = mask[pw], ks = scan[pw];
            r->fx_cols = slot_mask(sw, sh, km, gap[pw]);
            r->fx_rows = fx_mul(r->fb_h * FX_SUB, true, true, crt_row, &ks);
            float avg = ((1.f + 2.f * km) / 3.f) * ((3.f + gap[pw]) / 4.f) * (1.f - 0.375f * ks);
            r->fx_boost = MIN((1.f / avg - 1.f) * 0.7f, 1.f);
        }
        r->fx_key[0] = fx; r->fx_key[1] = pw; r->fx_key[2] = r->fb_w; r->fx_key[3] = r->fb_h; r->fx_key[4] = sw; r->fx_key[5] = sh;
    }
    return fx;
}

/* CRT (TV): a grid of CURVE_NX x CURVE_NY cells, closer together near the edges. A point s (-1..1
 * on each axis of the image) goes to s * (1 - k r^2) / (1 - k), r^2 = |s|^2: the middle of each
 * edge stays put, the corners pull in, so the edges bow outward. Each corner is first rounded off
 * (the square corner drawn onto a quarter circle). Shade darkens towards the corners. */
#define CURVE_NX 24
#define CURVE_NY 18
#define CURVE_NV ((CURVE_NX + 1) * (CURVE_NY + 1))
#define CURVE_K 0.07f
static bool g_curved;   /* this frame draws curved (set by video_draw) */

/* The grid's screen positions, texture spots (0-1) and corner shade, worked out again only when
 * the game rect or rotation changes; each draw just maps them onto its texture. */
static struct { SDL_FPoint pos[CURVE_NV]; float u[CURVE_NV], v[CURVE_NV]; uint8_t shade[CURVE_NV];
                float key[5]; bool ready; } g_mesh;

static void curve_build(const SDL_FRect *dd, double angle) {
    float key[5] = { dd->x, dd->y, dd->w, dd->h, (float)angle };
    if (g_mesh.ready && !memcmp(key, g_mesh.key, sizeof(key))) return;
    memcpy(g_mesh.key, key, sizeof(key));
    g_mesh.ready = true;
    float cx = dd->x + dd->w * 0.5f, cy = dd->y + dd->h * 0.5f;
    float th_r = (float)(angle * M_PI / 180.0), cs = cosf(th_r), sn = sinf(th_r);   /* clockwise, as RenderCopyEx */
    float hw = dd->w * 0.5f, hh = dd->h * 0.5f, rad = MIN(hw, hh) * 0.09f;
    for (int j = 0; j <= CURVE_NY; j++)
        for (int i = 0; i <= CURVE_NX; i++) {
            float tx = 2.f * i / CURVE_NX - 1.f, ty = 2.f * j / CURVE_NY - 1.f;
            float sx = 0.5f * tx + 0.5f * sinf(tx * FX_PI * 0.5f), sy = 0.5f * ty + 0.5f * sinf(ty * FX_PI * 0.5f);
            int n = j * (CURVE_NX + 1) + i;
            g_mesh.u[n] = (sx + 1.f) * 0.5f; g_mesh.v[n] = (sy + 1.f) * 0.5f;
            float X = sx * hw, Y = sy * hh, ex = fabsf(X) - (hw - rad), ey = fabsf(Y) - (hh - rad);
            if (ex > 0.f && ey > 0.f) {   /* in a corner square: onto the quarter circle */
                float len = sqrtf(ex * ex + ey * ey), m = MAX(ex, ey) / len;
                X = copysignf(hw - rad + ex * m, X); Y = copysignf(hh - rad + ey * m, Y);
                sx = X / hw; sy = Y / hh;
            }
            float r2 = sx * sx + sy * sy, f = (1.f - CURVE_K * r2) / (1.f - CURVE_K);
            float x = sx * f * hw, y = sy * f * hh;
            g_mesh.pos[n].x = cx + x * cs - y * sn;
            g_mesh.pos[n].y = cy + x * sn + y * cs;
            g_mesh.shade[n] = (uint8_t)(CLAMP(1.f - 0.1f * r2 - 0.05f * r2 * r2, 0.f, 1.f) * 255.f);
        }
}

static void curved_copy(SDL_Texture *t, const SDL_Rect *src, const SDL_FRect *dd, double angle, uint8_t a, bool shade) {
    static SDL_Vertex v[CURVE_NV];
    static int idx[CURVE_NX * CURVE_NY * 6];
    static bool idx_ready;
    if (!idx_ready) {
        int n = 0;
        for (int j = 0; j < CURVE_NY; j++)
            for (int i = 0; i < CURVE_NX; i++) {
                int p = j * (CURVE_NX + 1) + i;
                idx[n++] = p; idx[n++] = p + 1; idx[n++] = p + CURVE_NX + 1;
                idx[n++] = p + 1; idx[n++] = p + CURVE_NX + 2; idx[n++] = p + CURVE_NX + 1;
            }
        idx_ready = true;
    }
    curve_build(dd, angle);
    int tw = 1, th = 1;
    SDL_QueryTexture(t, NULL, NULL, &tw, &th);
    float u0 = src ? (float)src->x / tw : 0.f, v0 = src ? (float)src->y / th : 0.f;
    float du = src ? (float)src->w / tw : 1.f, dv = src ? (float)src->h / th : 1.f;
    for (int n = 0; n < CURVE_NV; n++) {
        v[n].position = g_mesh.pos[n];
        v[n].tex_coord.x = u0 + du * g_mesh.u[n];
        v[n].tex_coord.y = v0 + dv * g_mesh.v[n];
        uint8_t c = shade ? g_mesh.shade[n] : 255;
        v[n].color = (SDL_Color){ c, c, c, a };
    }
    SDL_RenderGeometry(as_gfx_renderer(), t, v, CURVE_NV, idx, (int)SDL_arraysize(idx));
}

/* One textured copy at dd: flat, or curved when this frame is. */
static void img_copy(SDL_Texture *t, const SDL_Rect *src, const SDL_FRect *dd, double angle, uint8_t a, bool shade) {
    if (g_curved) { SDL_SetTextureAlphaMod(t, 255); curved_copy(t, src, dd, angle, a, shade); }
    else { SDL_SetTextureAlphaMod(t, a); SDL_RenderCopyExF(as_gfx_renderer(), t, src, dd, angle, NULL, SDL_FLIP_NONE); }
}

/* Draws the prepared patterns over the game image (dd and angle as the game was drawn). A
 * multiplied pattern leaves the black around the game black, so it needs no fading. */
static void fx_draw(Runner *r, const SDL_FRect *dd, double angle, uint8_t a) {
    SDL_Texture *t[2] = { r->fx_rows, r->fx_cols };
    for (int i = 0; i < 2; i++)
        if (t[i]) img_copy(t[i], NULL, dd, angle, r->fx_blend == SDL_BLENDMODE_BLEND ? a : 255, false);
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

/* LCD ghosting: before a new frame uploads, the texture it goes into swaps with the one holding the
 * frame before, so that one survives to be drawn faintly over the new one. */
static void ghost_swap(Runner *r, int mode) {
    if (mode == 1) {
        if (!r->tex_prev) r->tex_prev = SDL_CreateTexture(as_gfx_renderer(), sdl_format(r->fmt), SDL_TEXTUREACCESS_STREAMING, r->tex_w, r->tex_h);
        if (!r->tex_prev) return;
        SDL_Texture *t = r->tex; r->tex = r->tex_prev; r->tex_prev = t;
    } else {
        SDL_Texture *t = r->sharp_tex; r->sharp_tex = r->sharp_prev; r->sharp_prev = t;
        int w = r->sharp_w, h = r->sharp_h;
        r->sharp_w = r->sharp_prev_w; r->sharp_h = r->sharp_prev_h;
        r->sharp_prev_w = w; r->sharp_prev_h = h;
    }
}

static void ghost_free(Runner *r) {
    if (r->tex_prev) SDL_DestroyTexture(r->tex_prev);
    if (r->sharp_prev) SDL_DestroyTexture(r->sharp_prev);
    r->tex_prev = r->sharp_prev = NULL;
    r->sharp_prev_w = r->sharp_prev_h = 0;
    r->prev_ready = false;
}

/* One copy of the game image: tex (with src) at dd, in the given blend mode and alpha. */
static void game_copy(SDL_Texture *t, const SDL_Rect *src, const SDL_FRect *dd, double angle, SDL_BlendMode bm, uint8_t a) {
    SDL_SetTextureBlendMode(t, bm);
    img_copy(t, src, dd, angle, a, true);
}

void video_draw(Runner *r, float alpha) {
    if (r->av_changed) video_init(r);   /* the caller paused emulation around this (runner_main.c) */
    if (!r->video_lock || !r->fbuf[0]) return;
    const char *sid = r->sys->id;
    int filter = settings_get("display.filter", sid); /* 0 sharp, 1 nearest, 2 linear */
    int colour = settings_get("display.colour", sid); /* 0 off, 1 GBA screen, 2-7 tints */
    int ghost = settings_get("display.ghosting", sid); /* 0 off, 1 light, 2 strong */
    int glow = settings_get("display.effect", sid) >= 4;   /* the CRTs */
    if (!glow && r->glow_tex) glow_free(r);
    if (colour != r->lut_mode) {
        r->glow_ok = false;
        colour_build(r, colour);
        r->uploaded_mode = 0;   /* upload the frame again through the new tables */
        r->prev_ready = false;
    }
    if (!ghost && (r->tex_prev || r->sharp_prev)) ghost_free(r);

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
    bool new_frame = r->uploaded_seq != r->frame_seq;
    if (fw && fh && (new_frame || r->uploaded_mode != mode || (mode == 2 && r->sharp_k != k))) {
        /* ghosting needs the frame before in the same shape; a re-upload of the same frame breaks it */
        bool same = new_frame && r->uploaded_mode == mode && r->sharp_k == (mode == 2 ? k : 0) &&
                    r->prev_w == fw && r->prev_h == fh;
        if (ghost && same) ghost_swap(r, mode);
        bool ok = mode == 2 ? sharp_fill(r, r->fbuf[f], fw, fh, k) : tex_fill(r, r->fbuf[f], fw, fh);
        if (!ok && mode == 2) { mode = 1; ok = tex_fill(r, r->fbuf[f], fw, fh); same = false; }
        if (ok) {
            r->uploaded_seq = r->frame_seq; r->uploaded_mode = mode; r->sharp_k = mode == 2 ? k : 0;
            r->prev_ready = ghost && same && (mode == 1 ? r->tex_prev : r->sharp_prev);
            r->prev_w = fw; r->prev_h = fh;
        }
    }
    if (glow && fw && fh && (!r->glow_ok || r->glow_seq != r->frame_seq)) glow_fill(r, r->fbuf[f], fw, fh);
    SDL_UnlockMutex(r->video_lock);
    if (!r->uploaded_mode) return;

    uint8_t a = (uint8_t)CLAMP(alpha * 255, 0, 255);
    double angle = r->rotation * -90.0;
    SDL_FRect dd = d;
    if (r->rotation & 1) { /* RenderCopyEx rotates around the centre of the unrotated rect */
        dd.w = d.h; dd.h = d.w;
        dd.x = d.x + (d.w - dd.w) * 0.5f; dd.y = d.y + (d.h - dd.h) * 0.5f;
    }
    int fx = fx_prepare(r, &dd);
    g_curved = fx == 5;
    SDL_Texture *cur, *prev;
    SDL_Rect src;
    if (r->uploaded_mode == 2) {
        src = (SDL_Rect){ 0, 0, r->fb_w * r->sharp_k, r->fb_h * r->sharp_k };
        cur = r->sharp_tex; prev = r->sharp_prev;
        SDL_SetTextureScaleMode(cur, SDL_ScaleModeLinear);
        if (prev) SDL_SetTextureScaleMode(prev, SDL_ScaleModeLinear);
    } else {
        src = (SDL_Rect){ 0, 0, r->fb_w, r->fb_h };
        cur = r->tex; prev = r->tex_prev;
        SDL_ScaleMode sm = filter == 2 ? SDL_ScaleModeLinear : SDL_ScaleModeNearest;
        SDL_SetTextureScaleMode(cur, sm);
        if (prev) SDL_SetTextureScaleMode(prev, sm);
    }
    if (fx == 5) {   /* TV: two copies half a game pixel apart, blended, soften it side to side */
        float px = dd.w / (float)MAX(r->fb_w, 1) * 0.25f, th_r = (float)(angle * M_PI / 180.0);
        SDL_FRect l = dd, rr = dd;
        l.x -= px * cosf(th_r); l.y -= px * sinf(th_r);
        rr.x += px * cosf(th_r); rr.y += px * sinf(th_r);
        game_copy(cur, &src, &l, angle, SDL_BLENDMODE_BLEND, a);
        game_copy(cur, &src, &rr, angle, SDL_BLENDMODE_BLEND, (uint8_t)(a / 2));
    } else
        game_copy(cur, &src, &dd, angle, SDL_BLENDMODE_BLEND, a);
    if (ghost && r->prev_ready && prev)   /* the frame before, faintly over this one */
        game_copy(prev, &src, &dd, angle, SDL_BLENDMODE_BLEND, (uint8_t)(a * (ghost == 2 ? 0.5f : 0.35f)));
    if (fx >= 3 && r->fx_boost > 0.01f)   /* brightness back for the multiplied pattern */
        game_copy(cur, &src, &dd, angle, SDL_BLENDMODE_ADD, (uint8_t)(a * CLAMP(r->fx_boost, 0.f, 1.f)));
    if (fx) fx_draw(r, &dd, angle, a);
    if (fx >= 4 && r->glow_ok && r->glow_tex) {   /* highlights bloom over the mask and scanlines */
        static const float gl[2][3] = { { 0.35f, 0.45f, 0.55f }, { 0.45f, 0.55f, 0.65f } };
        int pw = CLAMP(settings_get("display.effect_strength", sid), 0, 2);
        SDL_Rect gs = { 0, 0, r->glow_w, r->glow_h };
        game_copy(r->glow_tex, &gs, &dd, angle, SDL_BLENDMODE_ADD, (uint8_t)(a * gl[fx - 4][pw]));
    }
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
    ghost_free(r);
    colour_free(r);
    fx_free(r);
    glow_free(r);
    for (int i = 0; i < 2; i++) { free(r->fbuf[i]); r->fbuf[i] = NULL; }
    r->fbuf_cap = 0;
    if (r->video_lock) SDL_DestroyMutex(r->video_lock);
    r->video_lock = NULL;
}
