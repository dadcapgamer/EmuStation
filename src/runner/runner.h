/* runner.h - the in-game half of Crescent: a minimal, fast libretro host.
 *
 * One runner executable is built per core (Vita: app0:cores/<core>.self, core linked statically).
 * On desktop a single runner dlopen()s cores/<core>_libretro.dylib for testing. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "libretro.h"
#include "../common/systems.h"
#include <SDL.h>
#include "felt/felt.h"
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
    InputState in;        /* this frame's buttons, sticks and touch, from Felt (see runner_main.c) */
    float dt;

    CoreApi core;
    struct retro_system_info info;
    struct retro_system_av_info av;
    const SystemInfo *sys;
    char core_id[48];
    char rom[512];
    void *rom_data;
    bool game_loaded;

    /* video */
    enum retro_pixel_format fmt;
    SDL_Texture *tex, *sharp_rt;
    int tex_w, tex_h, fb_w, fb_h, sharp_w, sharp_h;
    unsigned rotation;
    bool frame_ready;
    uint8_t *frame_copy;  /* last core frame, packed, in the texture's format: for thumbnails */
    size_t frame_copy_cap;

    /* timing */
    double fps, display_hz, acc;
    bool vsync_locked;
    bool ff, ff_hold;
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
    Menu menu;
    int slot;
    FeImage *slot_thumb;
    int slot_thumb_slot;
    FeImage *logo;        /* the system's logo, for the quick menu header */
    uint32_t suppress;    /* buttons held when the menu closed: ignored until released */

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
void audio_set_volume(int percent);
void audio_shutdown(void);

/* input.c */
void input_poll_cb(void);
int16_t input_state_cb(unsigned port, unsigned device, unsigned index, unsigned id);
/* Returns true when the quick-menu shortcut fired this frame. */
bool input_check_hotkeys(Runner *r);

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

void runner_exit(Runner *r);
