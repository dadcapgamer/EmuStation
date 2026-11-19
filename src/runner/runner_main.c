/* runner_main.c - boots one game, runs the frame loop, hands back to the frontend. */
#include "runner.h"
#include "../common/launch.h"
#include "../common/library.h"
#include "../common/paths.h"
#include "../common/settings.h"
#include "../common/util.h"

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

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

Runner g_run;
uint32_t g_frame_hash;

static void draw_fps(Runner *r) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%.0f FPS", r->fps_shown);
    float w = ds_text_w(TS_CAPTION, buf) + 18;
    gfx_rrect(SCREEN_W - w - 12, 12, w, 24, 12, rgba(0x000000, 150));
    ds_text(TS_CAPTION, buf, SCREEN_W - w / 2 - 12, 16, rgb(0xFFFFFF), AL_CENTER);
}

/* Shown when the game cannot start, instead of silently bouncing back: an error sheet that
 * names what happened and the way out. `technical` is a footnote for people who care. */
static void fatal_screen(Runner *r, const char *title, const char *detail, const char *technical) {
    Nav *n = &r->nav;
    for (;;) {
        plat_poll(&r->in);
        nav_update(n, &r->in, 1 / 60.0f);
        if (r->in.quit || nav_hit(n, n->ok) || nav_hit(n, n->back)) break;
        gfx_begin_frame();
        const DsColors *c = ds();
        gfx_rect(0, 0, SCREEN_W, SCREEN_H, c->bg);
        float w = 460, h = 300, x = (SCREEN_W - w) / 2, y = (SCREEN_H - h) / 2 - 10;
        ds_sheet(x, y, w, h);
        icon_warning(x + w / 2, y + 46, 40, c->warning);
        ds_text_fit(TS_TITLE, title, x + w / 2, y + 80, w - 48, c->text, AL_CENTER);
        float th = ds_wrap(TS_CALLOUT, detail, x + 32, y + 120, w - 64, c->text2, AL_CENTER);
        if (technical) ds_text_fit(TS_FOOTNOTE, technical, x + w / 2, y + 128 + th, w - 64, c->text3, AL_CENTER);
        ds_button(x + 32, y + h - 28 - DS_BTN_L, w - 64, DS_BTN_L, DSB_PRIMARY, DS_FOCUSED, "Back to Crescent", NULL, n->ok);
        SDL_RenderPresent(r->plat.renderer);
    }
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
    theme_shutdown();
    gfx_shutdown();
    plat_shutdown(&r->plat);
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
    if (!plat_init(&r->plat, "Crescent")) return 1;
    gfx_init(r->plat.renderer);
    theme_init();
    nav_resolve_confirm(&r->nav);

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
    r->display_hz = (SDL_GetWindowDisplayMode(r->plat.window, &mode) == 0 && mode.refresh_rate > 0) ? mode.refresh_rate : 60;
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
    ui_toast(resumed ? "Resumed where you left off" : combo_hint[settings_get("input.menu_combo", NULL)]);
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

        plat_poll(&r->in);
        if (r->in.quit) runner_exit(r);
        nav_update(&r->nav, &r->in, r->dt);
        gfx_begin_frame();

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

        SDL_SetRenderDrawColor(r->plat.renderer, 0, 0, 0, 255);
        SDL_RenderClear(r->plat.renderer);
        video_draw(r, 1.0f);
        if (settings_get("display.show_fps", NULL) && !r->menu_open) draw_fps(r);
        if ((r->ff || r->ff_hold) && !r->menu_open) {
            gfx_rrect(12, 12, 48, 24, 12, rgba(0x000000, 150));
            icon_ff(36, 24, 18, rgb(0xFFFFFF));
        }
        qmenu_draw(r);
        ui_toast_draw(r->dt);
        if (shot) {
            shot_frames++;
            if (shot_frames == 40 && getenv("CRESCENT_SHOT_MENU")) { qmenu_open(r); r->menu.sel = 2; }
            if (shot_frames == (getenv("CRESCENT_SHOT_FRAME") ? atoi(getenv("CRESCENT_SHOT_FRAME")) : 90)) {
                SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, SCREEN_W, SCREEN_H, 32, SDL_PIXELFORMAT_ABGR8888);
                SDL_RenderReadPixels(r->plat.renderer, NULL, SDL_PIXELFORMAT_ABGR8888, s->pixels, s->pitch);
                stbi_write_png(shot, SCREEN_W, SCREEN_H, 4, s->pixels, s->pitch);
                SDL_FreeSurface(s);
                sram_save(r, true);
                state_save(r, 1);
                audio_shutdown();
                core_unload(r);
                exit(0);
            }
        }
        SDL_RenderPresent(r->plat.renderer);
    }
    runner_exit(r);
    return 0;
}
