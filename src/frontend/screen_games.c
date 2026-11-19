/* Game lists and the sheets that act on games.
 *
 *   List (Favorites tab, or one system opened from Systems):
 *     ✕ play / resume   □ favourite   △ game sheet   L/R jump by letter   ○ back (system list)
 *     touch: tap a game to focus it, tap again to play; long press = game sheet
 *   Game sheet:   Resume / Play is the button; rows for favourite, emulator, system settings and
 *                 Start over (which asks first and keeps the old resume point in slot 0).
 *   System sheet: per-system overrides (emulator, display, controls, emulation).
 *
 * Layout: list x 32..488 (rows 72), detail card x 520..928, both y 88..488. */
#include "app.h"
#include "../common/launch.h"
#include "../common/paths.h"
#include "../common/settings.h"
#include "../common/util.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LIST_W FE_U(57)
#define ROW_H FE_H_ROW_DETAIL

enum { G_FAV = 1, G_CORE, G_SYS, G_RESTART };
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

static float visible_rows(FeRect body) { return body.h / ROW_H; }

static void jump_letter(App *a, int dir, float visible) {
    if (!a->games.count) return;
    char cur = first_letter(&a->games.items[a->list.index]);
    int i = a->list.index;
    if (dir > 0) {
        while (i < a->games.count - 1 && first_letter(&a->games.items[i]) == cur) i++;
    } else {
        if (i > 0 && first_letter(&a->games.items[i - 1]) != cur) i--;
        char target = first_letter(&a->games.items[i]);
        while (i > 0 && first_letter(&a->games.items[i - 1]) == target) i--;
    }
    fe_list_focus(&a->list, i, visible);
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
    fe_toast_show(FE_TOAST_SUCCESS, fav ? "Added to favorites" : "Removed from favorites");
}

static void toggle_favorite(App *a, Game *g) {
    set_favorite(a, g, !g->favorite);
    if (a->cur_sys == SYS_FAVORITES && !g->favorite) {   /* drop it from the Favorites list */
        int keep = a->list.index;
        games_enter(a, SYS_FAVORITES);
        fe_list_set(&a->list, a->games.count, MIN(keep, MAX(0, a->games.count - 1)));
    }
}

static void ago_lower(int64_t t, char *out, int cap) {
    format_ago(t, out, cap);
    out[0] = (char)tolower((unsigned char)out[0]);
}

/* ---------------------------------------------------------------- list */
void games_enter(App *a, int sys) {
    a->cur_sys = sys;
    if (sys == SYS_FAVORITES) library_favorites(&a->games);
    else {
        library_scan_system(sys, &a->games);
        library_sort(&a->games, settings_get("ui.sort", NULL));
    }
    a->list = (FeList){ 0 };
    fe_list_set(&a->list, a->games.count, 0);
    a->list.wrap = true;
}

static void draw_empty(App *a, FeRect body, bool in_tabs) {
    fe_ambient(fe_hexa(0, 0));
    if (a->cur_sys == SYS_FAVORITES) {
        fe_empty(body, fe_icon_star, "No favorites yet", "Press Square on any game to keep it here.", FE_CONFIRM, "Browse systems");
        if (a->live && fe_pressed(FE_CONFIRM)) home_switch_tab(a, TAB_SYSTEMS);
        FeHint h[] = { { FE_L, FE_R, "Switch tab" }, { FE_CONFIRM, 0, "Browse systems" } };
        app_hints(a, h, 2);
        return;
    }
    const SystemInfo *s = system_get(a->cur_sys);
    char line[200], dirs[1024];
    snprintf(line, sizeof(line), "Copy your %s files to the folder below.", s->extensions);
    for (char *p = line; *p; p++) if (*p == ';') *p = ' ';
    FeRect top = fe_cut_top(&body, FE_U(36));
    fe_empty(top, fe_icon_folder, "No games yet", line, FE_NO_BTN, NULL);
    library_rom_dirs(a->cur_sys, dirs, sizeof(dirs));
    char *semi = strchr(dirs, ';');
    if (semi) *semi = 0;
    /* the folder, in a sunken well like a path field */
    float pw = FE_MIN(body.w, fe_ceil8(fe_txt_w(FE_T_LABEL, dirs) + FE_U(6)));
    FeRect well = fe_rect(roundf(FE_SCREEN_W * 0.5f - pw * 0.5f), body.y, pw, FE_U(5));
    fe_surface(well, well.h * 0.5f, FE_SUNKEN, 0);
    fe_txt_mid(FE_T_LABEL, dirs, fe_inset_xy(well, FE_U(3), 0), TH->text, FE_AL_CENTER);
    fe_txt(FE_T_META, "Box art: media/<system>/<rom name>.png", FE_SCREEN_W * 0.5f, fe_bottom(well) + FE_U(2), TH->text3, FE_AL_CENTER);
    FeHint h[] = { { FE_BACK, 0, "Back" } };
    if (!in_tabs) app_hints(a, h, 1);
}

static void draw_detail(App *a, const Game *g, FeRect r) {
    const SystemInfo *s = system_get(g->system);
    fe_card(r);
    FeRect c = fe_inset(r, FE_U(3));
    FeArt art = cover_art(g);
    FeRect ar = fe_rect(roundf(fe_cx(c) - FE_U(9)), c.y, FE_U(18), FE_U(18));
    fe_elevation(fe_art_rect(ar, &art), FE_R_MD, FE_ELEV_2);
    fe_art(ar, FE_R_MD, &art);
    if (g->favorite) {   /* favourite: a heart badge on the art's corner */
        FeRect drawn = fe_art_rect(ar, &art);
        float bx = fe_right(drawn) - FE_U(1), by = drawn.y + FE_U(1);
        fe_circle(bx, by, FE_U(2), TH->surface2);
        fe_icon_heart_fill(bx, by, 20, TH->accent_text);
    }
    float y = fe_bottom(ar) + FE_U(2);
    fe_txt_fit(FE_T_TITLE, g->title, fe_cx(c), y, c.w, TH->text, FE_AL_CENTER);
    y += fe_txt_h(FE_T_TITLE);
    char sub[160];
    if (*g->tags) snprintf(sub, sizeof(sub), "%s  \xC2\xB7  %s", s->name, g->tags);
    else str_copy(sub, sizeof(sub), s->name);
    fe_txt_fit(FE_T_CALLOUT, sub, fe_cx(c), y, c.w, TH->text2, FE_AL_CENTER);
    y += fe_txt_h(FE_T_CALLOUT) + FE_U(2);

    /* two facts: play time, and the resume point (or when it was last played) */
    char pt[40], when[48];
    format_playtime(g->playtime, pt, sizeof(pt));
    if (!g->playtime) str_copy(pt, sizeof(pt), "Not yet");
    bool res = app_resumes(g);
    format_ago_short(res ? app_auto_state_time(g) : g->last_played, when, sizeof(when));
    float half = c.w * 0.5f;
    fe_txt(FE_T_META, "Played", c.x, y, TH->text3, FE_AL_LEFT);
    fe_txt_fit(FE_T_LABEL, pt, c.x, y + fe_txt_h(FE_T_META), half - FE_U(1), TH->text, FE_AL_LEFT);
    fe_txt(FE_T_META, res ? "Resume point" : "Last played", fe_right(c), y, TH->text3, FE_AL_RIGHT);
    fe_txt_fit(FE_T_LABEL, g->last_played || res ? when : "Never", fe_right(c), y + fe_txt_h(FE_T_META), half - FE_U(1), TH->text, FE_AL_RIGHT);

    /* the primary action, mirroring ✕ (and tappable) */
    FeButtonSpec play = { res ? "Resume" : "Play", NULL, FE_CONFIRM, FE_BTN_PRIMARY };
    FeRect br = fe_rect(c.x, fe_bottom(c) - FE_H_BUTTON, c.w, FE_H_BUTTON);
    if (fe_button(fe_id("games.play"), br, &play, false) == FE_G_TAP && a->live) app_launch(a, g, true);
}

void games_body(App *a, FeRect body, bool in_tabs) {
    if (!a->games.count) { draw_empty(a, body, in_tabs); return; }
    float visible = visible_rows(body);
    int count = a->games.count;
    if (a->live) {
        fe_list_nav(&a->list, false, visible);
        if (fe_nav(FE_LEFT)) fe_list_focus(&a->list, MAX(0, a->list.index - (int)visible), visible);
        if (fe_nav(FE_RIGHT)) fe_list_focus(&a->list, MIN(count - 1, a->list.index + (int)visible), visible);
        if (!in_tabs) {   /* on the tabbed home L / R switch tabs instead */
            if (fe_nav(FE_L)) jump_letter(a, -1, visible);
            if (fe_nav(FE_R)) jump_letter(a, 1, visible);
        }
        Game *g = &a->games.items[a->list.index];
        if (fe_pressed(FE_CONFIRM)) { app_launch(a, g, true); return; }
        if (fe_pressed(FE_SQUARE)) toggle_favorite(a, g);
        if (fe_pressed(FE_TRIANGLE)) sheet_open_game(a, g);
        count = a->games.count;
        if (!count) { draw_empty(a, body, in_tabs); return; }
    }
    FeRect list = fe_cut_left(&body, LIST_W);
    fe_cut_left(&body, FE_U(4));
    Game *cur = &a->games.items[a->list.index];
    FeArt cur_art = cover_art(cur);
    fe_ambient(fe_art_color(&cur_art));

    FeId lid = fe_id("games.list");
    float max = FE_MAX(0.f, count - visible);
    a->list.scroll = fe_touch_scroll(fe_idx(lid, 1), list, false, &a->list.scroll_target, ROW_H, max);
    /* rows hang their 16 px padding outside the margin, so titles sit on the margin line */
    fe_clip_push(fe_rect(0, list.y - FE_U(1), fe_right(list) + FE_U(2), list.h + FE_U(2)));
    int first = MAX(0, (int)floorf(a->list.scroll) - 1);
    int last = MIN(count - 1, (int)ceilf(a->list.scroll + visible));
    FeHit hit = { -1, FE_G_NONE };
    for (int pass = 0; pass < 2; pass++)   /* the focused row last, so its lift sits on top */
        for (int i = first; i <= last; i++) {
            bool f = i == a->list.index;
            if ((pass == 1) != f) continue;
            const Game *g = &a->games.items[i];
            const SystemInfo *s = system_get(g->system);
            char sub[160], ago[48];
            if (a->cur_sys == SYS_FAVORITES) snprintf(sub, sizeof(sub), "%s%s%s", s->name, *g->tags ? "  \xC2\xB7  " : "", g->tags);
            else if (g->last_played) { ago_lower(g->last_played, ago, sizeof(ago));
                                       snprintf(sub, sizeof(sub), "%s%sPlayed %s", g->tags, *g->tags ? "  \xC2\xB7  " : "", ago); }
            else str_copy(sub, sizeof(sub), *g->tags ? g->tags : "Not played yet");
            FeRowSpec row = { NULL, g->title, sub, NULL, g->favorite ? FE_ACC_ICON : FE_ACC_NONE,
                              false, false, false, false, fe_icon_heart_fill };
            FeRect rr = fe_rect(list.x - FE_U(2), roundf(list.y + (i - a->list.scroll) * ROW_H), list.w + FE_U(2), ROW_H);
            FeGesture g2 = fe_row(fe_idx(lid, i), rr, &row, f);
            if (g2) { hit.index = i; hit.gesture = g2; }
        }
    fe_clip_pop();
    if (count > visible) fe_scrollbar(fe_rect(fe_right(list) + FE_U(1), list.y, FE_HALF, list.h), a->list.scroll, visible, count);
    if (a->live && hit.gesture == FE_G_TAP) {
        if (hit.index == a->list.index) { app_launch(a, &a->games.items[hit.index], true); return; }
        fe_list_focus(&a->list, hit.index, visible);
    } else if (a->live && hit.gesture == FE_G_LONG_PRESS) {
        fe_list_focus(&a->list, hit.index, visible);
        sheet_open_game(a, &a->games.items[hit.index]);
    }

    draw_detail(a, &a->games.items[a->list.index], body);

    /* L / R jump: the letter shows over the list for a moment */
    if (a->jump_t > 0) {
        a->jump_t -= fe_dt();
        float al = FE_CLAMP(a->jump_t * 3, 0.f, 1.f);
        FeRect k = fe_center(list, FE_U(12), FE_U(12));
        fe_alpha_push(al);
        fe_elevation(k, FE_R_XL, FE_ELEV_2);
        fe_surface(k, FE_R_XL, FE_RAISED, 1.f);
        fe_txt_mid(FE_T_DISPLAY, a->jump_letter, k, TH->text, FE_AL_CENTER);
        fe_alpha_pop();
    }
    Game *g = &a->games.items[a->list.index];
    if (in_tabs) {
        FeHint h[] = { { FE_L, FE_R, "Switch tab" }, { FE_CONFIRM, 0, app_resumes(g) ? "Resume" : "Play" },
                       { FE_SQUARE, 0, "Unfavorite" }, { FE_TRIANGLE, 0, "Options" } };
        app_hints(a, h, 4);
    } else {
        FeHint h[] = { { FE_L, FE_R, "Jump" }, { FE_CONFIRM, 0, app_resumes(g) ? "Resume" : "Play" },
                       { FE_SQUARE, 0, g->favorite ? "Unfavorite" : "Favorite" }, { FE_TRIANGLE, 0, "Options" },
                       { FE_BACK, 0, "Back" } };
        app_hints(a, h, 5);
    }
}

/* ---------------------------------------------------------------- games screen */
static void go_back(App *a) {
    home_enter(a);
    app_goto(a, SCR_HOME);
}

void games_frame(App *a) {
    if (a->live) {
        if (fe_pressed(FE_BACK)) { go_back(a); return; }
        if (fe_pressed(FE_SELECT) && a->cur_sys >= 0) sheet_open_system(a, a->cur_sys);
    }
    fe_backdrop();
    const SystemInfo *s = system_get(a->cur_sys);
    FeRect bar = fe_frame_top();
    /* back: a toolbar button on the margin, then the system's logo (or its name) */
    if (fe_icon_button(fe_id("games.back"), bar.x + FE_U(5) * 0.5f, fe_cy(bar), FE_U(5), fe_icon_chevron_left, false, false) == FE_G_TAP
        && a->live) { go_back(a); return; }
    FeRect title = fe_rect(bar.x + FE_U(7), bar.y, FE_U(40), bar.h);
    const FeImage *logo = system_logo(a->cur_sys);
    if (logo) {
        int iw, ih;
        fe_image_size(logo, &iw, &ih);
        float h = FE_U(4), w = roundf(iw * h / FE_MAX(ih, 1));
        if (w > title.w) { w = title.w; h = roundf(ih * w / FE_MAX(iw, 1)); }
        fe_image_tint(logo, fe_rect(title.x, roundf(fe_cy(bar) - h * 0.5f), w, h), TH->text);
    } else {
        fe_txt_mid(FE_T_TITLE, s->name, title, TH->text, FE_AL_LEFT);
    }
    char cnt[32];
    snprintf(cnt, sizeof(cnt), "%d game%s", a->games.count, a->games.count == 1 ? "" : "s");
    fe_txt_mid(FE_T_META, cnt, fe_rect(bar.x, bar.y, bar.w - FE_U(15), bar.h), TH->text3, FE_AL_RIGHT);
    fe_status(fe_right(bar), fe_cy(bar));
    games_body(a, fe_frame_body(), false);
}

/* ---------------------------------------------------------------- game sheet */
static void build_game_sheet(App *a) {
    Game *g = &a->sheet_game;
    const SystemInfo *s = system_get(g->system);
    Menu *m = &a->sheet;
    menu_reset(m, g->title, s->name);
    MenuItem *it = menu_add(m, G_FAV, g->favorite ? "Remove from favorites" : "Add to favorites", NULL);
    it->icon = g->favorite ? fe_icon_heart_fill : fe_icon_heart;
    it = menu_add(m, G_CORE, "Emulator", system_core(s, settings_core_for(s->id))->name);
    it->icon = fe_icon_gamepad;
    it->cycler = installed_cores(s) > 1;
    it = menu_add(m, G_SYS, "System settings", NULL);
    it->icon = fe_icon_gear; it->chevron = true;
    if (app_has_auto_state(g)) { it = menu_add(m, G_RESTART, "Start over", NULL); it->icon = fe_icon_refresh; it->danger = true; }
    a->sheet_focus = CLAMP(a->sheet_focus, 0, m->count);
}

void sheet_open_game(App *a, const Game *g) {
    a->sheet_game = *g;
    a->sheet_kind = SHEET_GAME;
    a->sheet_focus = 0;
    build_game_sheet(a);
    fe_input_consume();   /* the press that opened it must not act inside it */
}

static void close_sheet(App *a) { a->sheet_kind = SHEET_NONE; a->sheet.active = false; }

static void game_sheet_act(App *a, int item, int dir) {
    Game *g = &a->sheet_game;
    const SystemInfo *s = system_get(g->system);
    switch (item) {
    case G_FAV: if (!dir) { toggle_favorite(a, g); g->favorite = !g->favorite; } break;
    case G_CORE: if (dir) cycle_core(s, dir); break;
    case G_SYS: if (!dir) { sheet_open_system(a, g->system); return; } break;
    case G_RESTART:
        if (!dir) {
            a->sheet_kind = SHEET_CONFIRM;
            a->confirm = (FeDialog){ "Start over?",
                "Your current resume point is kept as a backup in slot 0. Your next exit saves a new one.",
                "Cancel", "Start over", true, 0 };
            return;
        }
        break;
    }
    build_game_sheet(a);
}

static void game_sheet_input(App *a) {
    Menu *m = &a->sheet;
    if (fe_pressed(FE_BACK)) { close_sheet(a); return; }
    if (fe_nav(FE_UP) && a->sheet_focus > 0) a->sheet_focus--;
    if (fe_nav(FE_DOWN) && a->sheet_focus < m->count) a->sheet_focus++;
    if (a->sheet_focus == 0) {
        if (fe_pressed(FE_CONFIRM)) app_launch(a, &a->sheet_game, true);
        return;
    }
    const MenuItem *it = &m->items[a->sheet_focus - 1];
    if (it->cycler && fe_nav(FE_LEFT)) game_sheet_act(a, it->id, -1);
    else if (it->cycler && (fe_nav(FE_RIGHT) || fe_pressed(FE_CONFIRM))) game_sheet_act(a, it->id, 1);
    else if (fe_pressed(FE_CONFIRM)) game_sheet_act(a, it->id, 0);
}

/* Sheet 480 wide: art 88 + title / meta / resume · 24 · button 48 · 16 · rows. */
static void draw_game_sheet(App *a, float open) {
    Game *g = &a->sheet_game;
    const SystemInfo *s = system_get(g->system);
    Menu *m = &a->sheet;
    FeRowSpec rows[8];
    for (int i = 0; i < m->count && i < 8; i++) rows[i] = menu_spec(&m->items[i]);
    float h = 2 * FE_U(4) + FE_U(11) + FE_U(3) + FE_H_BUTTON + FE_U(2) + fe_group_h(rows, m->count);
    FeRect box = fe_center(fe_screen(), FE_U(60), fe_ceil8(h));
    box.x = roundf(box.x); box.y = roundf(box.y);
    FeRect c = fe_sheet(box, open, true);

    FeArt art = cover_art(g);
    FeRect head = fe_cut_top(&c, FE_U(11));
    FeRect ar = fe_cut_left(&head, FE_U(11));
    fe_art(ar, FE_R_MD, &art);
    fe_cut_left(&head, FE_U(2));
    float y = head.y;
    fe_txt_fit(FE_T_TITLE, g->title, head.x, y, head.w, TH->text, FE_AL_LEFT);
    y += fe_txt_h(FE_T_TITLE);
    char meta[160], pt[40];
    format_playtime(g->playtime, pt, sizeof(pt));
    if (g->playtime) snprintf(meta, sizeof(meta), "%s  \xC2\xB7  %s", s->name, pt);
    else str_copy(meta, sizeof(meta), s->name);
    fe_txt_fit(FE_T_CALLOUT, meta, head.x, y, head.w, TH->text2, FE_AL_LEFT);
    y += fe_txt_h(FE_T_CALLOUT);
    bool res = app_resumes(g);
    if (res) {
        char ago[48], line[80];
        ago_lower(app_auto_state_time(g), ago, sizeof(ago));
        snprintf(line, sizeof(line), "Resume point saved %s", ago);
        fe_txt_fit(FE_T_META, line, head.x, y, head.w, TH->accent_text, FE_AL_LEFT);
    }
    fe_cut_top(&c, FE_U(3));
    FeButtonSpec play = { res ? "Resume" : "Play", NULL, FE_CONFIRM, FE_BTN_PRIMARY };
    if (fe_button(fe_id("gs.play"), fe_cut_top(&c, FE_H_BUTTON), &play, a->sheet_focus == 0) == FE_G_TAP) {
        a->sheet_focus = 0; app_launch(a, g, true); return;
    }
    fe_cut_top(&c, FE_U(2));
    FeHit hit;
    fe_group(fe_id("gs.rows"), c.x, c.y, c.w, rows, m->count, a->sheet_focus - 1, &hit);
    if (hit.gesture == FE_G_TAP && hit.index >= 0) {
        a->sheet_focus = hit.index + 1;
        const MenuItem *it = &m->items[hit.index];
        game_sheet_act(a, it->id, it->cycler ? 1 : 0);
    }
    FeHint hints[] = { { FE_CONFIRM, 0, "Select" }, { FE_BACK, 0, "Close" } };
    fe_hints(fe_frame_hints(), hints, 2);
}

/* ---------------------------------------------------------------- system sheet */
static void build_system_sheet(App *a) {
    const SystemInfo *s = system_get(a->sheet_system);
    Menu *m = &a->sheet;
    menu_reset(m, s->name, "Changes apply to this system only");
    MenuItem *it = menu_add(m, S_CORE, "Emulator", system_core(s, settings_core_for(s->id))->name);
    it->icon = fe_icon_gamepad;
    it->cycler = installed_cores(s) > 1;
    it->disabled = !it->cycler;
    const char *cat = "";
    for (int i = 0; i < settings_count(); i++) {
        const OptionDef *d = settings_def(i);
        if (!d->per_system) continue;
        if (strcmp(cat, d->category)) { cat = d->category; menu_add_header(m, cat); }
        int v = settings_get(d->key, s->id);
        char val[64];
        settings_value_label(d, v, val, sizeof(val));
        it = menu_add(m, S_OPT_BASE + i, d->label, d->type == OPT_BOOL ? NULL : val);
        if (d->type == OPT_BOOL) { it->toggle = true; it->on = v != 0; }
        else it->cycler = true;
    }
    m->active = true;
}

void sheet_open_system(App *a, int sys) {
    a->sheet_system = sys;
    a->sheet_kind = SHEET_SYSTEM;
    a->sheet.sel = 0; a->sheet.scroll = 0; a->sheet.shown = 0;
    build_system_sheet(a);
    fe_input_consume();
}

static void system_sheet_act(App *a, MenuAction act, int id) {
    if (act == MENU_NONE) return;
    if (act == MENU_CLOSE) { close_sheet(a); return; }
    const SystemInfo *s = system_get(a->sheet_system);
    int dir = act == MENU_LEFT ? -1 : 1;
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
    build_system_sheet(a);
}

/* Sheet 544 wide (system names are long): title 36 · subtitle 24 · 24 · scrolling rows. */
static void draw_system_sheet(App *a, float open) {
    Menu *m = &a->sheet;
    float head = fe_txt_h(FE_T_TITLE) + fe_txt_h(FE_T_CALLOUT) + FE_U(3);
    float h = FE_MIN(FE_SCREEN_H - FE_U(8), 2 * FE_U(4) + head + menu_rows_h(m));
    FeRect box = fe_center(fe_screen(), FE_U(68), fe_ceil8(h));
    box.x = roundf(box.x); box.y = roundf(box.y);
    FeRect c = fe_sheet(box, open, true);
    fe_txt_fit(FE_T_TITLE, m->title, c.x, c.y, c.w, TH->text, FE_AL_LEFT);
    fe_txt_fit(FE_T_CALLOUT, m->subtitle, c.x, c.y + fe_txt_h(FE_T_TITLE), c.w, TH->text2, FE_AL_LEFT);
    fe_cut_top(&c, head);
    int id = 0;
    MenuAction act = menu_rows(m, fe_id("ss.rows"), c, &id);
    system_sheet_act(a, act, id);
    FeHint h2[] = { { FE_LEFT, FE_RIGHT, "Change" }, { FE_BACK, 0, "Close" } };
    fe_hints(fe_frame_hints(), h2, 2);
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

static void confirm_choose(App *a, int choice) {
    if (choice == 1) { start_over(a); return; }
    a->sheet_kind = SHEET_GAME;   /* back to the game sheet, on Start over */
    build_game_sheet(a);
}

/* ---------------------------------------------------------------- dispatch */
void sheets_input(App *a) {
    switch (a->sheet_kind) {
    case SHEET_GAME: game_sheet_input(a); break;
    case SHEET_SYSTEM: { int id = 0; MenuAction act = menu_input(&a->sheet, &id); system_sheet_act(a, act, id); break; }
    case SHEET_CONFIRM:
        if (fe_nav(FE_LEFT)) a->confirm.focus = 0;
        if (fe_nav(FE_RIGHT)) a->confirm.focus = 1;
        if (fe_pressed(FE_BACK)) confirm_choose(a, 0);
        else if (fe_pressed(FE_CONFIRM)) confirm_choose(a, a->confirm.focus);
        break;
    default: break;
    }
    fe_input_consume();   /* nothing under the sheet reacts to buttons */
}

void sheets_draw(App *a) {
    static SheetKind shown;   /* keeps drawing the last sheet while it closes */
    if (a->sheet_kind != SHEET_NONE) shown = a->sheet_kind;
    float open = fe_spring(fe_id("sheet.open"), a->sheet_kind != SHEET_NONE ? 1.f : 0.f, FE_SPRING_GLIDE);
    if (open < 0.01f || shown == SHEET_NONE) return;
    if (shown == SHEET_CONFIRM) {
        int choice = fe_dialog(fe_id("sheet.confirm"), &a->confirm, open);
        FeHint h[] = { { FE_LEFT, FE_RIGHT, "Choose" }, { FE_CONFIRM, 0, "Select" }, { FE_BACK, 0, "Cancel" } };
        fe_hints(fe_frame_hints(), h, 3);
        if (choice >= 0 && a->sheet_kind == SHEET_CONFIRM) confirm_choose(a, choice);
        return;
    }
    fe_scrim(open);
    /* the scrim swallows touches meant for the screen beneath; tapping it closes the sheet */
    if (fe_touch_block(fe_id("sheet.scrim"), fe_screen()) == FE_G_TAP && open > 0.9f) { close_sheet(a); return; }
    fe_alpha_push(open);
    if (shown == SHEET_GAME) draw_game_sheet(a, open);
    else draw_system_sheet(a, open);
    fe_alpha_pop();
}
