/* runner.h - the in-game half of EmuStation: a minimal, fast libretro host.
 *
 * One runner executable is built per core (Vita: app0:<core>_libretro.self, core linked statically).
 * On desktop a single runner dlopen()s cores/<core>_libretro.dylib for testing. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "libretro.h"
#include "../common/systems.h"
#include <SDL.h>
#include "astro/astro.h"
#include "../platform/platform.h"
#include "../shared/menu.h"

typedef struct CoreApi {
    void (*init)(void);
    void (*deinit)(void);
    unsigned (*api_version)(void);
    void (*get_system_info)(struct retro_system_info *);
    void (*get_system_av_info)(struct retro_system_av_info *);
    void (*set_environment)(retro_environment_t);
    void (*set_video_refresh)(retro_video_refresh_t);
    void (*set_audio_sample)(retro_audio_sample_t);
    void (*set_audio_sample_batch)(retro_audio_sample_batch_t);
    void (*set_input_poll)(retro_input_poll_t);
    void (*set_input_state)(retro_input_state_t);
    void (*set_controller_port_device)(unsigned, unsigned);
    void (*reset)(void);
    void (*run)(void);
    size_t (*serialize_size)(void);
    bool (*serialize)(void *, size_t);
    bool (*unserialize)(const void *, size_t);
    bool (*load_game)(const struct retro_game_info *);
    void (*unload_game)(void);
    void *(*get_memory_data)(unsigned);
    size_t (*get_memory_size)(unsigned);
    void *handle;
} CoreApi;

#define MAX_CORE_VARS 96
typedef struct CoreVar {
    char key[64];
    char desc[96];
    char values[24][48];
    int nvalues, cur;
} CoreVar;

typedef struct Runner {
    InputState in;        /* this frame's buttons, sticks and touch, from Astro (see runner_main.c) */
    float dt;

    CoreApi core;
    struct retro_system_info info;
    struct retro_system_av_info av;
    const SystemInfo *sys;
    char core_id[48];
    char rom[512];
    char title[160];                 /* the game's name from the library (--title), or the file name */
    /* the quick menu header, fitted to the panel once: measuring text is slow on the Vita, and
     * re-fitting a long title every frame cost 25 ms a frame */
    char menu_head[192];
    float menu_head_w;
    bool menu_head_opts;
    void *rom_data;
    size_t rom_size;
    bool game_loaded;

    /* video */
    enum retro_pixel_format fmt;
    SDL_Texture *tex, *sharp_tex;   /* sharp_tex: the frame upscaled k times on the CPU (sharp bilinear) */
    int tex_w, tex_h, fb_w, fb_h, sharp_w, sharp_h, sharp_k;
    unsigned rotation;
    int64_t slot_time;               /* when the previewed slot was saved, read once per slot (not per frame) */
    /* Frames from the core land in two CPU buffers (video.c): the core writes the back one (on the
     * emulation thread), video_publish() swaps it to the front, and the main thread uploads the
     * front one to the GPU once per new frame. fb_w/fb_h describe the front buffer. */
    uint8_t *fbuf[2];
    size_t fbuf_cap;
    int fbuf_w[2], fbuf_h[2];
    int front;
    bool back_ready;                 /* the core drew into the back buffer during this core.run() */
    uint32_t frame_seq, uploaded_seq;
    int uploaded_mode;               /* what the last upload filled: 1 tex, 2 sharp_tex (k = sharp_k) */
    SDL_Texture *fx_rows, *fx_cols;  /* screen effect patterns: one texel row / column per game line */
    int fx_key[6];                   /* what they were built for: effect, strength, width, height, screen width, height */
    SDL_BlendMode fx_blend;          /* how they combine with the game: darken (blend) or multiply (mod) */
    float fx_boost;                  /* how much brighter the game is drawn under a multiplied pattern */
    SDL_Texture *glow_tex;           /* CRT glow: a tiny blurred copy of the frame, added over it */
    int glow_w, glow_h;
    uint32_t glow_seq;               /* the frame it was made from */
    bool glow_ok;
    /* LCD ghosting: the previous frame stays in a second texture and is drawn faintly over the new one */
    SDL_Texture *tex_prev, *sharp_prev;
    int sharp_prev_w, sharp_prev_h;
    bool prev_ready;                 /* the *_prev texture holds the frame before, in the same mode and size */
    int prev_w, prev_h;              /* the size of the frame last uploaded */
    /* Colour (video.c): lookup tables applied to each frame as it uploads */
    int lut_mode;                    /* what they were built for: 0 none, 1 GBA screen, 2-7 tints (settings.c order) */
    uint16_t *lut565;                /* 65536 entries, RGB565 in, RGB565 out */
    uint16_t *lut_mix;               /* 3 x 3 x 256: each input channel's share of each output channel */
    uint8_t *lut_enc;                /* 3 x 4096: summed share to the output channel's 0-255 value */
    SDL_mutex *video_lock;
    bool av_changed;                 /* the core changed its video size: video_init() on the main thread */
    InputState in_core;              /* the input snapshot the core reads (taken when its frame starts) */
    uint32_t suppress_core;
    uint64_t core_us;                /* time spent inside core.run(), for the tick log */
    uint64_t core_max_us;            /* the longest single core.run() this second */
    bool menu_this_sec;              /* the quick menu was open at some point this second */
    uint32_t null_total;             /* frames the core sent without a picture, ever (monotonic) */

    /* timing */
    double fps, display_hz, acc;
    bool vsync_locked;
    bool ff;
    bool ff_keys;         /* fast-forward was started by a double tap: Cross stops it */
    int ff_mult;          /* frames per display refresh while fast-forwarding, else 1 */
    bool rewinding;       /* the core is idle and the main thread steps it back (rewind.c) */
    bool rewind_start;    /* nothing older is left: the oldest picture stays up */
    float main_us;        /* the main thread's own work in most frames, without the core or rewind's snapshots */
    uint64_t save_us;     /* time spent on snapshots, ever */
    int frames_this_sec;
    float fps_shown, fps_timer;
    uint64_t session_start_us;

    /* options */
    CoreVar vars[MAX_CORE_VARS];
    int nvars;
    bool vars_dirty;      /* GET_VARIABLE_UPDATE */
    bool vars_changed;    /* needs saving */

    /* menu */
    bool menu_open, menu_core_opts;
    retro_audio_buffer_status_callback_t audio_status_cb;   /* set by frame-skipping cores */
    unsigned frames_skipped;          /* frames the core didn't draw (duplicate), for the tick log */
    Menu menu;
    int slot;
    AsImage *slot_thumb;
    int slot_thumb_slot;
    AsImage *logo;        /* the system's logo, for the quick menu header */
    uint32_t suppress;    /* buttons held when the menu closed: ignored until released */
    uint32_t hold_back;   /* combo keys just pressed: kept from the game until the combo can't follow */
    uint32_t tap;         /* combo keys tapped too briefly to get past hold_back: replayed to the game */

    /* sram */
    float sram_timer;
    uint32_t sram_hash;

    bool quit;
} Runner;

extern Runner g_run;

/* core.c */
bool core_load(Runner *r, const char *core_id);
bool core_load_game(Runner *r, const char *path);
void core_unload(Runner *r);
void core_vars_load(Runner *r);
void core_vars_save(Runner *r);

/* video.c */
void video_init(Runner *r);
void video_refresh(const void *data, unsigned w, unsigned h, size_t pitch);
void video_draw(Runner *r, float alpha);
void video_shutdown(Runner *r);
/* Copies the last frame as RGBA8888 (caller frees). */
uint8_t *video_snapshot(Runner *r, int *w, int *h);

/* audio.c */
void audio_init(double in_rate, double core_fps, double display_hz);
void audio_set_rate(double in_rate, double core_fps, double display_hz);
void audio_sample(int16_t l, int16_t r);
size_t audio_sample_batch(const int16_t *data, size_t frames);
void audio_set_muted(bool muted);
void audio_prime(void);    /* top the ring up with silence before the game starts; core idle */
void audio_resume(void);   /* sound was held back (fast-forward): refill the ring from the core's next frame */
void audio_settle(void);   /* core thread, before each frame: keeps the ring full just after a start */
void audio_set_volume(int percent);
void audio_shutdown(void);
/* Sound buffer level for frame-skipping cores; returns false while muted or fast-forwarding. */
bool audio_buffer_status(unsigned *occupancy, bool *underrun_likely);

/* vfs.c: answers RETRO_ENVIRONMENT_GET_VFS_INTERFACE (version 2) with unbuffered POSIX files. */
bool vfs_provide(struct retro_vfs_interface_info *info);

/* emu_thread.c: the core on its own CPU core (see the file header). */
void emu_thread_start(Runner *r);
void emu_thread_stop(Runner *r);
void emu_thread_frames(Runner *r, int n);   /* main thread: n frames are due */
void emu_thread_pause(Runner *r);           /* main thread: returns once the core is idle */
void emu_thread_resume(Runner *r);
bool emu_threaded(void);
void emu_run_frame(Runner *r);              /* the core's thread, or the main thread while the core is idle */

/* rewind.c (see the file header). "Core idle" = after emu_thread_pause(). */
void rewind_sync(Runner *r);                /* core idle: follow the setting; starts or frees it */
void rewind_tick(Runner *r, uint64_t core_us);   /* the core's thread, after each frame */
void rewind_watch(Runner *r);               /* main thread, each display frame */
const char *rewind_unavailable(void);       /* core idle: why it can't start now, or NULL */
float rewind_seconds(Runner *r);            /* core idle: how far back it could go */
void rewind_begin(void);                    /* core idle, like the rest below */
bool rewind_step(Runner *r, bool *at_start);
void rewind_end(void);
float rewind_gone_back(void);               /* seconds, since rewind_begin() */
void rewind_shutdown(void);
void rewind_log(Runner *r);
/* video.c */
void video_publish(Runner *r);
/* Frames pushed and callback underruns since the last call, and the current ring fill. */
void audio_stats(unsigned *pushed, unsigned *underruns, unsigned *fill, unsigned *dropped);
void audio_producer_may_wait(bool on);   /* the core's thread may wait for room rather than drop */
uint64_t audio_waited_us(void);          /* time the core's thread spent waiting for room, ever */
unsigned audio_pushed_total(void);       /* frames queued since start (monotonic) */
bool audio_active(void);                 /* sound is playing (not muted, not fast-forwarding) */

/* input.c */
void input_poll_cb(void);
int16_t input_state_cb(unsigned port, unsigned device, unsigned index, unsigned id);
/* Returns true when the quick-menu shortcut fired this frame. */
bool input_check_hotkeys(Runner *r);
/* Double taps while playing: -1 the left side, 1 the right side, 0 none. */
int input_double_tap(Runner *r);
void input_double_tap_reset(void);

/* states.c */
bool state_save(Runner *r, int slot);   /* slot -1 = auto */
bool state_load(Runner *r, int slot);
bool state_exists(Runner *r, int slot);
int64_t state_time(Runner *r, int slot);
void state_path(Runner *r, int slot, char *dst, int cap, bool thumb);
void sram_load(Runner *r);
void sram_save(Runner *r, bool force);

/* quickmenu.c */
void qmenu_open(Runner *r);
void qmenu_update(Runner *r);
void qmenu_draw(Runner *r);
void qmenu_free(Runner *r);

void rewind_play_start(Runner *r);   /* runner_main.c: start rewinding, or say why not */
void runner_exit(Runner *r);
