/* video.c - uploads core frames to a streaming texture and scales them to the screen.
 * "Sharp bilinear" pre-scales by an integer factor with nearest filtering into a render target,
 * then scales that down with bilinear: crisp pixels, no shimmer, no shader needed. */
#include "runner.h"
#include "../common/settings.h"
#include "../common/util.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static SDL_PixelFormatEnum sdl_format(enum retro_pixel_format f) {
    /* 0RGB1555 is converted to RGB565 on upload: GXM's SDL backend has no 1555 texture format. */
    return f == RETRO_PIXEL_FORMAT_XRGB8888 ? SDL_PIXELFORMAT_RGB888 : SDL_PIXELFORMAT_RGB565;
}

void video_init(Runner *r) {
    SDL_Renderer *ren = fe_gfx_renderer();
    int w = MAX((int)r->av.geometry.max_width, 16), h = MAX((int)r->av.geometry.max_height, 16);
    if (r->tex && w == r->tex_w && h == r->tex_h) return;
    if (r->tex) SDL_DestroyTexture(r->tex);
    r->tex = SDL_CreateTexture(ren, sdl_format(r->fmt), SDL_TEXTUREACCESS_STREAMING, w, h);
    if (!r->tex) LOG("video texture %dx%d: %s", w, h, SDL_GetError());
    r->tex_w = w;
    r->tex_h = h;
    r->fb_w = r->av.geometry.base_width;
    r->fb_h = r->av.geometry.base_height;
}

static void convert_1555(uint16_t *dst, const uint16_t *src, unsigned w) {
    for (unsigned x = 0; x < w; x++) {
        uint16_t p = src[x];
        dst[x] = (uint16_t)(((p & 0x7FE0) << 1) | ((p & 0x0200) >> 4) | (p & 0x1F));
    }
}

void video_refresh(const void *data, unsigned w, unsigned h, size_t pitch) {
    Runner *r = &g_run;
    if (!data || !r->tex) return; /* NULL = duplicate frame: keep the texture as-is */
    extern uint32_t g_frame_hash;
    g_frame_hash = fnv1a(data, pitch * (h / 2));
    if ((int)w > r->tex_w || (int)h > r->tex_h) return;
    r->fb_w = (int)w;
    r->fb_h = (int)h;
    void *pixels;
    int tpitch;
    SDL_Rect rect = { 0, 0, (int)w, (int)h };
    if (SDL_LockTexture(r->tex, &rect, &pixels, &tpitch) != 0) return;
    size_t bpp = r->fmt == RETRO_PIXEL_FORMAT_XRGB8888 ? 4 : 2;
    size_t need = (size_t)w * h * bpp;
    if (need > r->frame_copy_cap) {
        free(r->frame_copy);
        r->frame_copy = malloc(need);
        r->frame_copy_cap = r->frame_copy ? need : 0;
    }
    const uint8_t *src = data;
    uint8_t *dst = pixels;
    uint8_t *cpy = r->frame_copy;
    for (unsigned y = 0; y < h; y++) {
        if (r->fmt == RETRO_PIXEL_FORMAT_0RGB1555) convert_1555((uint16_t *)dst, (const uint16_t *)src, w);
        else memcpy(dst, src, w * bpp);
        if (cpy) { memcpy(cpy, dst, w * bpp); cpy += w * bpp; }
        src += pitch;
        dst += tpitch;
    }
    SDL_UnlockTexture(r->tex);
    r->frame_ready = true;
}

/* Works out where the game image goes for the current aspect/scale settings. */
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
    if (!r->tex || !r->fb_w) return;
    SDL_Renderer *ren = fe_gfx_renderer();
    SDL_FRect d;
    dest_rect(r, &d);
    int filter = settings_get("display.filter", r->sys->id); /* 0 sharp, 1 nearest, 2 linear */
    SDL_Rect src = { 0, 0, r->fb_w, r->fb_h };
    uint8_t a = (uint8_t)CLAMP(alpha * 255, 0, 255);
    double angle = r->rotation * -90.0;
    SDL_FRect dd = d;
    if (r->rotation & 1) { /* RenderCopyEx rotates around the centre of the unrotated rect */
        dd.w = d.h; dd.h = d.w;
        dd.x = d.x + (d.w - dd.w) * 0.5f; dd.y = d.y + (d.h - dd.h) * 0.5f;
    }
    bool integer_fit = fmodf(d.h, (float)((r->rotation & 1) ? r->fb_w : r->fb_h)) == 0;
    if (filter == 0 && !integer_fit) {
        int k = (int)ceilf(((r->rotation & 1) ? d.w : d.h) / r->fb_h);
        int sw = r->fb_w * k, sh = r->fb_h * k;
        if (!r->sharp_rt || sw != r->sharp_w || sh != r->sharp_h) {
            if (r->sharp_rt) SDL_DestroyTexture(r->sharp_rt);
            r->sharp_rt = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, sw, sh);
            r->sharp_w = sw; r->sharp_h = sh;
            if (r->sharp_rt) SDL_SetTextureScaleMode(r->sharp_rt, SDL_ScaleModeLinear);
        }
        if (r->sharp_rt) {
            SDL_SetTextureScaleMode(r->tex, SDL_ScaleModeNearest);
            SDL_SetTextureAlphaMod(r->tex, 255);
            SDL_SetTextureBlendMode(r->tex, SDL_BLENDMODE_NONE);
            SDL_SetRenderTarget(ren, r->sharp_rt);
            SDL_RenderCopy(ren, r->tex, &src, NULL);
            SDL_SetRenderTarget(ren, NULL);
            SDL_SetTextureBlendMode(r->sharp_rt, SDL_BLENDMODE_BLEND);
            SDL_SetTextureAlphaMod(r->sharp_rt, a);
            SDL_RenderCopyExF(ren, r->sharp_rt, NULL, &dd, angle, NULL, SDL_FLIP_NONE);
            return;
        }
    }
    SDL_SetTextureScaleMode(r->tex, filter == 2 ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
    SDL_SetTextureBlendMode(r->tex, SDL_BLENDMODE_BLEND);
    SDL_SetTextureAlphaMod(r->tex, a);
    SDL_RenderCopyExF(ren, r->tex, &src, &dd, angle, NULL, SDL_FLIP_NONE);
}

uint8_t *video_snapshot(Runner *r, int *w, int *h) {
    /* Built on the CPU from the last frame the core produced. Reading pixels back from the GPU
     * (SDL_RenderReadPixels) returns garbage on the Vita's GXM backend. */
    if (!r->frame_copy || !r->fb_w || !r->fb_h) return NULL;
    int fw = r->fb_w, fh = r->fb_h;
    uint8_t *px = malloc((size_t)fw * fh * 4);
    if (!px) return NULL;
    bool x8888 = r->fmt == RETRO_PIXEL_FORMAT_XRGB8888;
    for (int i = 0; i < fw * fh; i++) {
        uint8_t *o = px + i * 4;
        if (x8888) {
            uint32_t p = ((const uint32_t *)r->frame_copy)[i];
            o[0] = (uint8_t)(p >> 16); o[1] = (uint8_t)(p >> 8); o[2] = (uint8_t)p;
        } else {
            uint16_t p = ((const uint16_t *)r->frame_copy)[i]; /* RGB565 */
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
    if (r->sharp_rt) SDL_DestroyTexture(r->sharp_rt);
    r->tex = r->sharp_rt = NULL;
    free(r->frame_copy);
    r->frame_copy = NULL;
    r->frame_copy_cap = 0;
}
