#include "game_art.h"
#include "../common/paths.h"
#include "../common/util.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COVER_SIDE 256

static uint8_t mix8(uint8_t a, uint8_t b, float t) { return (uint8_t)(a + (b - a) * t + 0.5f); }

/* Bilinear sample of an RGBA buffer at (u, v) in pixels; returns alpha only (logos are white). */
static float sample_a(const uint8_t *px, int w, int h, float u, float v) {
    u = CLAMP(u - 0.5f, 0.f, w - 1.f); v = CLAMP(v - 0.5f, 0.f, h - 1.f);
    int x0 = (int)u, y0 = (int)v, x1 = MIN(x0 + 1, w - 1), y1 = MIN(y0 + 1, h - 1);
    float fx = u - x0, fy = v - y0;
    float a = px[(y0 * w + x0) * 4 + 3] * (1 - fx) + px[(y0 * w + x1) * 4 + 3] * fx;
    float b = px[(y1 * w + x0) * 4 + 3] * (1 - fx) + px[(y1 * w + x1) * 4 + 3] * fx;
    return (a * (1 - fy) + b * fy) / 255.f;
}

/* The system's cover: its two colours lit from the top-left (like Astro's placeholder art), with
 * the logo centred in white. */
AsImage *game_art_system_cover(const SystemInfo *s, const uint8_t *logo, int lw, int lh) {
    const int n = COVER_SIDE;
    uint8_t *px = malloc((size_t)n * n * 4);
    if (!px) return NULL;
    AsColor c1 = as_hex(s->color), c2 = as_hex(s->color2);
    AsColor tl = as_mix(c1, as_hex(0xFFFFFF), 0.10f), br = as_mix(c2, as_hex(0x000000), 0.30f);
    /* logo box: 72% wide, 44% tall, fitted */
    float bw = n * 0.72f, bh = n * 0.44f, s_ = 0, ox = 0, oy = 0;
    if (logo) {
        s_ = fminf(bw / lw, bh / lh);
        ox = (n - lw * s_) * 0.5f; oy = (n - lh * s_) * 0.5f;
    }
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            float t = (x + y) / (2.f * (n - 1));
            uint8_t *p = &px[(y * n + x) * 4];
            p[0] = mix8(tl.r, br.r, t); p[1] = mix8(tl.g, br.g, t); p[2] = mix8(tl.b, br.b, t); p[3] = 255;
            if (logo) {
                float u = (x + 0.5f - ox) / s_, v = (y + 0.5f - oy) / s_;
                if (u >= 0 && v >= 0 && u < lw && v < lh) {
                    float a = sample_a(logo, lw, lh, u, v) * 0.94f;
                    p[0] = mix8(p[0], 255, a); p[1] = mix8(p[1], 255, a); p[2] = mix8(p[2], 255, a);
                }
            }
        }
    as_rgba_round_corners(px, n, n, n * GAME_ART_RADIUS_K);
    AsImage *img = as_image_rgba(px, n, n);
    free(px);
    return img;
}

static void sanitize(char *s) {
    for (; *s; s++) if (strchr("&*/:`<>?\\|\"", *s)) *s = '_';
}

bool game_art_find(const char *system_id, const char *rom_path, const char *title_in, char *out, int cap) {
    char stem[256], title[160];
    path_stem(stem, sizeof(stem), rom_path);
    str_copy(title, sizeof(title), title_in ? title_in : stem);
    sanitize(title);
    const char *patterns[] = { "%s/media/%s/%s.png", "%s/media/%s/%s.jpg", "%s/media/%s/Named_Boxarts/%s.png" };
    for (size_t i = 0; i < ARRAY_LEN(patterns); i++) {
        snprintf(out, cap, patterns[i], paths_root(), system_id, stem);
        if (file_exists(out)) return true;
    }
    snprintf(out, cap, "%s/media/%s/%s.png", paths_root(), system_id, title);
    return file_exists(out);
}

uint8_t *game_art_load(const char *system_id, const char *rom_path, const char *title, int *w, int *h) {
    char path[PATH_MAX_LEN];
    if (!game_art_find(system_id, rom_path, title, path, sizeof(path))) return NULL;
    uint8_t *px = as_rgba_load(path, GAME_ART_MAX_SIDE, w, h);
    if (px) as_rgba_round_corners(px, *w, *h, MIN(*w, *h) * GAME_ART_RADIUS_K);
    return px;
}
