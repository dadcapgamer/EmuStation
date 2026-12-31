/* runner_main.c - boots one game, runs the frame loop, hands back to the frontend. */
#include "runner.h"
#include "../common/launch.h"
#include "../common/library.h"
#include "../common/paths.h"
#include "../common/settings.h"
#include "../common/util.h"
#include "../shared/prefs.h"
#include "../shared/game_art.h"
#include "../shared/splash.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __vita__
/* Runners get most of the 365 MiB MAIN budget (ATTRIBUTE2=12): ROMs are loaded into RAM and
 * gpSP/PicoDrive allocate translation caches. Tune per core if one needs more (unverified). */
unsigned int _newlib_heap_size_user = 224 * 1024 * 1024;
const unsigned int sceUserMainThreadStackSize = 2 * 1024 * 1024;
#endif

Runner g_run;
extern uint32_t g_frame_hash;

#ifndef __vita__
#include <libgen.h>
#endif

#define REN (as_gfx_renderer())

/* Astro owns the window and input; the runner reads this frame's state into r->in (the core
 * wants the physical buttons, without the stick-as-D-pad Astro adds for menus). */
static int16_t stick16(float v) { return (int16_t)lrintf(fmaxf(-1.f, fminf(1.f, v)) * 32767.f); }

static void sync_input(Runner *r) {
    const AsInput *in = as_in();
    InputState *s = &r->in;
    uint32_t prev = s->held;
    s->held = in->buttons;
    s->pressed = s->held & ~prev;
    s->released = prev & ~s->held;
    /* Astro's sticks can slightly exceed -1 (the Vita reports full left/up as 0, and (0 - 128) / 127
     * = -1.008), and -1.008 * 32767 doesn't fit in an int16: it wrapped to +32430, so left read as
     * right and up as down. Clamp before converting. */
    s->lx = stick16(in->lx); s->ly = stick16(in->ly);
    s->rx = stick16(in->rx); s->ry = stick16(in->ry);
    s->front.down = in->front.down; s->front.x = (int)in->front.x; s->front.y = (int)in->front.y;
    s->front_tapped = in->front.tapped;
    s->quit = in->quit;
#ifndef __vita__
    /* desktop tests: EMUSTATION_TEST_INPUT="60:l,140:x,200:r" double-taps the left or right side, or
     * presses Cross, from that frame on */
    static int frame;
    static bool was_down;
    const char *t = getenv("EMUSTATION_TEST_INPUT");
    if (!t) return;
    frame++;
    s->held = 0;
    s->front.down = false;
    for (; t; t = strchr(t, ',') ? strchr(t, ',') + 1 : NULL) {
        int f; char c;
        if (sscanf(t, "%d:%c", &f, &c) != 2) break;
        int k = frame - f;
        if (c == 'x' && k >= 0 && k < 4) s->held |= BIT(BTN_CROSS);
        if ((c == 'l' || c == 'r') && ((k >= 0 && k < 3) || (k >= 7 && k < 10))) {
            s->front.down = true; s->front.x = c == 'l' ? 160 : 800; s->front.y = 300;
        }
    }
    s->pressed = s->held & ~prev;
    s->released = prev & ~s->held;
    s->front_tapped = s->front.down && !was_down;
    was_down = s->front.down;
#endif
}

/* A small dark pill over the game (FPS, fast-forward): neutral, never themed, so it reads on any
 * game picture. */
static AsRect pill(float x, float w) {
    AsRect r = as_rect(x, AS_U(2), w, AS_H_BADGE);
    as_fill(r, r.h * 0.5f, as_hexa(0x000000, 0.6f));
    return r;
}

/* Rewind and fast-forward ("shuttling"), started by a double tap, or from the quick menu on
 * PS TV, which has no touchscreen.
 *
 * Fast-forward from the quick menu leaves Cross to the game. Only a double tap makes Cross stop it. */
static void shuttle_stop(Runner *r) {
    input_double_tap_reset();
    r->menu_this_sec = true;   /* the sound was held back on purpose: no "audio trouble" for this second */
    if (r->rewinding) {
        rewind_end();
        r->rewinding = r->rewind_start = false;
        audio_set_muted(!settings_get("audio.enabled", r->sys->id));   /* refills the ring with silence first */
        emu_thread_resume(r);
    }
    r->ff = r->ff_keys = false;
}

void rewind_play_start(Runner *r) {
    emu_thread_pause(r);
    const char *why = rewind_unavailable();
    if (why) { emu_thread_resume(r); as_toast_show(AS_TOAST_INFO, why); return; }
    r->ff = r->ff_keys = false;
    r->rewinding = true;
    r->rewind_start = false;
    audio_set_muted(true);   /* silent while going back */
    rewind_begin();
    LOG("rewind: started");
}

static void shuttle_update(Runner *r) {
    if (((r->ff && r->ff_keys) || r->rewinding) && (r->in.pressed & BIT(BTN_CROSS))) {
        LOG("%s: stopped with Cross", r->rewinding ? "rewind" : "fast-forward");
        shuttle_stop(r);
        r->suppress |= BIT(BTN_CROSS);   /* this press isn't the game's */
        return;
    }
    int side = input_double_tap(r);
    if (side < 0) {   /* the same side again stops it; the other side switches */
        if (r->rewinding) shuttle_stop(r);
        else rewind_play_start(r);
    } else if (side > 0) {
        bool on = !r->ff;
        shuttle_stop(r);
        r->ff = r->ff_keys = on;
        LOG("fast-forward: %s with a double tap", on ? "started" : "stopped");
    }
}

/* What is running and how to stop it: icon, text, then the button. Tapping it stops too.
 * 8 · icon 16 · 8 · text · 16 · glyph 24 · 8 · "Stop" · 16, in a pill 32 high. */
static bool shuttle_pill(AsIcon icon, const char *text) {
    const AsColor white = as_hex(0xFFFFFF);
    const float x = AS_U(2), h = AS_U(4), tw = ceilf(as_txt_w(AS_T_TINY, text)), sw = ceilf(as_txt_w(AS_T_TINY, "Stop"));
    AsRect p = as_rect(x, AS_U(2), as_ceil8(AS_U(1) + 16 + AS_U(1) + tw + AS_U(2) + AS_GLYPH + AS_U(1) + sw + AS_U(2)), h);
    as_fill(p, h * 0.5f, as_hexa(0x000000, 0.6f));
    float cx = p.x + AS_U(1);
    icon(cx + 8, as_cy(p), 16, white);
    cx += 16 + AS_U(1);
    as_txt_mid(AS_T_TINY, text, as_rect(cx, p.y, tw + 1, h), white, AS_AL_LEFT);
    float sx = as_right(p) - AS_U(2) - sw;
    as_txt_mid(AS_T_TINY, "Stop", as_rect(sx, p.y, sw + 1, h), white, AS_AL_LEFT);
    as_glyph(AS_CROSS, sx - AS_U(1) - AS_GLYPH * 0.5f, as_cy(p), AS_GLYPH);
    return as_touch_item(as_id("shuttle.stop"), p, 0) == AS_G_TAP;
}

static void draw_overlays(Runner *r) {
    if (r->menu_open) return;
    if (settings_get("display.show_fps", NULL)) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%.0f FPS", r->fps_shown);
        float w = as_ceil8(as_txt_w(AS_T_TINY, buf) + AS_U(2));
        as_txt_mid(AS_T_TINY, buf, pill(AS_SCREEN_W - AS_U(2) - w, w), as_hex(0xFFFFFF), AS_AL_CENTER);
    }
    if (r->rewinding) {
        int s = (int)(rewind_gone_back() + 0.5f);
        char back[48], speed[16];
        settings_value_label(settings_find("emu.rewind_speed"), settings_get("emu.rewind_speed", NULL), speed, sizeof(speed));
        if (r->rewind_start) snprintf(back, sizeof(back), "%d:%02d back, the limit", s / 60, s % 60);
        else snprintf(back, sizeof(back), "%s  %d:%02d back", speed, s / 60, s % 60);
        if (shuttle_pill(as_icon_prev, back)) shuttle_stop(r);
    } else if (r->ff && r->ff_keys) {
        char speed[16];
        settings_value_label(settings_find("emu.ff_speed"), settings_get("emu.ff_speed", NULL), speed, sizeof(speed));
        if (shuttle_pill(as_icon_next, speed)) shuttle_stop(r);
    } else if (r->ff) {
        AsRect p = pill(AS_U(2), AS_U(6));
        as_icon_next(as_cx(p), as_cy(p), 16, as_hex(0xFFFFFF));
    }
}

/* Shown when the game cannot start, instead of silently bouncing back: a sheet that names what
 * happened and the way out. `technical` is a footnote for people who care. */
static void fatal_screen(Runner *r, const char *title, const char *detail, const char *technical) {
    (void)r;
    const float w = AS_U(60), pad = AS_U(4), disc = AS_U(6);
    while (as_frame_begin()) {
        if (as_pressed(AS_CONFIRM) || as_pressed(AS_BACK)) break;
        const AsTheme *t = as_theme();
        as_backdrop();
        float cw = w - 2 * pad;
        float dh = as_txt_wrap(AS_T_CALLOUT, detail, 0, 0, cw, as_hexa(0, 0), AS_AL_LEFT, 0);
        float th = technical ? AS_U(1) + as_txt_h(AS_T_META) : 0;
        float h = 2 * pad + disc + AS_U(2) + as_txt_h(AS_T_TITLE) + AS_U(1) + dh + th + AS_U(4) + AS_H_BUTTON;
        AsRect box = as_center(as_screen(), w, as_ceil8(h));
        box.x = roundf(box.x); box.y = roundf(box.y);
        AsRect c = as_sheet(box, 1.f, true);
        float y = c.y;
        as_circle(c.x + disc * 0.5f, y + disc * 0.5f, disc * 0.5f, as_alpha(t->warning, 0.16f));
        as_icon_warning(c.x + disc * 0.5f, y + disc * 0.5f, AS_GLYPH, t->warning);
        y += disc + AS_U(2);
        as_txt_fit(AS_T_TITLE, title, c.x, y, c.w, t->text, AS_AL_LEFT);
        y += as_txt_h(AS_T_TITLE) + AS_U(1);
        y += as_txt_wrap(AS_T_CALLOUT, detail, c.x, y, c.w, t->text2, AS_AL_LEFT, 0);
        if (technical) as_txt_fit(AS_T_META, technical, c.x, y + AS_U(1), c.w, t->text3, AS_AL_LEFT);
        AsButtonSpec back = { "Back to EmuStation", NULL, AS_CONFIRM, AS_BTN_PRIMARY };
        AsRect br = as_rect(c.x, as_bottom(c) - AS_H_BUTTON, c.w, AS_H_BUTTON);
        if (as_button(as_id("fatal.back"), br, &back, true) == AS_G_TAP) break;
        AsHint hints[] = { { AS_CONFIRM, 0, "Back to EmuStation" } };
        as_hints(as_frame_hints(), hints, 1);
        static int frames;
        if (getenv("EMUSTATION_SHOT") && ++frames == 60) {   /* desktop design review */
            as_gfx_end_frame();
            as_screenshot(getenv("EMUSTATION_SHOT"));
            exit(0);
        }
        as_frame_end();
    }
    as_app_shutdown();
    launch_frontend();
    exit(1);
}

void runner_exit(Runner *r) {
    /* Order matters: states need the core alive, and the screen should acknowledge the press
     * straight away (the EmuStation card covers saving and the hand-off back home). */
    const char *sid = r->sys->id;
    bool autosave = settings_get("emu.autosave", sid);
    uint64_t secs = (plat_ticks_us() - r->session_start_us) / 1000000;
    LOG("exit: leaving the game");
    if (r->rewinding) shuttle_stop(r);
    emu_thread_stop(r);   /* the core finishes its frame; everything below runs on this thread */
    splash_draw(autosave ? "Saving your game" : "Returning home");
    rewind_shutdown();
    sram_save(r, true);
    if (autosave) state_save(r, -1);
    LOG("exit: battery save and resume point written");
    splash_draw("Returning home");
    library_init();
    library_add_playtime(system_index(sid), r->rom, (uint32_t)secs);
    library_shutdown();
    core_vars_save(r);
    settings_save();
    audio_shutdown();
    core_unload(r);
    video_shutdown(r);
    qmenu_free(r);
    LOG("exit: handing over to EmuStation");
    as_app_shutdown();
    launch_frontend();
    exit(0);
}

static void run_frames(Runner *r) {
    int n = 1;
    static bool was_ff;
    bool ff = r->ff;
    if (was_ff && !ff) audio_resume();   /* the ring ran dry meanwhile */
    was_ff = ff;
    r->ff_mult = 1;
    if (r->ff) {
        static const int speeds[] = { 2, 3, 4, 8 };
        n = speeds[settings_get("emu.ff_speed", NULL)];
        r->ff_mult = n;
    } else if (!r->vsync_locked || r->dt < 0.66f / r->fps) {
        /* display and core rates differ (PAL games, 120 Hz desktop monitors), or the loop isn't
         * held by vsync at all (a hidden desktop window): pace by time */
        r->acc += r->dt * r->fps;
        n = (int)r->acc;
        r->acc -= n;
        if (n > 3) { n = 3; r->acc = 0; }
    }
    emu_thread_frames(r, n);   /* the emulation thread runs them (inline in desktop captures) */
}

/* Loading card: the same card the frontend shows when you pick a game (art, "Starting" or
 * "Resuming", title, spinner), drawn as soon as the runner has a screen and redrawn between the
 * slow steps, so the hand-off doesn't sit on a black screen while the core and the ROM load. */
typedef struct Loading { AsImage *art; AsArt fa; char title[160]; const char *status; } Loading;

static void loading_open(Loading *L, Runner *r, const char *title, bool resuming) {
    memset(L, 0, sizeof(*L));
    char stem[160];
    path_stem(stem, sizeof(stem), r->rom);
    str_copy(L->title, sizeof(L->title), title && *title ? title : stem);
    L->status = resuming ? "Resuming" : "Starting";
    int w = 0, h = 0;
    uint8_t *px = game_art_load(r->sys->id, r->rom, L->title, &w, &h);
    if (!px) {   /* no box art: the system cover, as in the library */
        char rel[64];
        snprintf(rel, sizeof(rel), "assets/logos/%s.png", r->sys->id);
        int lw = 0, lh = 0;
        uint8_t *logo = as_rgba_load(as_asset(rel), 0, &lw, &lh);
        L->art = game_art_system_cover(r->sys, logo, lw, lh);
        free(logo);
    } else {
        L->art = as_image_rgba(px, w, h);
        free(px);
    }
    AsArt fa = { L->art, L->title, NULL, as_hex(r->sys->color), NULL };
    L->fa = fa;
}

static void loading_draw(Loading *L) {
    const AsTheme *t = as_theme();
    as_gfx_begin_frame();
    as_ambient(as_art_color(&L->fa));
    as_backdrop();
    AsRect ar = as_rect(AS_SCREEN_W * 0.5f - AS_U(10), AS_U(13), AS_U(20), AS_U(20));
    as_elevation(ar, AS_R_LG, AS_ELEV_3);
    as_art(ar, AS_R_LG, &L->fa);
    float y = as_bottom(ar) + AS_U(4);
    as_txt(AS_T_META, L->status, AS_SCREEN_W * 0.5f, y, t->text3, AS_AL_CENTER);
    as_txt_fit(AS_T_TITLE, L->title, AS_SCREEN_W * 0.5f, y + AS_U(3), AS_SCREEN_W - AS_U(20), t->text, AS_AL_CENTER);
    as_spinner(AS_SCREEN_W * 0.5f, y + AS_U(10), AS_U(4), t->text2);
    as_gfx_end_frame();
#ifndef __vita__
    if (getenv("EMUSTATION_SHOT_LOADING")) { as_screenshot(getenv("EMUSTATION_SHOT_LOADING")); exit(0); }   /* design review */
#endif
    SDL_RenderPresent(REN);
}

static void loading_close(Loading *L) {
    if (L->art) as_image_free(L->art);
    L->art = NULL;
}

int main(int argc, char **argv) {
    Runner *r = &g_run;
    const char *core_id = NULL, *system_id = NULL, *rom = NULL, *title = NULL;
    bool fresh = false;
    int load_slot = -1;   /* --slot N: start from that save state (game details, Save states) */
#ifdef EMUSTATION_CORE_ID
    core_id = EMUSTATION_CORE_ID;
#endif
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--core") && i + 1 < argc) core_id = argv[++i];
        else if (!strcmp(argv[i], "--system") && i + 1 < argc) system_id = argv[++i];
        else if (!strcmp(argv[i], "--rom") && i + 1 < argc) rom = argv[++i];
        else if (!strcmp(argv[i], "--title") && i + 1 < argc) title = argv[++i];
        else if (!strcmp(argv[i], "--slot") && i + 1 < argc) load_slot = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--fresh")) fresh = true;
    }
    paths_init(argv[0]);
    LOG("runner %s start: system=%s rom=%s%s", core_id ? core_id : "?", system_id ? system_id : "?",
        rom ? rom : "?", fresh ? " fresh" : "");
    settings_load();
    prefs_init();
    char assets[PATH_MAX_LEN] = "";
#ifndef __vita__
    if (!getenv("EMUSTATION_BIN")) {
        char tmp[PATH_MAX_LEN];
        str_copy(tmp, sizeof(tmp), argv[0]);
        setenv("EMUSTATION_BIN", dirname(tmp), 1);
    }
    /* captures run in Astro's headless mode: hidden 1x window, fixed frame step, fixed clock */
    if (getenv("EMUSTATION_SHOT")) setenv("ASTRO_SHOT", getenv("EMUSTATION_SHOT"), 0);
    str_copy(assets, sizeof(assets), getenv("EMUSTATION_ASSETS") ? getenv("EMUSTATION_ASSETS") : getenv("EMUSTATION_BIN"));
#endif
    AsAppConfig cfg = { .title = "EmuStation", .asset_root = *assets ? assets : NULL, .theme = "assets/theme.md" };
    if (!as_app_init(&cfg)) {
        LOG("runner: UI init failed (%s)", SDL_GetError());
        launch_frontend_error(0x43524E31); /* "CRN1": the runner could not open its window */
        return 1;
    }
    LOG("runner: UI ready");
#ifndef __vita__   /* the Vita writes to sceAudioOut itself (audio.c) */
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) LOG("audio init: %s", SDL_GetError());
#endif
    prefs_apply();

    r->sys = system_id ? system_find(system_id) : NULL;
    if (!r->sys || !rom || !core_id) {
        r->sys = system_get(0);
        fatal_screen(r, "Nothing to run", "Start games from EmuStation's library.", NULL);
    }
    str_copy(r->rom, sizeof(r->rom), rom);
    if (title && *title) str_copy(r->title, sizeof(r->title), title);
    else path_stem(r->title, sizeof(r->title), rom);
    plat_set_cpu_clock(atoi(settings_get_id("emu.cpu_clock", r->sys->id)));

    if (load_slot >= 0 && !state_exists(r, load_slot)) { LOG("runner: slot %d not found, starting normally", load_slot); load_slot = -1; }
    bool will_resume = load_slot < 0 && !fresh && settings_get("emu.autoload", r->sys->id) && state_exists(r, -1);
    Loading load;
    loading_open(&load, r, title, will_resume);
    if (load_slot >= 0) load.status = load_slot ? "Loading save state" : "Loading backup";
    loading_draw(&load);
    LOG("runner: loading card shown");

    if (!core_load(r, core_id)) {
        char tech[96];
        snprintf(tech, sizeof(tech), "Emulator: %s", core_id);
        fatal_screen(r, "Emulator missing", "This emulator isn't part of your EmuStation install. Reinstall EmuStation, or pick another emulator in the system settings.", tech);
    }
    LOG("runner: core ready");
    loading_draw(&load);
    if (!core_load_game(r, rom)) {
        char msg[400], tech[160];
        snprintf(msg, sizeof(msg), "The file may be damaged, or the game needs a BIOS file in %s/system.", paths_root());
        snprintf(tech, sizeof(tech), "Emulator: %s · %s", r->info.library_name, path_filename(rom));
        fatal_screen(r, "This game didn't start", msg, tech);
    }

    LOG("runner: game started by the core");
    loading_draw(&load);

    SDL_DisplayMode mode;
    r->display_hz = (SDL_GetWindowDisplayMode(SDL_RenderGetWindow(REN), &mode) == 0 && mode.refresh_rate > 0) ? mode.refresh_rate : 60;
    r->vsync_locked = fabs(r->fps - r->display_hz) / r->display_hz < 0.02;
    LOG("%dx%d @ %.3f fps, audio %.0f Hz, display %.0f Hz (%s)", r->av.geometry.base_width, r->av.geometry.base_height,
        r->fps, r->av.timing.sample_rate, r->display_hz, r->vsync_locked ? "vsync-locked" : "timed");

    video_init(r);
    audio_init(r->av.timing.sample_rate, r->fps, r->display_hz);
    audio_set_volume(settings_get("audio.volume", NULL));
    audio_set_muted(!settings_get("audio.enabled", r->sys->id));
    sram_load(r);
    r->slot = 1;
    r->slot_thumb_slot = -99;

    LOG("runner: video, audio and battery save ready");
    bool resumed = false;
    if (will_resume || load_slot >= 0) {
        r->core.run(); /* some cores need one frame before accepting a state */
        resumed = state_load(r, load_slot >= 0 ? load_slot : -1);
        LOG("runner: %s loaded", load_slot >= 0 ? "save state" : "resume point");
        if (load_slot >= 0) r->slot = load_slot;   /* the quick menu starts on the slot you came from */
    }
    loading_close(&load);
    /* the warm-up frame and state load drained the silence primed at audio_init: refill it, and
     * keep it full through the slow first frames (audio_settle), or cores that skip by the audio
     * buffer skip nearly every frame for the first seconds */
    audio_prime();
    rewind_sync(r);
    emu_thread_start(r);
    /* always say how to reach the menu, also when resuming: it's the only way back out */
    const char *combo_id = settings_get_id("input.menu_combo", NULL);
    char combo_lbl[48];
    settings_value_label(settings_find("input.menu_combo"), settings_get("input.menu_combo", NULL), combo_lbl, sizeof(combo_lbl));
    char hint[96];
    char done[32] = "";
    if (resumed && load_slot >= 0) snprintf(done, sizeof(done), load_slot ? "Slot %d loaded · " : "Backup loaded · ", load_slot);
    else if (resumed) str_copy(done, sizeof(done), "Resumed · ");
    snprintf(hint, sizeof(hint), "%s%s for the menu", done, !strcmp(combo_id, "touch") ? "Tap the top-right corner" : combo_lbl);
    as_toast_show(AS_TOAST_INFO, hint);
    const char *shot = getenv("EMUSTATION_SHOT"); /* desktop design review: capture a frame and quit */
    int shot_frames = 0;

    r->session_start_us = plat_ticks_us();
    uint64_t last = plat_ticks_us();
    int sram_interval = atoi(settings_get_id("emu.sram_interval", NULL));
    while (!r->quit) {
        uint64_t now = plat_ticks_us();
        r->dt = CLAMP((now - last) / 1e6f, 0.0f, 0.1f);
        if (shot) r->dt = 1.0f / 60.0f;
        last = now;
        rewind_watch(r);

        /* frame timing for the tick log: slowest frame and average CPU work per frame */
        static float dt_max;
        static uint64_t work_sum, work_n;
        /* per-stage time (us), logged each second while the quick menu is open: emulation/input,
         * game picture, menu drawing (CPU), and present (Astro's flush + SDL_RenderPresent, which
         * waits for the GPU and vsync) */
        static uint64_t st_update, st_video, st_ui, st_present;
        dt_max = fmaxf(dt_max, r->dt);
        uint64_t work_start = now;
        if (!as_frame_begin()) runner_exit(r);
        static uint64_t st_begin;
        st_begin += plat_ticks_us() - work_start;   /* Astro: input polling, touch, animation clock */
        sync_input(r);

        if (r->menu_open) qmenu_update(r);
        else if (input_check_hotkeys(r)) { if (r->rewinding) shuttle_stop(r); input_double_tap_reset(); qmenu_open(r); }
        else shuttle_update(r);
        uint64_t core0 = r->core_us + r->save_us;
        if (r->rewinding && !r->menu_open) { if (!rewind_step(r, &r->rewind_start)) { shuttle_stop(r); as_toast_show(AS_TOAST_ERROR, "Couldn't rewind any further"); } }
        else if (!r->menu_open) run_frames(r);
        else r->menu_this_sec = true;
        uint64_t frame_core = r->core_us + r->save_us - core0;   /* the core's share, when it runs on this thread */
        uint64_t t_update = plat_ticks_us();

        /* stats + periodic battery-save flush */
        r->fps_timer += r->dt;
        if (r->fps_timer >= 1.0f) {
            r->fps_shown = r->frames_this_sec / r->fps_timer;
            /* every 10 s: proves the loop, video and input are alive (see docs: Vita3K lessons) */
            static int tick_n;
            unsigned pushed, under, fill, dropped;
            audio_stats(&pushed, &under, &fill, &dropped);
            /* any second that lost sound, whenever it happens (the tick below is only every 10 s) */
            if (dropped || (under > 20 && !r->menu_this_sec && !r->ff && !r->rewinding))
                LOG("audio trouble: %u frames dropped (buffer full), %u underruns, %u pushed, %.1f fps, %u empty frames, longest core run %.1f ms",
                    dropped, under, pushed, r->fps_shown, r->frames_skipped, r->core_max_us / 1000.0);
            if (tick_n++ % 10 == 0)
                LOG("tick fps=%.1f ff=%d skipped=%u core=%.1fms/frame slowest=%.1fms main=%.1fms%s picture=%.1fms fx=%s held=%04x lx=%d ly=%d menu=%d audio=%u/s under=%u fill=%u",
                    r->fps_shown, r->ff ? r->ff_mult : 0, r->frames_skipped, r->frames_this_sec ? r->core_us / 1000.0 / r->frames_this_sec : 0.0,
                    dt_max * 1000, work_n ? work_sum / work_n / 1000.0 : 0.0, emu_threaded() ? " (threaded)" : "",
                    work_n ? st_video / (double)work_n / 1000.0 : 0.0, settings_get_id("display.effect", r->sys->id),
                    (unsigned)r->in.held, r->in.lx, r->in.ly, r->menu_open, pushed, under, fill);
            if (tick_n % 10 == 1) rewind_log(r);
            static int menu_log_n;
            if (r->menu_open && work_n && menu_log_n++ % 5 == 0) {   /* every 5 s while the menu is open */
                extern uint64_t g_qm_time[4];
                double n = (double)work_n * 1000.0;
                LOG("menu frame avg: update %.1fms (input %.1f), picture %.1fms, menu %.1fms "
                    "(panel %.1f, header %.1f, rows %.1f, card+hints %.1f), present %.1fms (%llu frames)",
                    st_update / n, st_begin / n, st_video / n, st_ui / n,
                    g_qm_time[0] / n, g_qm_time[1] / n, g_qm_time[2] / n, g_qm_time[3] / n,
                    st_present / n, (unsigned long long)work_n);
            }
            r->frames_skipped = 0;
            r->core_us = 0;
            r->core_max_us = 0;
            r->menu_this_sec = r->menu_open;
            dt_max = 0; work_sum = work_n = 0;
            st_update = st_video = st_ui = st_present = st_begin = 0;
            { extern uint64_t g_qm_time[4]; memset(g_qm_time, 0, sizeof(g_qm_time)); }
            r->frames_this_sec = 0;
            r->fps_timer = 0;
        }
        if (sram_interval > 0 && !r->menu_open && !r->rewinding) {
            r->sram_timer += r->dt;
            if (r->sram_timer >= sram_interval) {   /* the core must be idle while its memory is read */
                r->sram_timer = 0;
                emu_thread_pause(r);
                sram_save(r, false);
                emu_thread_resume(r);
            }
        }

        SDL_SetRenderDrawColor(REN, 0, 0, 0, 255);
        SDL_RenderClear(REN);
        if (r->av_changed) { emu_thread_pause(r); video_init(r); emu_thread_resume(r); }
        video_draw(r, 1.0f);
        uint64_t t_video = plat_ticks_us();
        draw_overlays(r);
        qmenu_draw(r);
        uint64_t t_ui = plat_ticks_us();
        st_update += t_update - work_start; st_video += t_video - t_update; st_ui += t_ui - t_video;
        if (shot) {
            shot_frames++;
            if (shot_frames == 40 && getenv("EMUSTATION_SHOT_MENU")) { qmenu_open(r); r->menu.sel = atoi(getenv("EMUSTATION_SHOT_MENU")); }
            if (shot_frames == (getenv("EMUSTATION_SHOT_FRAME") ? atoi(getenv("EMUSTATION_SHOT_FRAME")) : 90)) {
                as_toast_draw();
                as_gfx_end_frame();
                as_screenshot(shot);
                sram_save(r, true);
                state_save(r, 1);
                audio_shutdown();
                core_unload(r);
                exit(0);
            }
        }
        work_sum += plat_ticks_us() - work_start;   /* everything up to present (vsync wait excluded) */
        work_n++;
        if (!r->menu_open && !r->rewinding) {   /* what rewind must leave room for, when the core shares this thread */
            float mine = (float)(plat_ticks_us() - work_start);
            if (!emu_threaded()) mine -= frame_core;
            /* the average plus the usual spread: one slow frame hardly moves it */
            static float mean, spread;
            mine = MIN(mine, 1e6f / r->display_hz);   /* the first frames are far slower than the rest */
            mean += (mine - mean) * (mean ? 0.1f : 1.f);
            spread += (fabsf(mine - mean) - spread) * 0.1f;
            r->main_us = mean + spread;
        }
        uint64_t t_present0 = plat_ticks_us();
        as_frame_end();
        st_present += plat_ticks_us() - t_present0;
        static bool first_shown;
        if (!first_shown) { first_shown = true; LOG("runner: first game frame on screen"); }
    }
    runner_exit(r);
    return 0;
}
