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

#define OUT_RATE 48000
#define RING_FRAMES 8192          /* ~170 ms */
#define DRC_MAX 0.005

static int16_t g_ring[RING_FRAMES * 2];
static unsigned g_rd, g_wr; /* frame indices, single producer / single consumer */
static SDL_AudioDeviceID g_dev;
static double g_ratio, g_pos;
static int16_t g_prev[2];
static bool g_muted;
static int g_volume = 256;           /* 8.8 fixed point */

static unsigned ring_fill(void) { return (g_wr - g_rd) & (RING_FRAMES - 1); }

static void callback(void *ud, Uint8 *stream, int len) {
    int16_t *out = (int16_t *)stream;
    int frames = len / 4;
    for (int i = 0; i < frames; i++) {
        unsigned k = g_rd;
        if (k == __atomic_load_n(&g_wr, __ATOMIC_ACQUIRE)) { memset(out + i * 2, 0, (frames - i) * 4); return; }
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
    SDL_PauseAudioDevice(g_dev, 0);
}

static void push(int16_t l, int16_t r) {
    unsigned next = (g_wr + 1) & (RING_FRAMES - 1);
    if (next == __atomic_load_n(&g_rd, __ATOMIC_ACQUIRE)) return; /* full: drop */
    g_ring[g_wr * 2] = l;
    g_ring[g_wr * 2 + 1] = r;
    __atomic_store_n(&g_wr, next, __ATOMIC_RELEASE);
}

size_t audio_sample_batch(const int16_t *data, size_t frames) {
    if (!g_dev || g_muted || g_run.ff || g_run.ff_hold) return frames;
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

void audio_set_muted(bool m) {
    g_muted = m;
    if (m) g_rd = g_wr;
}

void audio_set_volume(int pct) { g_volume = CLAMP(pct, 0, 100) * 256 / 100; }

void audio_shutdown(void) {
    if (g_dev) SDL_CloseAudioDevice(g_dev);
    g_dev = 0;
}
