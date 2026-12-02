#include "covers.h"
#include "../shared/game_art.h"
#include "../common/paths.h"
#include "../common/systems.h"
#include "../common/util.h"

#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ART_SLOTS 32
#define MAX_SYS 40

/* ------------------------------------------------------------------ system covers + logos */
static AsImage *g_logo[MAX_SYS], *g_cover[MAX_SYS];

AsColor system_color(int sys) { return as_hex(system_get(sys)->color); }
const AsImage *system_logo(int sys) { return sys >= 0 && sys < MAX_SYS ? g_logo[sys] : NULL; }
const AsImage *system_cover(int sys) { return sys >= 0 && sys < MAX_SYS ? g_cover[sys] : NULL; }

static void systems_init(void) {
    for (int i = 0; i < system_count() && i < MAX_SYS; i++) {
        const SystemInfo *s = system_get(i);
        char rel[64];
        snprintf(rel, sizeof(rel), "assets/logos/%s.png", s->id);
        int w = 0, h = 0;
        uint8_t *logo = as_rgba_load(as_asset(rel), 0, &w, &h);
        if (logo) g_logo[i] = as_image_rgba(logo, w, h);
        g_cover[i] = game_art_system_cover(s, logo, w, h);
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
    AsImage *img;
    uint32_t used;
} ArtSlot;

static ArtSlot g_slots[ART_SLOTS];
static SDL_mutex *g_lock;
static SDL_cond *g_cond;
static SDL_Thread *g_thread;
static volatile int g_quit;
static uint32_t g_tick;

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

        int w = 0, h = 0;
        uint8_t *px = game_art_load(copy.system, copy.rom, copy.title, &w, &h);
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
        if (g_slots[i].img) as_image_free(g_slots[i].img);
        free(g_slots[i].pixels);
    }
    memset(g_slots, 0, sizeof(g_slots));
    for (int i = 0; i < MAX_SYS; i++) {
        if (g_logo[i]) as_image_free(g_logo[i]);
        if (g_cover[i]) as_image_free(g_cover[i]);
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
        s->img = as_image_rgba(s->pixels, s->w, s->h);
        free(s->pixels);
        s->pixels = NULL;
        s->state = s->img ? AS_READY : AS_MISSING;
        uploads++;
    }
    SDL_UnlockMutex(g_lock);
}

static const AsImage *box_art(const Game *g) {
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
    const AsImage *ret = NULL;
    if (hit) {
        hit->used = g_tick;
        if (hit->state == AS_READY) ret = hit->img;
    } else {
        if (victim->img) as_image_free(victim->img);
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

AsArt cover_art(const Game *g) {
    const AsImage *img = box_art(g);
    AsArt a = { img ? img : system_cover(g->system), g->title, NULL, system_color(g->system), NULL };
    return a;
}
