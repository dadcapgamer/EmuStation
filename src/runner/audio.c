/* audio.c - core audio -> 48 kHz stereo with dynamic rate control.
 *
 * The runner is locked to the display (60 Hz) while cores run at 59.73 (GB) or 60.10 (NES) fps,
 * so the core's audio arrives slightly too fast or slow. A linear resampler converts to 48 kHz
 * and nudges its ratio by up to ±0.5% to keep the ring buffer half full: no crackles, no drift,
 * inaudible pitch change (the RetroArch "dynamic rate control" approach). */
#include "runner.h"
#include "../common/util.h"

#include <SDL.h>
#include <string.h>

#ifdef __vita__
/* On the Vita the output goes straight to sceAudioOut from our own thread (as EMU4Vita and
 * RetroArch do) instead of through SDL's audio driver, which played nothing on hardware. */
#include <psp2/audioout.h>
#include <psp2/kernel/threadmgr.h>
#define GRAIN 512                 /* frames per sceAudioOutOutput, a multiple of 64 */
static int g_port = -1;
static SceUID g_thread = -1;
static volatile bool g_run_thread;
#endif

#define OUT_RATE 48000
#define RING_FRAMES 8192          /* ~170 ms */
#define DRC_MAX 0.005

static int16_t g_ring[RING_FRAMES * 2];
static unsigned g_rd, g_wr; /* frame indices, single producer / single consumer */
static SDL_AudioDeviceID g_dev;   /* desktop; on the Vita, nonzero while the port is open */
static unsigned g_pushed, g_underruns;   /* stats for the runner's tick log */
static double g_ratio, g_pos;
static int16_t g_prev[2];
static bool g_muted;
static int g_volume = 256;           /* 8.8 fixed point */

static unsigned ring_fill(void) { return (g_wr - g_rd) & (RING_FRAMES - 1); }
static void prime(void);
static int g_settle;   /* frames left in which audio_settle() keeps the ring topped up */
void audio_prime(void) { if (g_dev && !g_muted) prime(); g_settle = 30; }
/* Called by whichever thread runs the core, just before each frame (so it's the ring's only
 * producer). For the first 30 frames after audio_prime() it refills the silence: the first frames
 * of a game are slow (39 ms on the Vita), and each one drained the ring below the level where
 * frame-skipping cores skip, so PicoDrive skipped nearly every frame for two seconds after a
 * resume. After that, a core that really can't keep up skips frames as intended. */
void audio_settle(void) { if (g_settle > 0) { g_settle--; if (g_dev && !g_muted && !g_run.ff) prime(); } }

void audio_resume(void) { g_settle = 30; }

static void callback(void *ud, Uint8 *stream, int len) {
    int16_t *out = (int16_t *)stream;
    int frames = len / 4;
    for (int i = 0; i < frames; i++) {
        unsigned k = g_rd;
        if (k == __atomic_load_n(&g_wr, __ATOMIC_ACQUIRE)) { memset(out + i * 2, 0, (frames - i) * 4); g_underruns++; return; }
        out[i * 2] = (int16_t)((g_ring[k * 2] * g_volume) >> 8);
        out[i * 2 + 1] = (int16_t)((g_ring[k * 2 + 1] * g_volume) >> 8);
        __atomic_store_n(&g_rd, (k + 1) & (RING_FRAMES - 1), __ATOMIC_RELEASE);
    }
}

void audio_set_rate(double in_rate, double core_fps, double display_hz) {
    if (in_rate <= 0) in_rate = 44100;
    /* when vsync-locked, the core produces in_rate * display_hz / core_fps samples per second */
    double effective = in_rate;
    if (core_fps > 0 && display_hz > 0 && SDL_fabs(core_fps - display_hz) / display_hz < 0.02)
        effective = in_rate * display_hz / core_fps;
    g_ratio = OUT_RATE / effective;
}

#ifdef __vita__
static int audio_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    static int16_t buf[2][GRAIN * 2];
    int b = 0;
    while (g_run_thread) {
        callback(NULL, (Uint8 *)buf[b], sizeof(buf[b]));
        sceAudioOutOutput(g_port, buf[b]);   /* blocks until the previous buffer has played */
        b ^= 1;
    }
    return 0;
}

void audio_init(double in_rate, double core_fps, double display_hz) {
    audio_set_rate(in_rate, core_fps, display_hz);
    g_port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, GRAIN, OUT_RATE, SCE_AUDIO_OUT_MODE_STEREO);
    if (g_port < 0) { LOG("audio: sceAudioOutOpenPort failed 0x%08X", (unsigned)g_port); return; }
    int vol[2] = { SCE_AUDIO_VOLUME_0DB, SCE_AUDIO_VOLUME_0DB };
    sceAudioOutSetVolume(g_port, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH, vol);
    g_run_thread = true;
    g_thread = sceKernelCreateThread("emustation_audio", audio_thread, 0x10000100 - 10, 0x4000, 0, 0, NULL);
    if (g_thread < 0) { LOG("audio: thread failed 0x%08X", (unsigned)g_thread); sceAudioOutReleasePort(g_port); g_port = -1; return; }
    sceKernelStartThread(g_thread, 0, NULL);
    g_dev = 1;
    prime();
    LOG("audio: sceAudioOut port %d, %d Hz, %d-frame grain", g_port, OUT_RATE, GRAIN);
}
#else
void audio_init(double in_rate, double core_fps, double display_hz) {
    audio_set_rate(in_rate, core_fps, display_hz);
    SDL_AudioSpec want = {0}, have;
    want.freq = OUT_RATE;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 512;
    want.callback = callback;
    g_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (!g_dev) { LOG("audio: %s", SDL_GetError()); return; }
    LOG("audio: SDL %s, %d Hz, %d-frame buffer", SDL_GetCurrentAudioDriver(), have.freq, have.samples);
    prime();
    SDL_PauseAudioDevice(g_dev, 0);
}
#endif

static unsigned g_dropped;   /* frames that didn't fit in the ring (per stats period) */
static unsigned g_pushed_total;   /* every frame ever queued, for audio_pushed_total() */
/* The core's own thread may wait for room instead of dropping sound. Gambatte, while a game has
 * its screen off, emulates a long stretch in one run and hands over all its sound at once: far more
 * than the ring holds. Dropping it starved the sound and the game seemed to slow right down.
 * Waiting paces that run to real time instead. Never on the main thread (it draws the UI), and at
 * most a second per batch, so a stopped audio device can't hang the core. */
static bool g_may_wait;
static int g_wait_left_ms;
static uint64_t g_waited_us;
uint64_t audio_waited_us(void) { return g_waited_us; }
void audio_producer_may_wait(bool on) { g_may_wait = on; }
unsigned audio_pushed_total(void) { return __atomic_load_n(&g_pushed_total, __ATOMIC_RELAXED); }
bool audio_active(void) { return g_dev && !g_muted && !g_run.ff; }
static void push(int16_t l, int16_t r) {
    unsigned next = (g_wr + 1) & (RING_FRAMES - 1);
    while (next == __atomic_load_n(&g_rd, __ATOMIC_ACQUIRE)) {   /* full */
        if (!g_may_wait || g_wait_left_ms <= 0) { g_dropped++; return; }
        uint64_t t0 = plat_ticks_us();
        SDL_Delay(1);
        g_waited_us += plat_ticks_us() - t0;
        g_wait_left_ms--;
    }
    g_pushed++;
    __atomic_add_fetch(&g_pushed_total, 1, __ATOMIC_RELAXED);
    g_ring[g_wr * 2] = l;
    g_ring[g_wr * 2 + 1] = r;
    __atomic_store_n(&g_wr, next, __ATOMIC_RELEASE);
}

size_t audio_sample_batch(const int16_t *data, size_t frames) {
    if (!g_dev || g_muted || g_run.ff) return frames;
    g_wait_left_ms = 1000;
    double fill = (double)ring_fill() / RING_FRAMES;
    double ratio = g_ratio * (1.0 + DRC_MAX * (1.0 - 2.0 * fill * 2.0)); /* target 25% fill */
    double step = 1.0 / ratio;
    for (size_t i = 0; i < frames; i++) {
        int16_t l = data[i * 2], r = data[i * 2 + 1];
        while (g_pos < 1.0) {
            push((int16_t)(g_prev[0] + (l - g_prev[0]) * g_pos), (int16_t)(g_prev[1] + (r - g_prev[1]) * g_pos));
            g_pos += step;
        }
        g_pos -= 1.0;
        g_prev[0] = l;
        g_prev[1] = r;
    }
    return frames;
}

void audio_sample(int16_t l, int16_t r) {
    int16_t f[2] = { l, r };
    audio_sample_batch(f, 1);
}

/* Fills the ring with silence up to the level dynamic rate control aims for (25%, ~43 ms). Called
 * whenever sound starts or resumes: from empty, the ±0.5% rate control took seconds to refill the
 * ring, and frame-skipping cores, seeing an empty buffer, skipped almost every frame meanwhile
 * (the stutter after closing the quick menu, and for a second after a resume, whose state load
 * outlasted the priming at audio_init). Only from the ring's producer side: the main thread with
 * the core idle, or the core's own thread (audio_settle). */
static void prime(void) {
    unsigned target = RING_FRAMES / 4;
    while (ring_fill() < target) {
        unsigned next = (g_wr + 1) & (RING_FRAMES - 1);
        if (next == __atomic_load_n(&g_rd, __ATOMIC_ACQUIRE)) break;
        g_ring[g_wr * 2] = g_ring[g_wr * 2 + 1] = 0;
        __atomic_store_n(&g_wr, next, __ATOMIC_RELEASE);
    }
}

void audio_set_muted(bool m) {
    bool was = g_muted;
    g_muted = m;
    if (m) g_rd = g_wr;
    else if (was || ring_fill() == 0) { prime(); g_settle = 30; }
}

void audio_set_volume(int pct) { g_volume = CLAMP(pct, 0, 100) * 256 / 100; }

/* For cores that skip frames by the audio buffer (RETRO_ENVIRONMENT_SET_AUDIO_BUFFER_STATUS_CALLBACK).
 * Occupancy is relative to the level dynamic rate control aims for (25% of the ring), which reads
 * as 50%: below 25% (about 21 ms of sound left) an underrun is likely and the core should skip.
 * Inactive while muted or fast-forwarding, when no sound is queued on purpose. */
bool audio_buffer_status(unsigned *occupancy, bool *underrun_likely) {
    bool active = g_dev && !g_muted && !g_run.ff;
    unsigned target = RING_FRAMES / 4;
    unsigned occ = ring_fill() * 50 / target;
    if (occ > 100) occ = 100;
    *occupancy = active ? occ : 0;
    *underrun_likely = active && occ < 25;
    return active;
}

void audio_stats(unsigned *pushed, unsigned *underruns, unsigned *fill, unsigned *dropped) {
    *pushed = g_pushed; *underruns = g_underruns; *fill = ring_fill(); *dropped = g_dropped;
    g_pushed = g_underruns = g_dropped = 0;
}

void audio_shutdown(void) {
#ifdef __vita__
    if (g_thread >= 0) {
        g_run_thread = false;
        sceKernelWaitThreadEnd(g_thread, NULL, NULL);
        sceKernelDeleteThread(g_thread);
        g_thread = -1;
    }
    if (g_port >= 0) sceAudioOutReleasePort(g_port);
    g_port = -1;
#else
    if (g_dev) SDL_CloseAudioDevice(g_dev);
#endif
    g_dev = 0;
}
