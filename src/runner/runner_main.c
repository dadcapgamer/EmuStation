/* runner_main.c - boots one game, runs the frame loop, hands back to the frontend. */
#include "runner.h"
#include "../common/launch.h"
#include "../common/library.h"
#include "../common/paths.h"
#include "../common/settings.h"
#include "../common/util.h"
#include "../shared/prefs.h"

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
uint32_t g_frame_hash;

#ifndef __vita__
#include <libgen.h>
#endif

#define REN (fe_gfx_renderer())

/* Felt owns the window and input; the runner reads this frame's state into r->in (the core
 * wants the physical buttons, without the stick-as-D-pad Felt adds for menus). */
static void sync_input(Runner *r) {
    const FeInput *in = fe_in();
    InputState *s = &r->in;
    uint32_t prev = s->held;
    s->held = in->buttons;
    s->pressed = s->held & ~prev;
    s->released = prev & ~s->held;
    s->lx = (int16_t)(in->lx * 32767); s->ly = (int16_t)(in->ly * 32767);
    s->rx = (int16_t)(in->rx * 32767); s->ry = (int16_t)(in->ry * 32767);
    s->front.down = in->front.down; s->front.x = (int)in->front.x; s->front.y = (int)in->front.y;
    s->rear.down = in->rear.down; s->rear.x = (int)in->rear.x; s->rear.y = (int)in->rear.y;
    s->front_tapped = in->front.tapped;
    s->quit = in->quit;
}

/* A small dark pill over the game (FPS, fast-forward): neutral, never themed, so it reads on any
 * game picture. */
static FeRect pill(float x, float w) {
    FeRect r = fe_rect(x, FE_U(2), w, FE_H_BADGE);
    fe_fill(r, r.h * 0.5f, fe_hexa(0x000000, 0.6f));
    return r;
}

static void draw_overlays(Runner *r) {
    if (r->menu_open) return;
    if (settings_get("display.show_fps", NULL)) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%.0f FPS", r->fps_shown);
        float w = fe_ceil8(fe_txt_w(FE_T_TINY, buf) + FE_U(2));
        fe_txt_mid(FE_T_TINY, buf, pill(FE_SCREEN_W - FE_U(2) - w, w), fe_hex(0xFFFFFF), FE_AL_CENTER);
    }
    if (r->ff || r->ff_hold) {
        FeRect p = pill(FE_U(2), FE_U(6));
        fe_icon_next(fe_cx(p), fe_cy(p), 16, fe_hex(0xFFFFFF));
    }
}

/* Shown when the game cannot start, instead of silently bouncing back: a sheet that names what
 * happened and the way out. `technical` is a footnote for people who care. */
static void fatal_screen(Runner *r, const char *title, const char *detail, const char *technical) {
    (void)r;
    const float w = FE_U(60), pad = FE_U(4), disc = FE_U(6);
    while (fe_frame_begin()) {
        if (fe_pressed(FE_CONFIRM) || fe_pressed(FE_BACK)) break;
        const FeTheme *t = fe_theme();
        fe_backdrop();
        float cw = w - 2 * pad;
        float dh = fe_txt_wrap(FE_T_CALLOUT, detail, 0, 0, cw, fe_hexa(0, 0), FE_AL_LEFT, 0);
        float th = technical ? FE_U(1) + fe_txt_h(FE_T_META) : 0;
        float h = 2 * pad + disc + FE_U(2) + fe_txt_h(FE_T_TITLE) + FE_U(1) + dh + th + FE_U(4) + FE_H_BUTTON;
        FeRect box = fe_center(fe_screen(), w, fe_ceil8(h));
        box.x = roundf(box.x); box.y = roundf(box.y);
        FeRect c = fe_sheet(box, 1.f, true);
        float y = c.y;
        fe_circle(c.x + disc * 0.5f, y + disc * 0.5f, disc * 0.5f, fe_alpha(t->warning, 0.16f));
        fe_icon_warning(c.x + disc * 0.5f, y + disc * 0.5f, FE_GLYPH, t->warning);
        y += disc + FE_U(2);
        fe_txt_fit(FE_T_TITLE, title, c.x, y, c.w, t->text, FE_AL_LEFT);
        y += fe_txt_h(FE_T_TITLE) + FE_U(1);
        y += fe_txt_wrap(FE_T_CALLOUT, detail, c.x, y, c.w, t->text2, FE_AL_LEFT, 0);
        if (technical) fe_txt_fit(FE_T_META, technical, c.x, y + FE_U(1), c.w, t->text3, FE_AL_LEFT);
        FeButtonSpec back = { "Back to Crescent", NULL, FE_CONFIRM, FE_BTN_PRIMARY };
        FeRect br = fe_rect(c.x, fe_bottom(c) - FE_H_BUTTON, c.w, FE_H_BUTTON);
        if (fe_button(fe_id("fatal.back"), br, &back, true) == FE_G_TAP) break;
        FeHint hints[] = { { FE_CONFIRM, 0, "Back to Crescent" } };
        fe_hints(fe_frame_hints(), hints, 1);
        static int frames;
        if (getenv("CRESCENT_SHOT") && ++frames == 60) {   /* desktop design review */
            fe_gfx_end_frame();
            fe_screenshot(getenv("CRESCENT_SHOT"));
            exit(0);
        }
        fe_frame_end();
    }
    fe_app_shutdown();
    launch_frontend();
    exit(1);
}

void runner_exit(Runner *r) {
    /* Order matters: states need the core alive, and the screen should acknowledge the press. */
    const char *sid = r->sys->id;
    sram_save(r, true);
    if (settings_get("emu.autosave", sid)) state_save(r, -1);
    uint64_t secs = (plat_ticks_us() - r->session_start_us) / 1000000;
    library_init();
    library_add_playtime(system_index(sid), r->rom, (uint32_t)secs);
    library_shutdown();
    core_vars_save(r);
    settings_save();
    audio_shutdown();
    core_unload(r);
    video_shutdown(r);
    qmenu_free(r);
    fe_app_shutdown();
    launch_frontend();
    exit(0);
}

static void run_frames(Runner *r) {
    int n = 1;
    if (r->ff || r->ff_hold) {
        static const int speeds[] = { 2, 3, 4, 8 };
        n = speeds[settings_get("emu.ff_speed", NULL)];
    } else if (!r->vsync_locked) {
        /* display and core rates differ (PAL games, 120 Hz desktop monitors): pace by time */
        r->acc += r->dt * r->fps;
        n = (int)r->acc;
        r->acc -= n;
        if (n > 3) { n = 3; r->acc = 0; }
    }
    for (int i = 0; i < n; i++) {
        r->core.run();
        r->frames_this_sec++;
    }
}

int main(int argc, char **argv) {
    Runner *r = &g_run;
    const char *core_id = NULL, *system_id = NULL, *rom = NULL;
    bool fresh = false;
#ifdef CRESCENT_CORE_ID
    core_id = CRESCENT_CORE_ID;
#endif
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--core") && i + 1 < argc) core_id = argv[++i];
        else if (!strcmp(argv[i], "--system") && i + 1 < argc) system_id = argv[++i];
        else if (!strcmp(argv[i], "--rom") && i + 1 < argc) rom = argv[++i];
        else if (!strcmp(argv[i], "--fresh")) fresh = true;
    }
    paths_init(argv[0]);
    settings_load();
    prefs_init();
    char assets[PATH_MAX_LEN] = "";
#ifndef __vita__
    if (!getenv("CRESCENT_BIN")) {
        char tmp[PATH_MAX_LEN];
        str_copy(tmp, sizeof(tmp), argv[0]);
        setenv("CRESCENT_BIN", dirname(tmp), 1);
    }
    /* captures run in Felt's headless mode: hidden 1x window, fixed frame step, fixed clock */
    if (getenv("CRESCENT_SHOT")) setenv("FELT_SHOT", getenv("CRESCENT_SHOT"), 0);
    str_copy(assets, sizeof(assets), getenv("CRESCENT_ASSETS") ? getenv("CRESCENT_ASSETS") : getenv("CRESCENT_BIN"));
#endif
    FeAppConfig cfg = { .title = "Crescent", .asset_root = *assets ? assets : NULL, .theme = "assets/theme.md" };
    if (!fe_app_init(&cfg)) return 1;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) LOG("audio init: %s", SDL_GetError());
    prefs_apply();

    r->sys = system_id ? system_find(system_id) : NULL;
    if (!r->sys || !rom || !core_id) {
        r->sys = system_get(0);
        fatal_screen(r, "Nothing to run", "Start games from Crescent's library.", NULL);
    }
    str_copy(r->rom, sizeof(r->rom), rom);
    plat_set_cpu_clock(atoi(settings_get_id("emu.cpu_clock", r->sys->id)));

    if (!core_load(r, core_id)) {
        char tech[96];
        snprintf(tech, sizeof(tech), "Emulator: %s", core_id);
        fatal_screen(r, "Emulator missing", "This emulator isn't part of your Crescent install. Reinstall Crescent, or pick another emulator in the system settings.", tech);
    }
    if (!core_load_game(r, rom)) {
        char msg[400], tech[160];
        snprintf(msg, sizeof(msg), "The file may be damaged, or the game needs a BIOS file in %s/system.", paths_root());
        snprintf(tech, sizeof(tech), "Emulator: %s · %s", r->info.library_name, path_filename(rom));
        fatal_screen(r, "This game didn't start", msg, tech);
    }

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

    bool resumed = false;
    if (!fresh && settings_get("emu.autoload", r->sys->id) && state_exists(r, -1)) {
        r->core.run(); /* some cores need one frame before accepting a state */
        resumed = state_load(r, -1);
    }
    static const char *combo_hint[] = { "Select + Start for the menu", "L + R + Select for the menu",
                                        "Tap the top-right corner for the menu" };
    fe_toast_show(FE_TOAST_INFO, resumed ? "Resumed where you left off" : combo_hint[settings_get("input.menu_combo", NULL)]);
    const char *shot = getenv("CRESCENT_SHOT"); /* desktop design review: capture a frame and quit */
    int shot_frames = 0;

    r->session_start_us = plat_ticks_us();
    uint64_t last = plat_ticks_us();
    int sram_interval = atoi(settings_get_id("emu.sram_interval", NULL));
    while (!r->quit) {
        uint64_t now = plat_ticks_us();
        r->dt = CLAMP((now - last) / 1e6f, 0.0f, 0.1f);
        if (shot) r->dt = 1.0f / 60.0f;
        last = now;

        if (!fe_frame_begin()) runner_exit(r);
        sync_input(r);

        if (r->menu_open) qmenu_update(r);
        else if (input_check_hotkeys(r)) qmenu_open(r);
        if (!r->menu_open) run_frames(r);

        /* stats + periodic battery-save flush */
        r->fps_timer += r->dt;
        if (r->fps_timer >= 1.0f) {
            r->fps_shown = r->frames_this_sec / r->fps_timer;
            /* every 10 s: proves the loop, video and input are alive (see docs: Vita3K lessons) */
            static int tick_n;
            if (tick_n++ % 10 == 0) LOG("tick fps=%.1f frame_hash=%08x held=%04x touch=%d@%d,%d menu=%d", r->fps_shown, g_frame_hash,
                (unsigned)r->in.held, r->in.front.down, r->in.front.x, r->in.front.y, r->menu_open);
            r->frames_this_sec = 0;
            r->fps_timer = 0;
        }
        if (sram_interval > 0 && !r->menu_open) {
            r->sram_timer += r->dt;
            if (r->sram_timer >= sram_interval) { r->sram_timer = 0; sram_save(r, false); }
        }

        SDL_SetRenderDrawColor(REN, 0, 0, 0, 255);
        SDL_RenderClear(REN);
        video_draw(r, 1.0f);
        draw_overlays(r);
        qmenu_draw(r);
        if (shot) {
            shot_frames++;
            if (shot_frames == 40 && getenv("CRESCENT_SHOT_MENU")) { qmenu_open(r); r->menu.sel = atoi(getenv("CRESCENT_SHOT_MENU")); }
            if (shot_frames == (getenv("CRESCENT_SHOT_FRAME") ? atoi(getenv("CRESCENT_SHOT_FRAME")) : 90)) {
                fe_toast_draw();
                fe_gfx_end_frame();
                fe_screenshot(shot);
                sram_save(r, true);
                state_save(r, 1);
                audio_shutdown();
                core_unload(r);
                exit(0);
            }
        }
        fe_frame_end();
    }
    runner_exit(r);
    return 0;
}
