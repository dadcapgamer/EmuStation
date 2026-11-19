/* Crescent frontend: Library / Systems / Favorites / Settings tabs -> launch a core runner. */
#include "app.h"
#include "../common/launch.h"
#include "../common/paths.h"
#include "../common/settings.h"
#include "../common/util.h"
#include "../ui/art.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifndef __vita__
#include <libgen.h>
#endif

static App g_app;

void app_goto(App *a, ScreenId s, int dir) {
    a->screen = s;
    a->fade = ui_motion() ? 1.0f : 0;
    a->slide = ui_motion() ? 24.0f * dir : 0;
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

void app_cover(const Game *g, float x, float y, float w, float h, float r, bool with_title) {
    const SystemInfo *s = system_get(g->system);
    int iw = 0, ih = 0, missing = 0;
    SDL_Texture *art = art_get(s->id, g->path, g->title, &iw, &ih, &missing);
    if (art) {
        float fx, fy, fw, fh;
        gfx_fit(iw, ih, x, y, w, h, &fx, &fy, &fw, &fh);
        gfx_image_rounded(art, fx, fy, fw, fh, r, 1);
    } else {
        ds_cover(s->id, with_title ? g->title : NULL, x, y, w, h, r);
    }
}

/* ---------------------------------------------------------------- session */
void app_save_session(App *a) {
    Ini s;
    ini_init(&s);
    ini_set(&s, "screen", a->screen == SCR_GAMES ? "games" : "home");
    ini_set_int(&s, "tab", a->tab);
    if (a->sys_count) ini_set(&s, "home_system", system_get(a->systems[a->sys_sel])->id);
    if (a->screen == SCR_GAMES && a->cur_sys >= 0) ini_set(&s, "system", system_get(a->cur_sys)->id);
    if (a->games.count) ini_set(&s, "game", a->games.items[a->game_sel].path);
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
    a->tab = CLAMP(ini_get_int(&s, "tab", 0), 0, TAB_COUNT - 1);
    int hs = system_index(ini_get(&s, "home_system", ""));
    for (int i = 0; i < a->sys_count; i++)
        if (a->systems[i] == hs) { a->sys_sel = i; a->sys_anim = (float)i; }
    const char *game = ini_get(&s, "game", "");
    if (!strcmp(ini_get(&s, "screen", ""), "games")) {
        int idx = system_index(ini_get(&s, "system", ""));
        if (idx >= 0) { games_enter(a, idx); a->screen = SCR_GAMES; }
    } else if (a->tab == TAB_FAVORITES) {
        games_enter(a, SYS_FAVORITES);
    }
    for (int i = 0; i < a->games.count; i++)
        if (!strcmp(a->games.items[i].path, game)) { a->game_sel = i; a->game_sel_y = (float)i; }
    ini_free(&s);
}

/* ---------------------------------------------------------------- launch */
void app_launch(App *a, const Game *g, bool resume) {
    const SystemInfo *s = system_get(g->system);
    if (!launch_core_available(settings_core_for(s->id))) {
        ui_toast_kind("No emulator installed for this system", TOAST_ERROR);
        return;
    }
    app_save_session(a);
    settings_save();
    library_save();
    /* launch card stays on screen while the runner loads (LoadExec takes about a second) */
    const DsColors *c = ds();
    gfx_begin_frame();
    gfx_rect(0, 0, SCREEN_W, SCREEN_H, c->bg);
    float cw = 160, cx = (SCREEN_W - cw) / 2;
    app_cover(g, cx, 120, cw, cw, R_LG, false);
    ds_text(TS_FOOTNOTE, resume && app_has_auto_state(g) ? "Resuming" : "Starting", SCREEN_W / 2.0f, 304, c->text3, AL_CENTER);
    ds_text_fit(TS_TITLE, g->title, SCREEN_W / 2.0f, 324, SCREEN_W - 160, c->text, AL_CENTER);
    ds_progress_dots(SCREEN_W / 2.0f, 372, 4, 1);
    SDL_RenderPresent(a->plat.renderer);
    art_shutdown();
    ds_logos_free();
    theme_shutdown();
    gfx_shutdown();
    plat_shutdown(&a->plat);
    launch_game(settings_core_for(s->id), s->id, g->path, resume);
    exit(1); /* only reached when launching failed */
}

/* ---------------------------------------------------------------- frame */
static void frame(App *a, uint32_t injected) {
    plat_poll(&a->in);
    if (a->in.quit) a->quit = true;
    nav_update(&a->nav, &a->in, a->dt);
    a->nav.pressed |= injected;
    art_update();
    gfx_begin_frame();

    if (!sheets_update(a)) {
        if (a->screen == SCR_HOME) home_update(a);
        else games_update(a);
    }
    ui_hints_enable(a->sheet_kind == SHEET_NONE);
    if (a->screen == SCR_HOME) home_draw(a);
    else games_draw(a);
    ui_hints_enable(true);
    sheets_draw(a);

    if (a->fade > 0.001f) {
        gfx_rect(0, 0, SCREEN_W, SCREEN_H, col_alpha(ds()->bg, a->fade * 0.85f));
        a->fade = anim_smooth(a->fade, 0, 16, a->dt);
    }
    a->slide = anim_smooth(a->slide, 0, 16, a->dt);
    ui_toast_draw(a->dt);
}

/* ---- headless capture for design review: CRESCENT_SHOT=out.png CRESCENT_SCRIPT="R,ok,d" ---- */
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

static void capture(App *a, const char *path) {
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, SCREEN_W, SCREEN_H, 32, SDL_PIXELFORMAT_ABGR8888);
    SDL_RenderReadPixels(a->plat.renderer, NULL, SDL_PIXELFORMAT_ABGR8888, s->pixels, s->pitch);
    stbi_write_png(path, SCREEN_W, SCREEN_H, 4, s->pixels, s->pitch);
    SDL_FreeSurface(s);
}

static uint32_t script_button(const char *tok, App *a) {
    static const struct { const char *n; Button b; } m[] = {
        { "u", BTN_UP }, { "d", BTN_DOWN }, { "l", BTN_LEFT }, { "r", BTN_RIGHT }, { "L", BTN_L },
        { "R", BTN_R }, { "tri", BTN_TRIANGLE }, { "sq", BTN_SQUARE }, { "start", BTN_START },
        { "select", BTN_SELECT } };
    if (!strcmp(tok, "ok")) return BIT(a->nav.ok);
    if (!strcmp(tok, "back")) return BIT(a->nav.back);
    for (size_t i = 0; i < ARRAY_LEN(m); i++) if (!strcmp(tok, m[i].n)) return BIT(m[i].b);
    return 0;
}

int main(int argc, char **argv) {
    App *a = &g_app;
#ifndef __vita__
    if (!getenv("CRESCENT_BIN")) {
        char tmp[PATH_MAX_LEN];
        str_copy(tmp, sizeof(tmp), argv[0]);
        setenv("CRESCENT_BIN", dirname(tmp), 1);
    }
#endif
    paths_init(argc ? argv[0] : NULL);
    settings_load();
    if (!plat_init(&a->plat, "Crescent")) return 1;
    plat_set_cpu_clock(333); /* the menu does not need more */
    if (!gfx_init(a->plat.renderer)) { LOG("gfx init failed (fonts missing?)"); return 1; }
    theme_init();
    art_init();
    library_init();
    nav_resolve_confirm(&a->nav);

    home_enter(a);
    restore_session(a);

    const char *shot = getenv("CRESCENT_SHOT");
    char script[512] = "";
    str_copy(script, sizeof(script), getenv("CRESCENT_SCRIPT") ? getenv("CRESCENT_SCRIPT") : "");
    char *script_pos = script;
    int frames = 0;

    uint64_t last = plat_ticks_us();
    while (!a->quit) {
        uint64_t now = plat_ticks_us();
        a->dt = CLAMP((now - last) / 1e6f, 0.0f, 0.05f);
        if (shot) a->dt = 1.0f / 60.0f;
        last = now;
        a->time += a->dt;
        uint32_t injected = 0;
        if (shot && ++frames % 12 == 0 && *script_pos) { /* one scripted press every 12 frames */
            char tok[16];
            int n = 0;
            while (*script_pos && *script_pos != ',' && n < 15) tok[n++] = *script_pos++;
            tok[n] = 0;
            if (*script_pos == ',') script_pos++;
            injected = script_button(tok, a);
        }
        frame(a, injected);
        if (shot && !*script_pos && frames > 90 && frames % 12 == 11) {
            capture(a, shot);
            a->quit = true;
        }
        SDL_RenderPresent(a->plat.renderer);
    }
    settings_save();
    library_shutdown();
    art_shutdown();
    ds_logos_free();
    theme_shutdown();
    gfx_shutdown();
    plat_shutdown(&a->plat);
    return 0;
}
