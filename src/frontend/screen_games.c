/* Game lists and the sheets that act on games.
 *
 *   List (Favorites tab, or one system opened from Systems):
 *     ✕ play / resume   □ favourite   △ game sheet   L/R jump by letter   ○ back (system list)
 *   Game sheet:   Resume is the only button; rows for favourite, emulator, system settings and
 *                 Start over (which asks first and keeps the old resume point in slot 0).
 *   System sheet: per-system overrides (emulator, display, controls, emulation). */
#include "app.h"
#include "../common/launch.h"
#include "../common/paths.h"
#include "../common/settings.h"
#include "../common/util.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define LIST_X DS_MARGIN
#define LIST_W 466.0f
#define ROW_H 60.0f
#define PANEL_X 532.0f
#define PANEL_W (SCREEN_W - DS_MARGIN - PANEL_X)

enum { G_RESUME = 1, G_FAV, G_CORE, G_SYS, G_RESTART };
enum { S_CORE = 100, S_OPT_BASE = 200 };

/* ---------------------------------------------------------------- helpers */
static int installed_cores(const SystemInfo *s) {
    int n = 0;
    for (int i = 0; i < system_core_count(s); i++) n += launch_core_available(s->cores[i].id) ? 1 : 0;
    return n;
}

static void cycle_core(const SystemInfo *s, int dir) {
    int n = system_core_count(s), cur = 0;
    const char *id = settings_core_for(s->id);
    for (int i = 0; i < n; i++) if (!strcmp(s->cores[i].id, id)) cur = i;
    for (int step = 1; step <= n; step++) {
        const char *next = s->cores[((cur + dir * step) % n + n) % n].id;
        if (launch_core_available(next)) { settings_set_core_for(s->id, next); break; }
    }
    settings_save();
}

static char first_letter(const Game *g) {
    const char *t = g->title;
    if (!strncmp(t, "The ", 4)) t += 4;
    char c = (char)toupper((unsigned char)*t);
    return isalpha((unsigned char)c) ? c : '#';
}

static void jump_letter(App *a, int dir) {
    if (!a->games.count) return;
    char cur = first_letter(&a->games.items[a->game_sel]);
    int i = a->game_sel;
    if (dir > 0) {
        while (i < a->games.count - 1 && first_letter(&a->games.items[i]) == cur) i++;
    } else {
        if (i > 0 && first_letter(&a->games.items[i - 1]) != cur) i--;
        char target = first_letter(&a->games.items[i]);
        while (i > 0 && first_letter(&a->games.items[i - 1]) == target) i--;
    }
    a->game_sel = i;
    a->jump_letter[0] = first_letter(&a->games.items[i]);
    a->jump_letter[1] = 0;
    a->jump_t = 0.8f;
}

static void set_favorite(App *a, Game *g, bool fav) {
    library_set_favorite(g, fav);
    for (int i = 0; i < a->games.count; i++)
        if (!strcmp(a->games.items[i].path, g->path)) a->games.items[i].favorite = fav;
    for (int i = 0; i < a->recent_count; i++)
        if (!strcmp(a->recent[i].path, g->path)) a->recent[i].favorite = fav;
    ui_toast_kind(fav ? "Added to favorites" : "Removed from favorites", TOAST_SUCCESS);
}

static bool resumes(const Game *g) {
    return app_has_auto_state(g) && settings_get("emu.autoload", system_get(g->system)->id);
}

/* ---------------------------------------------------------------- list */
void games_enter(App *a, int sys) {
    a->cur_sys = sys;
    if (sys == SYS_FAVORITES) library_favorites(&a->games);
    else {
        library_scan_system(sys, &a->games);
        library_sort(&a->games, settings_get("ui.sort", NULL));
    }
    a->game_sel = 0;
    a->game_sel_y = a->game_scroll = 0;
}

void games_body_update(App *a) {
    Nav *n = &a->nav;
    int count = a->games.count;
    if (!count) {
        if (nav_hit(n, n->ok) && a->screen == SCR_HOME) { a->tab = TAB_SYSTEMS; home_enter(a); }
        return;
    }
    int visible = 7;
    if (nav_hit(n, BTN_UP)) a->game_sel = (a->game_sel - 1 + count) % count;
    if (nav_hit(n, BTN_DOWN)) a->game_sel = (a->game_sel + 1) % count;
    if (nav_hit(n, BTN_LEFT)) a->game_sel = MAX(0, a->game_sel - visible);
    if (nav_hit(n, BTN_RIGHT)) a->game_sel = MIN(count - 1, a->game_sel + visible);
    if (a->screen == SCR_GAMES) {           /* on the tabbed home L/R switch tabs instead */
        if (nav_hit(n, BTN_L)) jump_letter(a, -1);
        if (nav_hit(n, BTN_R)) jump_letter(a, 1);
    }
    Game *g = &a->games.items[a->game_sel];
    if (nav_hit(n, n->ok)) app_launch(a, g, true);
    if (nav_hit(n, BTN_SQUARE)) {
        set_favorite(a, g, !g->favorite);
        if (a->cur_sys == SYS_FAVORITES && !g->favorite) { /* drop it from the Favorites list */
            int keep = a->game_sel;
            games_enter(a, SYS_FAVORITES);
            a->game_sel = MIN(keep, MAX(0, a->games.count - 1));
        }
    }
    if (nav_hit(n, BTN_TRIANGLE)) sheet_open_game(a, g);
}

static void draw_empty(App *a, float top) {
    const DsColors *c = ds();
    float cx = SCREEN_W / 2.0f, w = 520;
    if (a->cur_sys == SYS_FAVORITES) {
        ds_empty(cx, top + 40, w, icon_star_o, "No favorites yet", "Press Square on any game to keep it here.",
                 "Browse systems", a->nav.ok);
        return;
    }
    const SystemInfo *s = system_get(a->cur_sys);
    char line[200], dirs[1024];
    snprintf(line, sizeof(line), "Copy your %s files to the folder below.", s->extensions);
    for (char *p = line; *p; p++) if (*p == ';') *p = ' ';
    ds_empty(cx, top + 30, w, icon_folder, "No games yet", line, NULL, BTN_COUNT);
    library_rom_dirs(a->cur_sys, dirs, sizeof(dirs));
    char *semi = strchr(dirs, ';');
    if (semi) *semi = 0;
    float pw = MIN(SCREEN_W - 120, ds_text_w(TS_SUBHEAD, dirs) + 40);
    gfx_rrect(cx - pw / 2, top + 196, pw, 40, 20, c->surface2);
    ds_text_fit(TS_SUBHEAD, dirs, cx, top + 206, pw - 32, c->text, AL_CENTER);
    ds_text(TS_FOOTNOTE, "Box art: media/<system>/<rom name>.png", cx, top + 252, c->text3, AL_CENTER);
}

static void draw_detail(App *a, Game *g, float top, float h) {
    const DsColors *c = ds();
    const SystemInfo *s = system_get(g->system);
    float x = PANEL_X + a->slide, w = PANEL_W;
    ds_card(x, top, w, h, R_LG);
    float ga = ds_mode() == DS_LIGHT ? 0.18f : 0.38f;
    gfx_rrect_grad(x, top, w, 200, R_LG, col_alpha(rgb(s->color), ga), col_alpha(rgb(s->color2), ga * 0.8f),
                   col_alpha(rgb(s->color), 0), col_alpha(rgb(s->color), 0));
    float cs = 150;
    app_cover(g, x + (w - cs) / 2, top + 22, cs, cs, R_MD, false); /* title is right below */
    if (g->favorite) { gfx_circle(x + (w + cs) / 2 - 4, top + 26, 15, c->surface); icon_heart(x + (w + cs) / 2 - 4, top + 27, 15, c->danger); }
    float ty = top + 188;
    ds_text_fit(TS_TITLE, g->title, x + w / 2, ty, w - 40, c->text, AL_CENTER);
    char sub[120];
    if (*g->tags) snprintf(sub, sizeof(sub), "%s · %s", s->name, g->tags);
    else str_copy(sub, sizeof(sub), s->name);
    ds_text_fit(TS_CALLOUT, sub, x + w / 2, ty + 34, w - 40, c->text2, AL_CENTER);
    char pt[40], last[40];
    format_playtime(g->playtime, pt, sizeof(pt));
    if (!g->playtime) str_copy(pt, sizeof(pt), "Not yet");
    format_ago_short(g->last_played, last, sizeof(last));
    ds_fact(x + 24, ty + 66, (w - 48) / 2, "Played", pt, icon_clock, AL_LEFT);
    ds_fact(x + 24 + (w - 48) / 2, ty + 66, (w - 48) / 2, "Last played", last, NULL, AL_RIGHT);
    bool res = resumes(g);
    if (res) {
        char ago[40], strip[80];
        format_ago(app_auto_state_time(g), ago, sizeof(ago));
        ago[0] = (char)tolower((unsigned char)ago[0]);
        snprintf(strip, sizeof(strip), "Resume point · %s", ago);
        ds_info_strip(x + 24, ty + 124, w - 48, 34, icon_bookmark, strip, c->accent);
    }
    ds_button(x + 24, top + h - 22 - DS_BTN_L, w - 48, DS_BTN_L, DSB_PRIMARY, DS_DEFAULT, res ? "Resume" : "Play", NULL, a->nav.ok);
}

void games_body_draw(App *a, float top, bool show_back) {
    const DsColors *c = ds();
    float h = SCREEN_H - top - 56;
    if (!a->games.count) {
        draw_empty(a, top);
        Hint hs[] = { { BTN_L, BTN_R, "Switch tab" }, { a->nav.ok, BTN_COUNT, "Browse systems" }, { a->nav.back, BTN_COUNT, "Back" } };
        if (show_back) ui_hints(&hs[2], 1);
        else ui_hints(hs, a->cur_sys == SYS_FAVORITES ? 2 : 1);
        return;
    }
    int count = a->games.count, visible = (int)(h / ROW_H);
    float target = (float)CLAMP(a->game_sel - visible / 2, 0, MAX(0, count - visible));
    a->game_scroll = ui_motion() ? anim_smooth(a->game_scroll, target, 16, a->dt) : target;
    a->game_sel_y = ui_motion() ? anim_smooth(a->game_sel_y, (float)a->game_sel, 24, a->dt) : a->game_sel;

    float lx = LIST_X + a->slide;
    gfx_clip(0, top - 4, PANEL_X - 8, h + 8);
    float hy = top + (a->game_sel_y - a->game_scroll) * ROW_H;
    gfx_rrect(lx - 8, hy, LIST_W + 8, ROW_H - 4, R_SM, c->surface3);
    int first = MAX(0, (int)a->game_scroll - 1), last = MIN(count, (int)a->game_scroll + visible + 2);
    for (int i = first; i < last; i++) {
        Game *g = &a->games.items[i];
        const SystemInfo *s = system_get(g->system);
        float y = top + (i - a->game_scroll) * ROW_H;
        bool sel = i == a->game_sel;
        app_cover(g, lx + 2, y + 6, 44, 44, 9, false);
        float tx = lx + 60, tw = LIST_W - 72;
        float w = ds_text_fit(TS_HEADLINE, g->title, tx, y + 9, tw - (g->favorite ? 22 : 0), sel ? c->text : col_mix(c->text, c->text2, 0.35f), AL_LEFT);
        if (g->favorite) icon_heart(tx + w + 12, y + 19, 12, c->danger);
        char sub[120], ago[40];
        if (a->cur_sys == SYS_FAVORITES) snprintf(sub, sizeof(sub), "%s%s%s", s->name, *g->tags ? " · " : "", g->tags);
        else if (g->last_played) { format_ago(g->last_played, ago, sizeof(ago)); ago[0] = (char)tolower((unsigned char)ago[0]);
                                   snprintf(sub, sizeof(sub), "%s%sPlayed %s", g->tags, *g->tags ? " · " : "", ago); }
        else str_copy(sub, sizeof(sub), *g->tags ? g->tags : "Not played yet");
        ds_text_fit(TS_FOOTNOTE, sub, tx, y + 33, tw, c->text3, AL_LEFT);
    }
    gfx_unclip();
    if (count > visible) {
        float track = visible * ROW_H - 8, th = MAX(28, track * visible / count);
        float ty = top + (track - th) * (a->game_scroll / (count - visible));
        gfx_rrect(lx + LIST_W + 6, ty, 3, th, 1.5f, c->text3);
    }
    draw_detail(a, &a->games.items[a->game_sel], top, h);

    if (a->jump_t > 0) {
        a->jump_t -= a->dt;
        float al = CLAMP(a->jump_t * 3, 0, 1);
        gfx_rrect(lx + LIST_W / 2 - 44, 220, 88, 88, 22, col_alpha(c->surface3, al));
        ds_text(TS_LARGE_TITLE, a->jump_letter, lx + LIST_W / 2, 242, col_alpha(c->text, al), AL_CENTER);
    }
    Game *g = &a->games.items[a->game_sel];
    if (show_back) {
        Hint hs[] = { { BTN_L, BTN_R, "Jump" }, { a->nav.ok, BTN_COUNT, resumes(g) ? "Resume" : "Play" },
                      { BTN_SQUARE, BTN_COUNT, g->favorite ? "Unfavorite" : "Favorite" }, { BTN_TRIANGLE, BTN_COUNT, "Options" },
                      { a->nav.back, BTN_COUNT, "Back" } };
        ui_hints(hs, 5);
    } else {
        Hint hs[] = { { BTN_L, BTN_R, "Switch tab" }, { a->nav.ok, BTN_COUNT, resumes(g) ? "Resume" : "Play" },
                      { BTN_SQUARE, BTN_COUNT, "Unfavorite" }, { BTN_TRIANGLE, BTN_COUNT, "Options" } };
        ui_hints(hs, 4);
    }
}

/* ---------------------------------------------------------------- games screen */
void games_update(App *a) {
    if (nav_hit(&a->nav, a->nav.back)) { home_enter(a); app_goto(a, SCR_HOME, -1); return; }
    if (nav_hit(&a->nav, BTN_SELECT) && a->cur_sys >= 0) { sheet_open_system(a, a->cur_sys); return; }
    games_body_update(a);
}

void games_draw(App *a) {
    const DsColors *c = ds();
    gfx_rect(0, 0, SCREEN_W, SCREEN_H, c->bg);
    const SystemInfo *s = system_get(a->cur_sys);
    float x = DS_MARGIN + a->slide;
    Color dbg = ds_mode() == DS_LIGHT ? c->text : c->surface2, dfg = ds_mode() == DS_LIGHT ? c->surface : c->text;
    gfx_circle(x + 15, 42, 15, dbg);
    icon_chevron(x + 14, 42, 16, dfg, 1);
    if (!ds_logo(s->id, x + 44, 26, 260, 32, c->text, AL_LEFT))
        ds_text(TS_LARGE_TITLE, s->name, x + 44, 22, c->text, AL_LEFT);
    char cnt[32];
    snprintf(cnt, sizeof(cnt), "%d game%s", a->games.count, a->games.count == 1 ? "" : "s");
    ds_text(TS_SUBHEAD, cnt, SCREEN_W - DS_MARGIN - 110, 30, c->text3, AL_RIGHT);
    ds_status(SCREEN_W - DS_MARGIN, 30);
    games_body_draw(a, 82, true);
}

/* ---------------------------------------------------------------- game sheet */
static void build_game_sheet(App *a, int keep) {
    Game *g = &a->sheet_game;
    const SystemInfo *s = system_get(g->system);
    Menu *m = &a->sheet;
    menu_reset(m, g->title, s->name);
    menu_add(m, G_RESUME, resumes(g) ? "Resume" : "Play", NULL);
    MenuItem *it = menu_add(m, G_FAV, g->favorite ? "Remove from favorites" : "Add to favorites", NULL);
    it->icon = g->favorite ? icon_heart : icon_heart_o;
    it = menu_add(m, G_CORE, "Emulator", system_core(s, settings_core_for(s->id))->name);
    it->icon = icon_gamepad;
    it->cycler = installed_cores(s) > 1;
    menu_add(m, G_SYS, "System settings", NULL)->icon = icon_gear, m->items[m->count - 1].chevron = true;
    if (app_has_auto_state(g)) { it = menu_add(m, G_RESTART, "Start over", NULL); it->icon = icon_restart; it->danger = true; }
    m->sel = CLAMP(keep, 0, m->count - 1);
    m->active = true;
}

void sheet_open_game(App *a, const Game *g) {
    a->sheet_game = *g;
    a->sheet_kind = SHEET_GAME;
    a->sheet.open = 0;
    build_game_sheet(a, 0);
}

static void draw_game_sheet(App *a) {
    const DsColors *c = ds();
    Menu *m = &a->sheet;
    m->open = ui_motion() ? anim_smooth(m->open, 1, 16, a->dt) : 1;
    float o = ease_out_cubic(m->open);
    ds_scrim(o);
    Game *g = &a->sheet_game;
    const SystemInfo *s = system_get(g->system);
    int nrows = m->count - 1;
    bool res = resumes(g);
    float w = 460, h = 28 + 84 + 20 + (res ? 50 : 0) + DS_BTN_L + 18 + nrows * DS_ROW_H + 28;
    float x = (SCREEN_W - w) / 2, y = (SCREEN_H - h) / 2 + (1 - o) * 24;
    ds_sheet(x, y, w, h);
    app_cover(g, x + 28, y + 28, 84, 84, R_MD, false);
    ds_text_fit(TS_TITLE, g->title, x + 130, y + 36, w - 158, c->text, AL_LEFT);
    char meta[120], pt[40];
    format_playtime(g->playtime, pt, sizeof(pt));
    snprintf(meta, sizeof(meta), "%s · %s", s->name, g->playtime ? pt : "Not played yet");
    ds_text_fit(TS_CALLOUT, meta, x + 130, y + 70, w - 158, c->text2, AL_LEFT);
    float yy = y + 28 + 84 + 20;
    if (res) {
        char ago[40], strip[80];
        format_ago(app_auto_state_time(g), ago, sizeof(ago));
        ago[0] = (char)tolower((unsigned char)ago[0]);
        snprintf(strip, sizeof(strip), "Resume point · %s", ago);
        ds_info_strip(x + 28, yy, w - 56, 36, icon_bookmark, strip, c->accent);
        yy += 50;
    }
    ds_button(x + 28, yy, w - 56, DS_BTN_L, DSB_PRIMARY, m->sel == 0 ? DS_FOCUSED : DS_DEFAULT, m->items[0].label, NULL, a->nav.ok);
    yy += DS_BTN_L + 18;
    DsRow rows[8];
    for (int i = 0; i < nrows && i < 8; i++) {
        MenuItem *it = &m->items[i + 1];
        rows[i] = (DsRow){ it->icon, it->label, *it->value ? it->value : NULL,
                           (it->chevron || it->cycler) ? ROW_CHEVRON : *it->value ? ROW_VALUE : ROW_NONE, false, it->danger, false };
    }
    ds_group(x + 28, yy, w - 56, rows, nrows, m->sel - 1);
    Hint hs[] = { { a->nav.ok, BTN_COUNT, "Select" }, { a->nav.back, BTN_COUNT, "Close" } };
    ui_hints(hs, 2);
}

/* ---------------------------------------------------------------- system sheet */
static void build_system_sheet(App *a, int keep) {
    const SystemInfo *s = system_get(a->sheet_system);
    Menu *m = &a->sheet;
    menu_reset(m, s->name, "Changes apply to this system only");
    MenuItem *it = menu_add(m, S_CORE, "Emulator", system_core(s, settings_core_for(s->id))->name);
    it->icon = icon_gamepad;
    it->cycler = installed_cores(s) > 1;
    it->disabled = !it->cycler;
    const char *cat = "";
    for (int i = 0; i < settings_count(); i++) {
        const OptionDef *d = settings_def(i);
        if (!d->per_system) continue;
        if (strcmp(cat, d->category)) { cat = d->category; menu_add(m, 0, cat, NULL)->header = true; }
        int v = settings_get(d->key, s->id);
        char val[64];
        settings_value_label(d, v, val, sizeof(val));
        it = menu_add(m, S_OPT_BASE + i, d->label, d->type == OPT_BOOL ? NULL : val);
        if (d->type == OPT_BOOL) { it->toggle = true; it->on = v != 0; }
        else it->cycler = true;
    }
    m->sel = CLAMP(keep, 0, m->count - 1);
    m->active = true;
}

void sheet_open_system(App *a, int sys) {
    a->sheet_system = sys;
    a->sheet_kind = SHEET_SYSTEM;
    a->sheet.open = 0;
    build_system_sheet(a, 0);
}

/* ---------------------------------------------------------------- confirm */
static void copy_file(const char *from, const char *to) {
    size_t n = 0;
    void *data = file_read_all(from, &n);
    if (data) { file_write_all(to, data, n); free(data); }
}

static void start_over(App *a) {
    Game *g = &a->sheet_game;
    const SystemInfo *s = system_get(g->system);
    char from[PATH_MAX_LEN], to[PATH_MAX_LEN];
    /* keep the old resume point in slot 0 so starting over can be undone from the quick menu */
    paths_for_game(from, sizeof(from), "states", s->id, g->path, ".auto");
    paths_for_game(to, sizeof(to), "states", s->id, g->path, ".st0");
    copy_file(from, to);
    str_append(from, sizeof(from), ".png");
    paths_for_game(to, sizeof(to), "states", s->id, g->path, ".st0.png");
    copy_file(from, to);
    app_launch(a, g, false);
}

static void draw_confirm(App *a) {
    const DsColors *c = ds();
    ds_scrim(1);
    float w = 420, h = 300, x = (SCREEN_W - w) / 2, y = (SCREEN_H - h) / 2;
    ds_sheet(x, y, w, h);
    icon_warning(x + w / 2, y + 46, 40, c->danger);
    ds_text(TS_TITLE, "Start over?", x + w / 2, y + 80, c->text, AL_CENTER);
    ds_wrap(TS_CALLOUT, "Your current resume point is kept as a backup in slot 0. Your next exit saves a new one.",
            x + 32, y + 120, w - 64, c->text2, AL_CENTER);
    float bw = (w - 64 - 12) / 2, by = y + h - 28 - DS_BTN_L;
    ds_button(x + 32, by, bw, DS_BTN_L, DSB_SECONDARY, a->confirm_sel == 0 ? DS_FOCUSED : DS_DEFAULT, "Cancel", NULL, BTN_COUNT);
    ds_button(x + 32 + bw + 12, by, bw, DS_BTN_L, DSB_DESTRUCTIVE, a->confirm_sel == 1 ? DS_FOCUSED : DS_DEFAULT, "Start over", NULL, BTN_COUNT);
    Hint hs[] = { { a->nav.ok, BTN_COUNT, "Select" }, { a->nav.back, BTN_COUNT, "Cancel" } };
    ui_hints(hs, 2);
}

/* ---------------------------------------------------------------- dispatch */
bool sheets_update(App *a) {
    Nav *n = &a->nav;
    if (a->sheet_kind == SHEET_NONE) return false;
    if (a->sheet_kind == SHEET_CONFIRM) {
        if (nav_hit(n, BTN_LEFT)) a->confirm_sel = 0;
        if (nav_hit(n, BTN_RIGHT)) a->confirm_sel = 1;
        if (nav_hit(n, n->back) || (nav_hit(n, n->ok) && a->confirm_sel == 0)) { a->sheet_kind = SHEET_GAME; build_game_sheet(a, a->sheet.sel); }
        else if (nav_hit(n, n->ok)) start_over(a);
        return true;
    }
    int id = 0;
    MenuAction act = menu_update(&a->sheet, n, &id);
    if (act == MENU_NONE) return true;
    if (act == MENU_CLOSE) { a->sheet_kind = SHEET_NONE; a->sheet.active = false; return true; }
    int dir = act == MENU_LEFT ? -1 : 1, keep = a->sheet.sel;
    if (a->sheet_kind == SHEET_GAME) {
        Game *g = &a->sheet_game;
        const SystemInfo *s = system_get(g->system);
        switch (id) {
        case G_RESUME: if (act == MENU_ACTIVATE) app_launch(a, g, true); break;
        case G_FAV: if (act == MENU_ACTIVATE) { set_favorite(a, g, !g->favorite); g->favorite = !g->favorite; } break;
        case G_CORE: if (act != MENU_ACTIVATE) cycle_core(s, dir); break;
        case G_SYS: if (act == MENU_ACTIVATE) { sheet_open_system(a, g->system); return true; } break;
        case G_RESTART: if (act == MENU_ACTIVATE) { a->sheet_kind = SHEET_CONFIRM; a->confirm_sel = 0; return true; } break;
        }
        build_game_sheet(a, keep);
    } else {
        const SystemInfo *s = system_get(a->sheet_system);
        if (id == S_CORE && act != MENU_ACTIVATE) cycle_core(s, dir);
        else if (id >= S_OPT_BASE) {
            const OptionDef *d = settings_def(id - S_OPT_BASE);
            int v = settings_get(d->key, s->id);
            if (d->type == OPT_ENUM) v = (v + dir + d->count) % d->count;
            else if (d->type == OPT_BOOL) v = !v;
            else v = CLAMP(v + dir * d->step, d->min, d->max);
            settings_set(d->key, s->id, v);
            settings_save();
        }
        build_system_sheet(a, keep);
    }
    return true;
}

void sheets_draw(App *a) {
    switch (a->sheet_kind) {
    case SHEET_GAME: draw_game_sheet(a); break;
    case SHEET_SYSTEM: menu_draw_sheet(&a->sheet, a->dt);
        { Hint hs[] = { { BTN_LEFT, BTN_RIGHT, "Change" }, { a->nav.back, BTN_COUNT, "Close" } }; ui_hints(hs, 2); }
        break;
    case SHEET_CONFIRM: draw_confirm(a); break;
    default: break;
    }
}
