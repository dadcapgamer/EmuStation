#include "art.h"
#include "gfx.h"
#include "../common/paths.h"
#include "../common/util.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "stb_image.h"

#define ART_SLOTS 32
#define ART_MAX_DIM 512

typedef enum { AS_EMPTY, AS_QUEUED, AS_DECODED, AS_READY, AS_MISSING } ArtState;

typedef struct ArtSlot {
    uint32_t key;
    char system[16], rom[PATH_MAX_LEN], title[160];
    volatile ArtState state;
    uint8_t *pixels;
    int w, h;
    SDL_Texture *tex;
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
    char stem[256];
    path_stem(stem, sizeof(stem), s->rom);
    char title[160];
    str_copy(title, sizeof(title), s->title);
    sanitize(title);
    const char *patterns[] = { "%s/media/%s/%s.png", "%s/media/%s/%s.jpg",
                               "%s/media/%s/Named_Boxarts/%s.png" };
    for (size_t i = 0; i < ARRAY_LEN(patterns); i++) {
        snprintf(out, cap, patterns[i], paths_root(), s->system, stem);
        if (file_exists(out)) return true;
    }
    snprintf(out, cap, "%s/media/%s/%s.png", paths_root(), s->system, title);
    return file_exists(out);
}

/* Box-filter downscale so huge scans do not eat VRAM. */
static uint8_t *downscale(uint8_t *px, int *w, int *h) {
    int f = 1;
    while (*w / f > ART_MAX_DIM || *h / f > ART_MAX_DIM) f++;
    if (f == 1) return px;
    int nw = *w / f, nh = *h / f;
    uint8_t *out = malloc((size_t)nw * nh * 4);
    for (int y = 0; y < nh; y++)
        for (int x = 0; x < nw; x++)
            for (int c = 0; c < 4; c++) {
                int sum = 0;
                for (int dy = 0; dy < f; dy++)
                    for (int dx = 0; dx < f; dx++)
                        sum += px[((y * f + dy) * *w + (x * f + dx)) * 4 + c];
                out[(y * nw + x) * 4 + c] = (uint8_t)(sum / (f * f));
            }
    stbi_image_free(px);
    *w = nw; *h = nh;
    return out;
}

/* Bakes anti-aliased rounded corners into the alpha channel, so covers can be drawn with a plain
 * SDL_RenderCopy (textured SDL_RenderGeometry does not draw on the Vita's GXM backend). */
static void round_corners(uint8_t *px, int w, int h) {
    float r = MIN(w, h) * 0.07f;
    if (r < 2) return;
    int ri = (int)ceilf(r);
    for (int y = 0; y < ri; y++)
        for (int x = 0; x < ri; x++) {
            float dx = r - (x + 0.5f), dy = r - (y + 0.5f);
            float d = sqrtf(dx * dx + dy * dy) - r;      /* >0 outside the arc */
            float cov = CLAMP(0.5f - d, 0.0f, 1.0f);
            if (cov >= 1.0f) continue;
            int xs[2] = { x, w - 1 - x }, ys[2] = { y, h - 1 - y };
            for (int i = 0; i < 2; i++)
                for (int j = 0; j < 2; j++) {
                    uint8_t *a = &px[(ys[j] * w + xs[i]) * 4 + 3];
                    *a = (uint8_t)(*a * cov);
                }
        }
}

static int worker(void *arg) {
    (void)arg;
    while (!g_quit) {
        SDL_LockMutex(g_lock);
        ArtSlot *job = NULL;
        while (!g_quit) {
            /* newest request first: what the user is looking at now */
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
        int w = 0, h = 0, comp;
        if (find_art(&copy, path, sizeof(path))) {
            px = stbi_load(path, &w, &h, &comp, 4);
            if (px) { px = downscale(px, &w, &h); round_corners(px, w, h); }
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

void art_init(void) {
    g_lock = SDL_CreateMutex();
    g_cond = SDL_CreateCond();
    g_thread = SDL_CreateThread(worker, "art", NULL);
}

void art_shutdown(void) {
    g_quit = 1;
    SDL_CondSignal(g_cond);
    SDL_WaitThread(g_thread, NULL);
    for (int i = 0; i < ART_SLOTS; i++) {
        if (g_slots[i].tex) SDL_DestroyTexture(g_slots[i].tex);
        free(g_slots[i].pixels);
    }
    memset(g_slots, 0, sizeof(g_slots));
    SDL_DestroyCond(g_cond);
    SDL_DestroyMutex(g_lock);
}

void art_update(void) {
    g_tick++;
    int uploads = 0;
    SDL_LockMutex(g_lock);
    for (int i = 0; i < ART_SLOTS && uploads < 2; i++) {
        ArtSlot *s = &g_slots[i];
        if (s->state != AS_DECODED) continue;
        s->tex = gfx_texture_from_rgba(s->pixels, s->w, s->h);
        free(s->pixels);
        s->pixels = NULL;
        s->state = s->tex ? AS_READY : AS_MISSING;
        uploads++;
    }
    SDL_UnlockMutex(g_lock);
}

SDL_Texture *art_get(const char *system_id, const char *rom, const char *title, int *w, int *h, int *missing) {
    uint32_t key = fnv1a(rom, strlen(rom));
    if (missing) *missing = 0;
    SDL_LockMutex(g_lock);
    ArtSlot *hit = NULL, *victim = &g_slots[0];
    for (int i = 0; i < ART_SLOTS; i++) {
        ArtSlot *s = &g_slots[i];
        if (s->state != AS_EMPTY && s->key == key) { hit = s; break; }
        if (s->state == AS_EMPTY) { if (victim->state != AS_EMPTY || s->used < victim->used) victim = s; }
        else if (victim->state != AS_EMPTY && s->used < victim->used) victim = s;
    }
    SDL_Texture *ret = NULL;
    if (hit) {
        hit->used = g_tick;
        if (hit->state == AS_READY) { ret = hit->tex; if (w) *w = hit->w; if (h) *h = hit->h; }
        if (hit->state == AS_MISSING && missing) *missing = 1;
    } else {
        if (victim->tex) SDL_DestroyTexture(victim->tex);
        free(victim->pixels);
        memset(victim, 0, sizeof(*victim));
        victim->key = key;
        str_copy(victim->system, sizeof(victim->system), system_id);
        str_copy(victim->rom, sizeof(victim->rom), rom);
        str_copy(victim->title, sizeof(victim->title), title);
        victim->used = g_tick;
        victim->state = AS_QUEUED;
        SDL_CondSignal(g_cond);
    }
    SDL_UnlockMutex(g_lock);
    return ret;
}
