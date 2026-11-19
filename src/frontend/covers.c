#include "covers.h"
#include "../common/paths.h"
#include "../common/systems.h"
#include "../common/util.h"

#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ART_SLOTS 32
#define ART_MAX_SIDE 512
#define COVER_SIDE 256
#define RADIUS_K 0.1f      /* corner radius as a share of the short side, baked into the pixels */
#define MAX_SYS 40

/* ------------------------------------------------------------------ system covers + logos */
static FeImage *g_logo[MAX_SYS], *g_cover[MAX_SYS];

FeColor system_color(int sys) { return fe_hex(system_get(sys)->color); }
const FeImage *system_logo(int sys) { return sys >= 0 && sys < MAX_SYS ? g_logo[sys] : NULL; }
const FeImage *system_cover(int sys) { return sys >= 0 && sys < MAX_SYS ? g_cover[sys] : NULL; }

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

/* The system's cover: its two colours lit from the top-left (like Felt's placeholder art), with
 * the logo centred in white. */
static FeImage *make_cover(const SystemInfo *s, const uint8_t *logo, int lw, int lh) {
    const int n = COVER_SIDE;
    uint8_t *px = malloc((size_t)n * n * 4);
    if (!px) return NULL;
    FeColor c1 = fe_hex(s->color), c2 = fe_hex(s->color2);
    FeColor tl = fe_mix(c1, fe_hex(0xFFFFFF), 0.10f), br = fe_mix(c2, fe_hex(0x000000), 0.30f);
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
    fe_rgba_round_corners(px, n, n, n * RADIUS_K);
    FeImage *img = fe_image_rgba(px, n, n);
    free(px);
    return img;
}

static void systems_init(void) {
    for (int i = 0; i < system_count() && i < MAX_SYS; i++) {
        const SystemInfo *s = system_get(i);
        char rel[64];
        snprintf(rel, sizeof(rel), "assets/logos/%s.png", s->id);
        int w = 0, h = 0;
        uint8_t *logo = fe_rgba_load(fe_asset(rel), 0, &w, &h);
        if (logo) g_logo[i] = fe_image_rgba(logo, w, h);
        g_cover[i] = make_cover(s, logo, w, h);
        free(logo);
    }
}

/* ------------------------------------------------------------------ box art cache */
typedef enum { AS_EMPTY, AS_QUEUED, AS_DECODED, AS_READY, AS_MISSING } ArtState;

typedef struct ArtSlot {
    uint32_t key;
    char system[16], rom[PATH_MAX_LEN], title[160];
    volatile ArtState state;
    uint8_t *pixels;
    int w, h;
    FeImage *img;
    uint32_t used;
} ArtSlot;

static ArtSlot g_slots[ART_SLOTS];
static SDL_mutex *g_lock;
static SDL_cond *g_cond;
static SDL_Thread *g_thread;
static volatile int g_quit;
static uint32_t g_tick;

static void sanitize(char *s) {
    for (; *s; s++) if (strchr("&*/:`<>?\\|\"", *s)) *s = '_';
}

static bool find_art(const ArtSlot *s, char *out, int cap) {
    char stem[256], title[160];
    path_stem(stem, sizeof(stem), s->rom);
    str_copy(title, sizeof(title), s->title);
    sanitize(title);
    const char *patterns[] = { "%s/media/%s/%s.png", "%s/media/%s/%s.jpg", "%s/media/%s/Named_Boxarts/%s.png" };
    for (size_t i = 0; i < ARRAY_LEN(patterns); i++) {
        snprintf(out, cap, patterns[i], paths_root(), s->system, stem);
        if (file_exists(out)) return true;
    }
    snprintf(out, cap, "%s/media/%s/%s.png", paths_root(), s->system, title);
    return file_exists(out);
}

static int worker(void *arg) {
    (void)arg;
    while (!g_quit) {
        SDL_LockMutex(g_lock);
        ArtSlot *job = NULL;
        while (!g_quit) {
            /* newest request first: what the player is looking at now */
            for (int i = 0; i < ART_SLOTS; i++)
                if (g_slots[i].state == AS_QUEUED && (!job || g_slots[i].used > job->used)) job = &g_slots[i];
            if (job) break;
            SDL_CondWait(g_cond, g_lock);
        }
        if (g_quit) { SDL_UnlockMutex(g_lock); break; }
        ArtSlot copy = *job;
        uint32_t key = job->key;
        SDL_UnlockMutex(g_lock);

        char path[PATH_MAX_LEN];
        uint8_t *px = NULL;
        int w = 0, h = 0;
        if (find_art(&copy, path, sizeof(path))) {
            px = fe_rgba_load(path, ART_MAX_SIDE, &w, &h);
            if (px) fe_rgba_round_corners(px, w, h, MIN(w, h) * RADIUS_K);
        }
        SDL_LockMutex(g_lock);
        if (job->key == key && job->state == AS_QUEUED) {
            job->pixels = px; job->w = w; job->h = h;
            job->state = px ? AS_DECODED : AS_MISSING;
        } else free(px);
        SDL_UnlockMutex(g_lock);
    }
    return 0;
}

void covers_init(void) {
    systems_init();
    g_quit = 0;
    g_lock = SDL_CreateMutex();
    g_cond = SDL_CreateCond();
    g_thread = SDL_CreateThread(worker, "covers", NULL);
}

void covers_shutdown(void) {
    if (!g_lock) return;
    SDL_LockMutex(g_lock);
    g_quit = 1;
    SDL_CondSignal(g_cond);
    SDL_UnlockMutex(g_lock);
    SDL_WaitThread(g_thread, NULL);
    for (int i = 0; i < ART_SLOTS; i++) {
        if (g_slots[i].img) fe_image_free(g_slots[i].img);
        free(g_slots[i].pixels);
    }
    memset(g_slots, 0, sizeof(g_slots));
    for (int i = 0; i < MAX_SYS; i++) {
        if (g_logo[i]) fe_image_free(g_logo[i]);
        if (g_cover[i]) fe_image_free(g_cover[i]);
        g_logo[i] = g_cover[i] = NULL;
    }
    SDL_DestroyCond(g_cond);
    SDL_DestroyMutex(g_lock);
    g_lock = NULL;
}

void covers_update(void) {
    g_tick++;
    int uploads = 0;
    SDL_LockMutex(g_lock);
    for (int i = 0; i < ART_SLOTS && uploads < 2; i++) {
        ArtSlot *s = &g_slots[i];
        if (s->state != AS_DECODED) continue;
        s->img = fe_image_rgba(s->pixels, s->w, s->h);
        free(s->pixels);
        s->pixels = NULL;
        s->state = s->img ? AS_READY : AS_MISSING;
        uploads++;
    }
    SDL_UnlockMutex(g_lock);
}

static const FeImage *box_art(const Game *g) {
    const SystemInfo *sys = system_get(g->system);
    uint32_t key = fnv1a(g->path, strlen(g->path));
    SDL_LockMutex(g_lock);
    ArtSlot *hit = NULL, *victim = &g_slots[0];
    for (int i = 0; i < ART_SLOTS; i++) {
        ArtSlot *s = &g_slots[i];
        if (s->state != AS_EMPTY && s->key == key) { hit = s; break; }
        if (s->state == AS_EMPTY) { if (victim->state != AS_EMPTY || s->used < victim->used) victim = s; }
        else if (victim->state != AS_EMPTY && s->used < victim->used) victim = s;
    }
    const FeImage *ret = NULL;
    if (hit) {
        hit->used = g_tick;
        if (hit->state == AS_READY) ret = hit->img;
    } else {
        if (victim->img) fe_image_free(victim->img);
        free(victim->pixels);
        memset(victim, 0, sizeof(*victim));
        victim->key = key;
        str_copy(victim->system, sizeof(victim->system), sys->id);
        str_copy(victim->rom, sizeof(victim->rom), g->path);
        str_copy(victim->title, sizeof(victim->title), g->title);
        victim->used = g_tick;
        victim->state = AS_QUEUED;
        SDL_CondSignal(g_cond);
    }
    SDL_UnlockMutex(g_lock);
    return ret;
}

FeArt cover_art(const Game *g) {
    const FeImage *img = box_art(g);
    FeArt a = { img ? img : system_cover(g->system), g->title, NULL, system_color(g->system), NULL };
    return a;
}
