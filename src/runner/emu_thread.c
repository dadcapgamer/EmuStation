/* emu_thread.c - runs the core on its own CPU core, so emulating the next frame overlaps with the
 * main thread drawing and presenting the last one (and with Astro's menu drawing).
 *
 *   main thread                         emulation thread
 *   input, hotkeys, menu                waits for frames to be due
 *   emu_thread_frames(n) --------------> takes this frame's input snapshot
 *   upload newest frame, draw, present   core.run(): video into the back buffer, audio into the ring
 *   (vsync)                              video_publish(): back becomes front
 *
 * One frame is due per display refresh (more when fast-forwarding). When the core is slower than
 * the display, frames stay due and it runs them back to back instead of waiting a whole extra
 * vsync, which is what a single thread did. The backlog is capped so a slow game never spirals.
 *
 * Anything else that touches the core (save states, reset, options, battery saves, exit, the quick
 * menu, video size changes) calls emu_thread_pause() first, which returns once the core is idle.
 * Desktop captures (EMUSTATION_SHOT) run the core inline instead, for repeatable screenshots. */
#include "runner.h"
#include "../common/util.h"

#include <stdlib.h>
#include <string.h>

#ifdef __vita__
#include <psp2/kernel/threadmgr.h>
#endif

static SDL_mutex *g_lock;
static SDL_cond *g_work, *g_idle;
static int g_due, g_cap = 2;
static bool g_busy, g_paused, g_quit, g_started;
static InputState g_in_next;
static uint32_t g_suppress_next;
#ifdef __vita__
static SceUID g_thread = -1;
#else
static SDL_Thread *g_thread;
#endif

/* One core.run(). Returns true if it was an empty catch-up: no picture and no sound. Gambatte
 * returns those after emulating a long stretch in one run (while a game has its screen off), until
 * its frame count catches up with the time it ran; they take no time and carry nothing. */
static bool run_one(Runner *r) {
    uint32_t nulls = r->null_total;
    unsigned sound = audio_pushed_total();
    audio_settle();
    if (r->audio_status_cb) {
        unsigned occ;
        bool under;
        bool active = audio_buffer_status(&occ, &under);
        r->audio_status_cb(active, occ, under);
    }
    r->core.run();
    r->frames_this_sec++;
    video_publish(r);
    return audio_active() && r->null_total != nulls && audio_pushed_total() == sound;
}

/* A due frame: one run, then any empty catch-ups straight after it rather than one per screen
 * refresh, which stalled the game and its sound for as long as the catching up took. */
static uint64_t run_due(Runner *r) {
    uint64_t t0 = plat_ticks_us();
    bool empty = run_one(r);
    for (int i = 0; empty && i < 240; i++) { empty = run_one(r); r->frames_this_sec--; }
    uint64_t dt = plat_ticks_us() - t0;
    r->core_us += dt;
    if (dt > r->core_max_us) r->core_max_us = dt;
    return dt;
}
void emu_run_frame(Runner *r) { run_due(r); }

static void thread_main(void) {
    Runner *r = &g_run;
    SDL_LockMutex(g_lock);
    for (;;) {
        while (!g_quit && (g_paused || g_due == 0)) SDL_CondWait(g_work, g_lock);
        if (g_quit) break;
        g_due--;
        g_busy = true;
        r->in_core = g_in_next;           /* the input the main thread sampled for this frame */
        r->suppress_core = g_suppress_next;
        SDL_UnlockMutex(g_lock);
        audio_producer_may_wait(true);   /* while this thread runs the core, it alone produces sound */
        uint64_t waited = audio_waited_us(), took = run_due(r);
        waited = audio_waited_us() - waited;
        audio_producer_may_wait(false);
        rewind_tick(r, took > waited ? took - waited : 0);
        SDL_LockMutex(g_lock);
        g_busy = false;
        SDL_CondBroadcast(g_idle);
    }
    g_busy = false;
    SDL_CondBroadcast(g_idle);
    SDL_UnlockMutex(g_lock);
}

#ifdef __vita__
static int vita_entry(SceSize args, void *argp) { (void)args; (void)argp; thread_main(); return 0; }

/* Cores with a dynarec (gpSP, PicoDrive) declare _newlib_vm_size_user and write recompiled code
 * into a VM memory block. Only the main thread can write there: the core opens the block for
 * writing in retro_init, and sceKernelOpenVMDomain() fails on any other thread, so gpSP crashed
 * on its first recompiled block when run here. Those cores keep running on the main thread. */
extern int _newlib_vm_size_user __attribute__((weak));
static bool core_has_dynarec(void) { return &_newlib_vm_size_user && _newlib_vm_size_user > 0; }
#else
static int sdl_entry(void *p) { (void)p; thread_main(); return 0; }
#endif

bool emu_threaded(void) { return g_started; }

void emu_thread_start(Runner *r) {
    (void)r;
#ifndef __vita__
    if (getenv("EMUSTATION_SHOT")) return;   /* captures run inline (deterministic) */
#endif
#ifdef __vita__
    if (core_has_dynarec()) { LOG("emu thread: off (this core recompiles code, which only works on the main thread)"); return; }
#endif
    g_lock = SDL_CreateMutex();
    g_work = SDL_CreateCond();
    g_idle = SDL_CreateCond();
    g_due = 0; g_busy = g_paused = g_quit = false;
#ifdef __vita__
    /* CPU core 1 (the main thread and Astro live on core 0, audio floats); 2 MB of stack like the
     * main thread, since cores were written for it. */
    g_thread = sceKernelCreateThread("emustation_emu", vita_entry, 0x10000100, 2 * 1024 * 1024, 0,
                                     SCE_KERNEL_CPU_MASK_USER_1, NULL);
    if (g_thread < 0) { LOG("emu thread: create failed 0x%08X, running inline", (unsigned)g_thread); return; }
    sceKernelStartThread(g_thread, 0, NULL);
#else
    g_thread = SDL_CreateThreadWithStackSize(sdl_entry, "emustation_emu", 2 * 1024 * 1024, NULL);
    if (!g_thread) { LOG("emu thread: %s, running inline", SDL_GetError()); return; }
#endif
    g_started = true;
    LOG("emu thread: started");
}

/* Main thread: n more frames are due (one per display refresh; more when fast-forwarding). */
void emu_thread_frames(Runner *r, int n) {
    if (n <= 0) return;
    if (!g_started) {   /* inline: the main thread runs them itself */
        r->in_core = r->in;
        r->in_core.held |= r->tap;
        r->suppress_core = r->suppress | r->hold_back;
        for (int i = 0; i < n; i++) rewind_tick(r, run_due(r));
        return;
    }
    SDL_LockMutex(g_lock);
    g_in_next = r->in;
    g_in_next.held |= r->tap;
    g_suppress_next = r->suppress | r->hold_back;
    g_cap = n > 1 ? n * 2 : 2;
    g_due = MIN(g_due + n, g_cap);
    SDL_CondSignal(g_work);
    SDL_UnlockMutex(g_lock);
}

/* Main thread: stop handing out frames and wait until the core is idle. Safe to call repeatedly. */
void emu_thread_pause(Runner *r) {
    (void)r;
    if (!g_started) return;
    SDL_LockMutex(g_lock);
    g_paused = true;
    g_due = 0;
    while (g_busy) SDL_CondWait(g_idle, g_lock);
    SDL_UnlockMutex(g_lock);
}

void emu_thread_resume(Runner *r) {
    (void)r;
    if (!g_started) return;
    SDL_LockMutex(g_lock);
    g_paused = false;
    SDL_UnlockMutex(g_lock);
}

void emu_thread_stop(Runner *r) {
    (void)r;
    if (!g_started) return;
    SDL_LockMutex(g_lock);
    g_quit = true;
    SDL_CondSignal(g_work);
    while (g_busy) SDL_CondWait(g_idle, g_lock);
    SDL_UnlockMutex(g_lock);
#ifdef __vita__
    sceKernelWaitThreadEnd(g_thread, NULL, NULL);
    sceKernelDeleteThread(g_thread);
    g_thread = -1;
#else
    SDL_WaitThread(g_thread, NULL);
    g_thread = NULL;
#endif
    SDL_DestroyCond(g_work); SDL_DestroyCond(g_idle); SDL_DestroyMutex(g_lock);
    g_started = false;
}
