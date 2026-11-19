/* Crescent frontend: Library / Systems / Favorites / Settings tabs -> launch a core runner. */
#include "app.h"
#include "../common/launch.h"
#include "../common/paths.h"
#include "../common/settings.h"
#include "../common/util.h"
#include "../platform/platform.h"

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
static bool g_system_cross = true;   /* the console's own confirm button */

/* ---------------------------------------------------------------- settings -> Felt */
static const char *const k_themes[] = { "Dusk", "Daylight", "Ink" };

void app_apply_settings(void) {
    int theme = settings_get("ui.theme", NULL);
    fe_theme_set((FeMode)CLAMP(theme, 0, 2), 0);   /* accent 0: Moonlight, from assets/theme.md */
    int c = settings_get("ui.confirm", NULL);
    fe_set_confirm_cross(c == 0 ? g_system_cross : c == 1);
    fe_motion_enable(settings_get("ui.animations", NULL) != 0);
    fe_set_clock_24h(settings_get("ui.clock_24h", NULL) != 0);
}

/* Themes were Night / Day / OLED before Crescent moved to Felt. */
static void migrate_theme_name(void) {
    static const char *const old[] = { "Night", "Day", "OLED" };
    const char *cur = settings_theme_name();
    for (int i = 0; i < 3; i++)
        if (!str_cmp_ci(cur, old[i])) { ini_set(settings_ini(), "ui.theme", k_themes[i]); settings_save(); }
}

/* ---------------------------------------------------------------- helpers */
void app_goto(App *a, ScreenId s) {
    a->screen = s;
    fe_spring_set(fe_id("app.fade"), 1.f);
}

void app_hints(App *a, const FeHint *h, int n) {
    if (a->live) fe_hints(fe_frame_hints(), h, n);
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
        if (a->systems[i] == hs) fe_list_focus(&a->sys, i, 4.6f);
    const char *game = ini_get(&s, "game", "");
    if (!strcmp(ini_get(&s, "screen", ""), "games")) {
        int idx = system_index(ini_get(&s, "system", ""));
        if (idx >= 0) { games_enter(a, idx); a->screen = SCR_GAMES; }
    }
    for (int i = 0; i < a->games.count; i++)
        if (!strcmp(a->games.items[i].path, game)) fe_list_focus(&a->list, i, fe_frame_body().h / FE_H_ROW_DETAIL);
    ini_free(&s);
}

/* ---------------------------------------------------------------- launch */
void app_launch(App *a, const Game *g, bool resume) {
    const SystemInfo *s = system_get(g->system);
    if (!launch_core_available(settings_core_for(s->id))) {
        fe_toast_show(FE_TOAST_ERROR, "No emulator installed for this system");
        return;
    }
    app_save_session(a);
    settings_save();
    library_save();
    /* the launch card stays on screen while the runner loads (LoadExec takes about a second) */
    FeArt art = cover_art(g);
    fe_gfx_begin_frame();
    fe_ambient(fe_art_color(&art));
    fe_backdrop();
    FeRect ar = fe_rect(FE_SCREEN_W * 0.5f - FE_U(10), FE_U(13), FE_U(20), FE_U(20));
    fe_elevation(ar, FE_R_LG, FE_ELEV_3);
    fe_art(ar, FE_R_LG, &art);
    float y = fe_bottom(ar) + FE_U(4);
    fe_txt(FE_T_META, resume && app_resumes(g) ? "Resuming" : "Starting", FE_SCREEN_W * 0.5f, y, TH->text3, FE_AL_CENTER);
    fe_txt_fit(FE_T_TITLE, g->title, FE_SCREEN_W * 0.5f, y + FE_U(3), FE_SCREEN_W - FE_U(20), TH->text, FE_AL_CENTER);
    fe_spinner(FE_SCREEN_W * 0.5f, y + FE_U(10), FE_U(4), TH->text2);
    fe_gfx_end_frame();
    SDL_RenderPresent(fe_gfx_renderer());
    covers_shutdown();
    fe_app_shutdown();
    launch_game(settings_core_for(s->id), s->id, g->path, resume);
    exit(1); /* only reached when launching failed */
}

/* ---------------------------------------------------------------- frame */
static void frame(App *a) {
    covers_update();
    a->live = a->sheet_kind == SHEET_NONE;
    if (!a->live) sheets_input(a);
    if (a->screen == SCR_HOME) home_frame(a);
    else games_frame(a);
    sheets_draw(a);
    /* screen changes: the new screen fades up from the ground */
    float fade = fe_spring(fe_id("app.fade"), 0.f, FE_SPRING_GLIDE);
    if (fade > 0.01f) fe_fill(fe_screen(), 0, fe_alpha(TH->bg_bottom, fade * 0.85f));
}

/* ---- headless capture for design review: CRESCENT_SHOT=out.png CRESCENT_SCRIPT="R,ok,d" ---- */
static FeButton script_button(const char *tok) {
    static const struct { const char *n; FeButton b; } m[] = {
        { "u", FE_UP }, { "d", FE_DOWN }, { "l", FE_LEFT }, { "r", FE_RIGHT }, { "L", FE_L }, { "R", FE_R },
        { "tri", FE_TRIANGLE }, { "sq", FE_SQUARE }, { "start", FE_START }, { "select", FE_SELECT },
        { "ok", FE_CONFIRM }, { "back", FE_BACK } };
    for (size_t i = 0; i < ARRAY_LEN(m); i++) if (!strcmp(tok, m[i].n)) return m[i].b;
    return FE_NO_BTN;
}

int main(int argc, char **argv) {
    App *a = &g_app;
    char assets[PATH_MAX_LEN] = "";
#ifndef __vita__
    if (!getenv("CRESCENT_BIN")) {
        char tmp[PATH_MAX_LEN];
        str_copy(tmp, sizeof(tmp), argv[0]);
        setenv("CRESCENT_BIN", dirname(tmp), 1);
    }
    /* captures run in Felt's headless mode: hidden 1x window, fixed frame step, fixed clock */
    if (getenv("CRESCENT_SHOT")) setenv("FELT_SHOT", getenv("CRESCENT_SHOT"), 0);
    /* the build folder holds assets/ (Felt's fonts and icons, Crescent's logos and theme) */
    str_copy(assets, sizeof(assets), getenv("CRESCENT_ASSETS") ? getenv("CRESCENT_ASSETS") : getenv("CRESCENT_BIN"));
#endif
    paths_init(argc ? argv[0] : NULL);
    settings_load();
    settings_set_theme_names(k_themes, 3);
    migrate_theme_name();

    FeAppConfig cfg = { .title = "Crescent", .asset_root = *assets ? assets : NULL, .theme = "assets/theme.md" };
    if (!fe_app_init(&cfg)) return 1;
    plat_set_cpu_clock(333); /* the menu does not need more */
    g_system_cross = fe_confirm_btn() == FE_CROSS;
    app_apply_settings();
    covers_init();
    library_init();

    home_enter(a);
    restore_session(a);

    const char *shot = getenv("CRESCENT_SHOT");
    char script[512] = "";
    str_copy(script, sizeof(script), getenv("CRESCENT_SCRIPT") ? getenv("CRESCENT_SCRIPT") : "");
    char *pos = script;
    int frames = 0, done_at = -1;

    while (!a->quit && fe_frame_begin()) {
        if (shot && ++frames % 12 == 0 && *pos) {   /* one scripted press every 12 frames */
            char tok[16];
            int n = 0;
            while (*pos && *pos != ',' && n < 15) tok[n++] = *pos++;
            tok[n] = 0;
            if (*pos == ',') pos++;
            FeButton b = script_button(tok);
            if (b != FE_NO_BTN) fe_input_inject(b);
        }
        frame(a);
        if (shot && !*pos && done_at < 0) done_at = frames;
        if (shot && done_at >= 0 && frames - done_at > 90) {
            fe_toast_draw();
            fe_gfx_end_frame();
            fe_screenshot(shot);
            break;
        }
        fe_frame_end();
    }
    settings_save();
    library_shutdown();
    covers_shutdown();
    fe_app_shutdown();
    return 0;
}
