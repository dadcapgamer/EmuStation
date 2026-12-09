/* EmuStation frontend: Library / Systems / Favorites / Settings tabs -> launch a core runner. */
#include "app.h"
#include "../shared/splash.h"
#include "../common/launch.h"
#include "../common/paths.h"
#include "../common/settings.h"
#include "../common/util.h"
#include "../platform/platform.h"
#include "../shared/prefs.h"

#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifndef __vita__
#include <libgen.h>
#endif

static App g_app;

/* ---------------------------------------------------------------- helpers */
void app_goto(App *a, ScreenId s) {
    a->screen = s;
    as_spring_set(as_id("app.fade"), 1.f);
}

void app_hints(App *a, const AsHint *h, int n) {
    if (a->live) as_hints(as_frame_hints(), h, n);
}

static void auto_state_path(const Game *g, char *p, int cap) {
    paths_for_game(p, cap, "states", system_get(g->system)->id, g->path, ".auto");
}

bool app_has_auto_state(const Game *g) {
    char p[PATH_MAX_LEN];
    auto_state_path(g, p, sizeof(p));
    return file_exists(p);
}

int64_t app_auto_state_time(const Game *g) {
    char p[PATH_MAX_LEN];
    auto_state_path(g, p, sizeof(p));
    struct stat st;
    return stat(p, &st) == 0 ? (int64_t)st.st_mtime : 0;
}

bool app_resumes(const Game *g) {
    return app_has_auto_state(g) && settings_get("emu.autoload", system_get(g->system)->id);
}

/* ---------------------------------------------------------------- session */
void app_save_session(App *a) {
    Ini s;
    ini_init(&s);
    ini_set(&s, "screen", a->screen == SCR_GAMES ? "games" : "home");
    ini_set_int(&s, "tab", a->tab);
    if (a->sys_count) ini_set(&s, "home_system", system_get(a->systems[a->sys.index])->id);
    if (a->screen == SCR_GAMES && a->cur_sys >= 0) ini_set(&s, "system", system_get(a->cur_sys)->id);
    if (a->games.count) ini_set(&s, "game", a->games.items[a->list.index].path);
    char p[PATH_MAX_LEN];
    paths_data(p, sizeof(p), "session.ini");
    ini_save(&s, p);
    ini_free(&s);
}

static void restore_session(App *a) {
    Ini s;
    ini_init(&s);
    char p[PATH_MAX_LEN];
    paths_data(p, sizeof(p), "session.ini");
    if (!ini_load(&s, p)) { ini_free(&s); return; }
    home_switch_tab(a, CLAMP(ini_get_int(&s, "tab", 0), 0, TAB_COUNT - 1));
    int hs = system_index(ini_get(&s, "home_system", ""));
    for (int i = 0; i < a->sys_count; i++)
        if (a->systems[i] == hs) as_list_focus(&a->sys, i, 4.6f);
    const char *game = ini_get(&s, "game", "");
    if (!strcmp(ini_get(&s, "screen", ""), "games")) {
        int idx = system_index(ini_get(&s, "system", ""));
        if (idx >= 0) { games_enter(a, idx); a->screen = SCR_GAMES; }
    }
    for (int i = 0; i < a->games.count; i++)
        if (!strcmp(a->games.items[i].path, game)) as_list_focus(&a->list, i, as_frame_body().h / AS_H_ROW_DETAIL);
    ini_free(&s);
}

/* ---------------------------------------------------------------- launch */
void app_launch(App *a, const Game *g, bool resume) { app_launch_slot(a, g, resume, -1); }

void app_launch_slot(App *a, const Game *g, bool resume, int slot) {
    const SystemInfo *s = system_get(g->system);
    LOG("launch: pressed play on %s", g->title);
    const char *core = library_core_for(g->system, g->path);   /* the game's own emulator, or the system's */
    if (!launch_core_available(core)) {
        as_toast_show(AS_TOAST_ERROR, "No emulator installed for this system");
        return;
    }
    app_save_session(a);
    settings_save();
    library_save();
    /* the launch card stays on screen while the runner loads (LoadExec takes about a second) */
    AsArt art = cover_art(g);
    as_gfx_begin_frame();
    as_ambient(as_art_color(&art));
    as_backdrop();
    AsRect ar = as_rect(AS_SCREEN_W * 0.5f - AS_U(10), AS_U(13), AS_U(20), AS_U(20));
    as_elevation(ar, AS_R_LG, AS_ELEV_3);
    as_art(ar, AS_R_LG, &art);
    float y = as_bottom(ar) + AS_U(4);
    char status[32];
    if (slot >= 0) snprintf(status, sizeof(status), slot ? "Loading slot %d" : "Loading backup", slot);
    else str_copy(status, sizeof(status), resume && app_resumes(g) ? "Resuming" : "Starting");
    as_txt(AS_T_META, status, AS_SCREEN_W * 0.5f, y, TH->text3, AS_AL_CENTER);
    as_txt_fit(AS_T_TITLE, g->title, AS_SCREEN_W * 0.5f, y + AS_U(3), AS_SCREEN_W - AS_U(20), TH->text, AS_AL_CENTER);
    as_spinner(AS_SCREEN_W * 0.5f, y + AS_U(10), AS_U(4), TH->text2);
    as_gfx_end_frame();
    SDL_RenderPresent(as_gfx_renderer());
    covers_shutdown();
    as_app_shutdown();
    LOG("launch: card shown, handing over to the emulator");
    int err = launch_game(core, s->id, g->path, g->title, resume, slot);
    launch_frontend_error(err);   /* only reached when launching failed: come back and say so */
    exit(1);
}

/* ---------------------------------------------------------------- frame */
static void frame(App *a) {
    covers_update();
    a->live = a->sheet_kind == SHEET_NONE;
    if (!a->live) sheets_input(a);
    if (a->screen == SCR_HOME) home_frame(a);
    else if (a->screen == SCR_GAMES) games_frame(a);
    else picker_frame(a);
    sheets_draw(a);
    /* screen changes: the new screen fades up from the ground */
    float fade = as_spring(as_id("app.fade"), 0.f, AS_SPRING_GLIDE);
    if (fade > 0.01f) as_fill(as_screen(), 0, as_alpha(TH->bg_bottom, fade * 0.85f));
}

/* ---- headless capture for design review: EMUSTATION_SHOT=out.png EMUSTATION_SCRIPT="R,ok,d" ---- */
static AsButton script_button(const char *tok) {
    static const struct { const char *n; AsButton b; } m[] = {
        { "u", AS_UP }, { "d", AS_DOWN }, { "l", AS_LEFT }, { "r", AS_RIGHT }, { "L", AS_L }, { "R", AS_R },
        { "tri", AS_TRIANGLE }, { "sq", AS_SQUARE }, { "start", AS_START }, { "select", AS_SELECT },
        { "ok", AS_CONFIRM }, { "back", AS_BACK } };
    for (size_t i = 0; i < ARRAY_LEN(m); i++) if (!strcmp(tok, m[i].n)) return m[i].b;
    return AS_NO_BTN;
}

static void astro_log(const char *line) { log_msg("%s", line); }

int main(int argc, char **argv) {
    App *a = &g_app;
    char assets[PATH_MAX_LEN] = "";
#ifndef __vita__
    if (!getenv("EMUSTATION_BIN")) {
        char tmp[PATH_MAX_LEN];
        str_copy(tmp, sizeof(tmp), argv[0]);
        setenv("EMUSTATION_BIN", dirname(tmp), 1);
    }
    /* captures run in Astro's headless mode: hidden 1x window, fixed frame step, fixed clock */
    if (getenv("EMUSTATION_SHOT")) setenv("ASTRO_SHOT", getenv("EMUSTATION_SHOT"), 0);
    /* the build folder holds assets/ (Astro's fonts and icons, EmuStation's logos and theme) */
    str_copy(assets, sizeof(assets), getenv("EMUSTATION_ASSETS") ? getenv("EMUSTATION_ASSETS") : getenv("EMUSTATION_BIN"));
#endif
    paths_init(argc ? argv[0] : NULL);
    LOG("frontend %s start%s%s", EMUSTATION_VERSION, argc > 1 ? ", arg " : "", argc > 1 ? argv[1] : "");
    settings_load();
    prefs_init();

    AsAppConfig cfg = { .title = "EmuStation", .asset_root = *assets ? assets : NULL, .theme = "assets/theme.md" };
    as_set_log(astro_log);   /* Astro's font loads and failures, in our log */
    if (!as_app_init(&cfg)) return 1;
    plat_set_cpu_clock(333); /* the menu does not need more */
    prefs_apply();
    /* the EmuStation card, the same one the game showed while leaving, until the first frame */
    bool returning = argc > 1 && !strcmp(argv[1], "--return");
    const char *status = returning ? "Returning home" : "Loading your library";
    splash_draw(status);
    LOG("frontend: card shown");
    covers_init();
    LOG("frontend: system covers ready");
    splash_draw(status);
    library_init();

    home_enter(a);
    restore_session(a);
    LOG("frontend: library and session loaded");
    if (library_rom_root_missing()) {   /* card swapped or folder deleted: say why the library changed */
        const char *saved = library_rom_root_saved(), *name = path_filename(saved);
        char msg[160];
        snprintf(msg, sizeof(msg), "ROM folder %s not found. Using the default.", *name ? name : saved);
        as_toast_show(AS_TOAST_ERROR, msg);
    }
    for (int i = 1; i + 1 < argc; i++) {
        if (!strcmp(argv[i], "--launch-error")) {
            char msg[96];
            snprintf(msg, sizeof(msg), "Couldn't start the game (error %s)", argv[i + 1]);
            as_toast_show(AS_TOAST_ERROR, msg);
        }
    }

    const char *shot = getenv("EMUSTATION_SHOT");
    char script[512] = "";
    str_copy(script, sizeof(script), getenv("EMUSTATION_SCRIPT") ? getenv("EMUSTATION_SCRIPT") : "");
    char *pos = script;
    int frames = 0, done_at = -1;

    while (!a->quit && as_frame_begin()) {
        if (shot && ++frames % 12 == 0 && *pos) {   /* one scripted press every 12 frames */
            char tok[16];
            int n = 0;
            while (*pos && *pos != ',' && n < 15) tok[n++] = *pos++;
            tok[n] = 0;
            if (*pos == ',') pos++;
            AsButton b = script_button(tok);
            if (b != AS_NO_BTN) as_input_inject(b);
        }
        frame(a);
        if (shot && !*pos && done_at < 0) done_at = frames;
        if (shot && done_at >= 0 && frames - done_at > 90) {
            as_toast_draw();
            as_gfx_end_frame();
            as_screenshot(shot);
            break;
        }
        as_frame_end();
        static bool first_shown;
        if (!first_shown) { first_shown = true; LOG("frontend: first frame on screen"); }
    }
    settings_save();
    library_shutdown();
    covers_shutdown();
    as_app_shutdown();
    return 0;
}
