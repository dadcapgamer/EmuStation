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
#include <sys/stat.h>

#define LIST_W AS_U(57)
#define ROW_H AS_H_ROW_DETAIL

enum { G_FAV = 1, G_CORE, G_SYS, G_RESTART, G_STATES };
enum { S_CORE = 100, S_OPT_BASE = 200 };

/* ---------------------------------------------------------------- helpers */
/* The group a game jumps by: its first letter (A-Z), '#' for digits and symbols, or its first
 * character for names in other scripts (汉, あ, 한 ...), so L / R step through those too. */
typedef struct { char s[8]; } Letter;

static Letter first_letter(const Game *g) {
    const char *t = g->title;
    if (!strncmp(t, "The ", 4)) t += 4;
    Letter l = { { '#', 0 } };
    unsigned char c = (unsigned char)*t;
    if (c < 0x80) {
        if (isalpha(c)) l.s[0] = (char)toupper(c);
        return l;
    }
    int n = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 0;
    for (int i = 0; i < n; i++) {
        if (i && ((unsigned char)t[i] & 0xC0) != 0x80) return l;   /* broken UTF-8: '#' */
        l.s[i] = t[i];
    }
    if (n) l.s[n] = 0;
    return l;
}

static bool same_letter(Letter a, Letter b) { return !strcmp(a.s, b.s); }

static float visible_rows(AsRect body) { return body.h / ROW_H; }

static void jump_letter(App *a, int dir, float visible) {
    if (!a->games.count) return;
    Letter cur = first_letter(&a->games.items[a->list.index]);
    int i = a->list.index;
    if (dir > 0) {
        while (i < a->games.count - 1 && same_letter(first_letter(&a->games.items[i]), cur)) i++;
    } else {
        if (i > 0 && !same_letter(first_letter(&a->games.items[i - 1]), cur)) i--;
        Letter target = first_letter(&a->games.items[i]);
        while (i > 0 && same_letter(first_letter(&a->games.items[i - 1]), target)) i--;
    }
    as_list_focus(&a->list, i, visible);
    snprintf(a->jump_letter, sizeof a->jump_letter, "%s", first_letter(&a->games.items[i]).s);
    a->jump_t = 0.8f;
}

static void set_favorite(App *a, Game *g, bool fav) {
    library_set_favorite(g, fav);
    for (int i = 0; i < a->games.count; i++)
        if (!strcmp(a->games.items[i].path, g->path)) a->games.items[i].favorite = fav;
    for (int i = 0; i < a->recent_count; i++)
        if (!strcmp(a->recent[i].path, g->path)) a->recent[i].favorite = fav;
    as_toast_show(AS_TOAST_SUCCESS, fav ? "Added to favorites" : "Removed from favorites");
}

static void toggle_favorite(App *a, Game *g) {
    set_favorite(a, g, !g->favorite);
    if (a->cur_sys == SYS_FAVORITES && !g->favorite) {   /* drop it from the Favorites list */
        int keep = a->list.index;
        games_enter(a, SYS_FAVORITES);
        as_list_set(&a->list, a->games.count, MIN(keep, MAX(0, a->games.count - 1)));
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
    a->list = (AsList){ 0 };
    as_list_set(&a->list, a->games.count, 0);
    a->list.wrap = true;
}

static void draw_empty(App *a, AsRect body, bool in_tabs) {
    as_ambient(as_hexa(0, 0));
    if (a->cur_sys == SYS_FAVORITES) {
        as_empty(body, as_icon_star, "No favorites yet", "Press Square on any game to keep it here.", AS_CONFIRM, "Browse systems");
        if (a->live && as_pressed(AS_CONFIRM)) home_switch_tab(a, TAB_SYSTEMS);
        AsHint h[] = { { AS_L, AS_R, "Switch tab" }, { AS_CONFIRM, 0, "Browse systems" }, { AS_START, 0, "Settings" } };
        app_hints(a, h, 3);
        return;
    }
    const SystemInfo *s = system_get(a->cur_sys);
    char line[200], dirs[1024];
    snprintf(line, sizeof(line), "Copy your %s files to the folder below.", s->extensions);
    for (char *p = line; *p; p++) if (*p == ';') *p = ' ';
    AsRect top = as_cut_top(&body, AS_U(36));
    as_empty(top, as_icon_folder, "No games yet", line, AS_NO_BTN, NULL);
    library_rom_dirs(a->cur_sys, dirs, sizeof(dirs));
    char *semi = strchr(dirs, ';');
    if (semi) *semi = 0;
    /* the folder, in a sunken well like a path field */
    float pw = AS_MIN(body.w, as_ceil8(as_txt_w(AS_T_LABEL, dirs) + AS_U(6)));
    AsRect well = as_rect(roundf(AS_SCREEN_W * 0.5f - pw * 0.5f), body.y, pw, AS_U(5));
    as_surface(well, well.h * 0.5f, AS_SUNKEN, 0);
    as_txt_mid(AS_T_LABEL, dirs, as_inset_xy(well, AS_U(3), 0), TH->text, AS_AL_CENTER);
    as_txt(AS_T_META, "Box art: media/<system>/<rom name>.png", AS_SCREEN_W * 0.5f, as_bottom(well) + AS_U(2), TH->text3, AS_AL_CENTER);
    AsHint h[] = { { AS_BACK, 0, "Back" } };
    if (!in_tabs) app_hints(a, h, 1);
}

static void draw_detail(App *a, const Game *g, AsRect r) {
    const SystemInfo *s = system_get(g->system);
    as_card(r);
    AsRect c = as_inset(r, AS_U(3));
    AsArt art = cover_art(g);
    AsRect ar = as_rect(roundf(as_cx(c) - AS_U(9)), c.y, AS_U(18), AS_U(18));
    as_elevation(as_art_rect(ar, &art), AS_R_MD, AS_ELEV_2);
    as_art(ar, AS_R_MD, &art);
    if (g->favorite) {   /* favourite: a heart badge on the art's corner */
        AsRect drawn = as_art_rect(ar, &art);
        float bx = as_right(drawn) - AS_U(1), by = drawn.y + AS_U(1);
        as_circle(bx, by, AS_U(2), TH->surface2);
        as_icon_heart_fill(bx, by, 20, TH->accent_text);
    }
    float y = as_bottom(ar) + AS_U(2);
    as_txt_fit(AS_T_TITLE, g->title, as_cx(c), y, c.w, TH->text, AS_AL_CENTER);
    y += as_txt_h(AS_T_TITLE);
    char sub[160];
    if (*g->tags) snprintf(sub, sizeof(sub), "%s  \xC2\xB7  %s", s->name, g->tags);
    else str_copy(sub, sizeof(sub), s->name);
    as_txt_fit(AS_T_CALLOUT, sub, as_cx(c), y, c.w, TH->text2, AS_AL_CENTER);
    y += as_txt_h(AS_T_CALLOUT) + AS_U(2);

    /* two facts: play time, and the resume point (or when it was last played) */
    char pt[40], when[48];
    format_playtime(g->playtime, pt, sizeof(pt));
    if (!g->playtime) str_copy(pt, sizeof(pt), "Not yet");
    bool res = app_resumes(g);
    format_ago_short(res ? app_auto_state_time(g) : g->last_played, when, sizeof(when));
    float half = c.w * 0.5f;
    as_txt(AS_T_META, "Played", c.x, y, TH->text3, AS_AL_LEFT);
    as_txt_fit(AS_T_LABEL, pt, c.x, y + as_txt_h(AS_T_META), half - AS_U(1), TH->text, AS_AL_LEFT);
    as_txt(AS_T_META, res ? "Resume point" : "Last played", as_right(c), y, TH->text3, AS_AL_RIGHT);
    as_txt_fit(AS_T_LABEL, g->last_played || res ? when : "Never", as_right(c), y + as_txt_h(AS_T_META), half - AS_U(1), TH->text, AS_AL_RIGHT);

    /* the primary action, mirroring ✕ (and tappable) */
    AsButtonSpec play = { res ? "Resume" : "Play", NULL, AS_CONFIRM, AS_BTN_PRIMARY };
    AsRect br = as_rect(c.x, as_bottom(c) - AS_H_BUTTON, c.w, AS_H_BUTTON);
    if (as_button(as_id("games.play"), br, &play, false) == AS_G_TAP && a->live) app_launch(a, g, true);
}

void games_body(App *a, AsRect body, bool in_tabs) {
    if (!a->games.count) { draw_empty(a, body, in_tabs); return; }
    float visible = visible_rows(body);
    int count = a->games.count;
    if (a->live) {
        /* only on a press: called every frame it would pull a touch scroll back to the focus */
        if (as_nav(AS_UP) || as_nav(AS_DOWN)) as_list_nav(&a->list, false, visible);
        if (as_nav(AS_LEFT)) as_list_focus(&a->list, MAX(0, a->list.index - (int)visible), visible);
        if (as_nav(AS_RIGHT)) as_list_focus(&a->list, MIN(count - 1, a->list.index + (int)visible), visible);
        if (!in_tabs) {   /* on the tabbed home L / R switch tabs instead */
            if (as_nav(AS_L)) jump_letter(a, -1, visible);
            if (as_nav(AS_R)) jump_letter(a, 1, visible);
        }
        Game *g = &a->games.items[a->list.index];
        if (as_pressed(AS_CONFIRM)) { app_launch(a, g, true); return; }
        if (as_pressed(AS_SQUARE)) toggle_favorite(a, g);
        if (as_pressed(AS_TRIANGLE)) sheet_open_game(a, g);
        count = a->games.count;
        if (!count) { draw_empty(a, body, in_tabs); return; }
    }
    AsRect list = as_cut_left(&body, LIST_W);
    as_cut_left(&body, AS_U(4));
    Game *cur = &a->games.items[a->list.index];
    AsArt cur_art = cover_art(cur);
    as_ambient(as_art_color(&cur_art));

    AsId lid = as_id("games.list");
    float max = AS_MAX(0.f, count - visible);
    a->list.scroll = as_touch_scroll(as_idx(lid, 1), list, false, &a->list.scroll_target, ROW_H, max);
    /* rows hang their 16 px padding outside the margin, so titles sit on the margin line */
    as_clip_push(as_rect(0, list.y - AS_U(1), as_right(list) + AS_U(2), list.h + AS_U(2)));
    int first = MAX(0, (int)floorf(a->list.scroll) - 1);
    int last = MIN(count - 1, (int)ceilf(a->list.scroll + visible));
    AsHit hit = { -1, AS_G_NONE };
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
            AsRowSpec row = { NULL, g->title, sub, NULL, g->favorite ? AS_ACC_ICON : AS_ACC_NONE,
                              false, false, false, false, as_icon_heart_fill };
            AsRect rr = as_rect(list.x - AS_U(2), roundf(list.y + (i - a->list.scroll) * ROW_H), list.w + AS_U(2), ROW_H);
            AsGesture g2 = as_row(as_idx(lid, i), rr, &row, f);
            if (g2) { hit.index = i; hit.gesture = g2; }
        }
    as_clip_pop();
    if (count > visible) as_scrollbar(as_rect(as_right(list) + AS_U(1), list.y, AS_HALF, list.h), a->list.scroll, visible, count);
    if (a->live && hit.gesture == AS_G_TAP) {
        if (hit.index == a->list.index) { app_launch(a, &a->games.items[hit.index], true); return; }
        as_list_focus(&a->list, hit.index, visible);
    } else if (a->live && hit.gesture == AS_G_LONG_PRESS) {
        as_list_focus(&a->list, hit.index, visible);
        sheet_open_game(a, &a->games.items[hit.index]);
    }

    draw_detail(a, &a->games.items[a->list.index], body);

    /* L / R jump: the letter shows over the list for a moment */
    if (a->jump_t > 0) {
        a->jump_t -= as_dt();
        float al = AS_CLAMP(a->jump_t * 3, 0.f, 1.f);
        AsRect k = as_center(list, AS_U(12), AS_U(12));
        as_alpha_push(al);
        as_elevation(k, AS_R_XL, AS_ELEV_2);
        as_surface(k, AS_R_XL, AS_RAISED, 1.f);
        as_txt_mid(AS_T_DISPLAY, a->jump_letter, k, TH->text, AS_AL_CENTER);
        as_alpha_pop();
    }
    Game *g = &a->games.items[a->list.index];
    if (in_tabs) {
        AsHint h[] = { { AS_L, AS_R, "Switch tab" }, { AS_CONFIRM, 0, app_resumes(g) ? "Resume" : "Play" },
                       { AS_SQUARE, 0, "Unfavorite" }, { AS_TRIANGLE, 0, "Options" }, { AS_START, 0, "Settings" } };
        app_hints(a, h, 5);
    } else {
        AsHint h[] = { { AS_L, AS_R, "Jump" }, { AS_CONFIRM, 0, app_resumes(g) ? "Resume" : "Play" },
                       { AS_SQUARE, 0, g->favorite ? "Unfavorite" : "Favorite" }, { AS_TRIANGLE, 0, "Options" },
                       { AS_BACK, 0, "Back" } };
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
        if (as_pressed(AS_BACK)) { go_back(a); return; }
        if (as_pressed(AS_START)) {   /* Settings from a system's games too; Start again lands on Systems */
            go_back(a);
            a->tab_before_settings = TAB_SYSTEMS;
            home_switch_tab(a, TAB_SETTINGS);
            return;
        }
        if (as_pressed(AS_SELECT) && a->cur_sys >= 0) sheet_open_system(a, a->cur_sys);
    }
    as_backdrop();
    const SystemInfo *s = system_get(a->cur_sys);
    AsRect bar = as_frame_top();
    /* back: a toolbar button on the margin, then the system's logo (or its name) */
    if (as_icon_button(as_id("games.back"), bar.x + AS_U(5) * 0.5f, as_cy(bar), AS_U(5), as_icon_chevron_left, false, false) == AS_G_TAP
        && a->live) { go_back(a); return; }
    AsRect title = as_rect(bar.x + AS_U(7), bar.y, AS_U(40), bar.h);
    const AsImage *logo = system_logo(a->cur_sys);
    if (logo) {
        int iw, ih;
        as_image_size(logo, &iw, &ih);
        float h = AS_U(4), w = roundf(iw * h / AS_MAX(ih, 1));
        if (w > title.w) { w = title.w; h = roundf(ih * w / AS_MAX(iw, 1)); }
        as_image_tint(logo, as_rect(title.x, roundf(as_cy(bar) - h * 0.5f), w, h), TH->text);
    } else {
        as_txt_mid(AS_T_TITLE, s->name, title, TH->text, AS_AL_LEFT);
    }
    char cnt[32];
    snprintf(cnt, sizeof(cnt), "%d game%s", a->games.count, a->games.count == 1 ? "" : "s");
    as_txt_mid(AS_T_META, cnt, as_rect(bar.x, bar.y, bar.w - AS_U(15), bar.h), TH->text3, AS_AL_RIGHT);
    as_status(as_right(bar), as_cy(bar));
    games_body(a, as_frame_body(), false);
}

/* ---------------------------------------------------------------- save states */
static void state_file(const Game *g, int slot, bool thumb, char *out, int cap) {
    char suffix[16];
    snprintf(suffix, sizeof(suffix), thumb ? ".st%d.png" : ".st%d", slot);
    paths_for_game(out, cap, "states", system_get(g->system)->id, g->path, suffix);
}

static void states_free(App *a) {
    for (int i = 0; i < a->states_n; i++) if (a->states[i].thumb) as_image_free(a->states[i].thumb);
    memset(a->states, 0, sizeof(a->states));
    a->states_n = 0;
}

/* Finds the game's save states once, when its sheet opens (ten stats; thumbnails load lazily). */
static void states_scan(App *a) {
    states_free(a);
    static const int order[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 0 };
    for (int k = 0; k < 10; k++) {
        char p[PATH_MAX_LEN];
        state_file(&a->sheet_game, order[k], false, p, sizeof(p));
        struct stat st;
        if (stat(p, &st) != 0) continue;
        SlotInfo *si = &a->states[a->states_n++];
        si->slot = order[k];
        si->time = (int64_t)st.st_mtime;
    }
    as_list_set(&a->states_list, a->states_n, 0);
}

/* Steps this game's emulator through: Default (the system's), then each installed emulator. */
static void cycle_game_core(const Game *g, const SystemInfo *s, int dir) {
    const char *opts[MAX_CORES_PER_SYSTEM + 1];
    int n = 0, cur = 0;
    opts[n++] = NULL;   /* Default */
    for (int i = 0; i < system_core_count(s); i++)
        if (launch_core_available(s->cores[i].id)) opts[n++] = s->cores[i].id;
    const char *own = library_game_core(g->system, g->path);
    for (int i = 1; i < n; i++) if (own && !strcmp(opts[i], own)) cur = i;
    library_set_game_core(g->system, g->path, opts[((cur + dir) % n + n) % n]);
}

/* ---------------------------------------------------------------- game sheet */
static void build_game_sheet(App *a) {
    Game *g = &a->sheet_game;
    const SystemInfo *s = system_get(g->system);
    Menu *m = &a->sheet;
    menu_reset(m, g->title, s->name);
    char nst[24];
    if (a->states_n) snprintf(nst, sizeof(nst), "%d saved", a->states_n);
    else str_copy(nst, sizeof(nst), "None yet");
    MenuItem *it = menu_add(m, G_STATES, "Save states", nst);
    it->icon = as_icon_grid; it->chevron = a->states_n > 0; it->disabled = !a->states_n;
    it = menu_add(m, G_FAV, g->favorite ? "Remove from favorites" : "Add to favorites", NULL);
    it->icon = g->favorite ? as_icon_heart_fill : as_icon_heart;
    /* this game's emulator: "Default (…)" follows the system's choice, a name pins it for this game */
    char emu[64];
    const char *own = library_game_core(g->system, g->path);
    if (own && launch_core_available(own)) str_copy(emu, sizeof(emu), system_core(s, own)->name);
    else snprintf(emu, sizeof(emu), "Default (%s)", system_core(s, settings_core_for(s->id))->name);
    it = menu_add(m, G_CORE, "Emulator", emu);
    it->icon = as_icon_gamepad;
    it->cycler = settings_installed_cores(s) > 1;
    it = menu_add(m, G_SYS, "System settings", NULL);
    it->icon = as_icon_gear; it->chevron = true;
    if (app_has_auto_state(g)) { it = menu_add(m, G_RESTART, "Start over", NULL); it->icon = as_icon_refresh; it->danger = true; }
    a->sheet_focus = CLAMP(a->sheet_focus, 0, m->count);
}

void sheet_open_game(App *a, const Game *g) {
    a->sheet_game = *g;
    a->sheet_kind = SHEET_GAME;
    a->sheet_focus = 0;
    states_scan(a);
    build_game_sheet(a);
    as_input_consume();   /* the press that opened it must not act inside it */
}

static void close_sheet(App *a) { a->sheet_kind = SHEET_NONE; a->sheet.active = false; states_free(a); }

static void game_sheet_act(App *a, int item, int dir) {
    Game *g = &a->sheet_game;
    const SystemInfo *s = system_get(g->system);
    switch (item) {
    case G_FAV: if (!dir) { toggle_favorite(a, g); g->favorite = !g->favorite; } break;
    case G_CORE: if (dir) cycle_game_core(g, s, dir); break;
    case G_SYS: if (!dir) { sheet_open_system(a, g->system); return; } break;
    case G_STATES:
        if (!dir && a->states_n) { a->sheet_kind = SHEET_STATES; as_input_consume(); return; }
        break;
    case G_RESTART:
        if (!dir) {
            a->sheet_kind = SHEET_CONFIRM;
            a->confirm = (AsDialog){ "Start over?",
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
    if (as_pressed(AS_BACK)) { close_sheet(a); return; }
    if (as_nav(AS_UP) && a->sheet_focus > 0) a->sheet_focus--;
    if (as_nav(AS_DOWN) && a->sheet_focus < m->count) a->sheet_focus++;
    if (a->sheet_focus == 0) {
        if (as_pressed(AS_CONFIRM)) app_launch(a, &a->sheet_game, true);
        return;
    }
    const MenuItem *it = &m->items[a->sheet_focus - 1];
    if (it->cycler && as_nav(AS_LEFT)) game_sheet_act(a, it->id, -1);
    else if (it->cycler && (as_nav(AS_RIGHT) || as_pressed(AS_CONFIRM))) game_sheet_act(a, it->id, 1);
    else if (as_pressed(AS_CONFIRM)) game_sheet_act(a, it->id, 0);
}

/* Sheet 480 wide: art 88 + title / meta / resume · 24 · button 48 · 16 · rows. */
static void draw_game_sheet(App *a, float open) {
    Game *g = &a->sheet_game;
    const SystemInfo *s = system_get(g->system);
    Menu *m = &a->sheet;
    AsRowSpec rows[8];
    for (int i = 0; i < m->count && i < 8; i++) rows[i] = menu_spec(&m->items[i]);
    float h = 2 * AS_U(4) + AS_U(11) + AS_U(3) + AS_H_BUTTON + AS_U(2) + as_group_h(rows, m->count);
    AsRect box = as_center(as_screen(), AS_U(60), as_ceil8(h));
    box.x = roundf(box.x); box.y = roundf(box.y);
    AsRect c = as_sheet(box, open, true);

    AsArt art = cover_art(g);
    AsRect head = as_cut_top(&c, AS_U(11));
    AsRect ar = as_cut_left(&head, AS_U(11));
    as_art(ar, AS_R_MD, &art);
    as_cut_left(&head, AS_U(2));
    float y = head.y;
    as_txt_fit(AS_T_TITLE, g->title, head.x, y, head.w, TH->text, AS_AL_LEFT);
    y += as_txt_h(AS_T_TITLE);
    char meta[160], pt[40];
    format_playtime(g->playtime, pt, sizeof(pt));
    if (g->playtime) snprintf(meta, sizeof(meta), "%s  \xC2\xB7  %s", s->name, pt);
    else str_copy(meta, sizeof(meta), s->name);
    as_txt_fit(AS_T_CALLOUT, meta, head.x, y, head.w, TH->text2, AS_AL_LEFT);
    y += as_txt_h(AS_T_CALLOUT);
    bool res = app_resumes(g);
    if (res) {
        char ago[48], line[80];
        ago_lower(app_auto_state_time(g), ago, sizeof(ago));
        snprintf(line, sizeof(line), "Resume point saved %s", ago);
        as_txt_fit(AS_T_META, line, head.x, y, head.w, TH->accent_text, AS_AL_LEFT);
    }
    as_cut_top(&c, AS_U(3));
    AsButtonSpec play = { res ? "Resume" : "Play", NULL, AS_CONFIRM, AS_BTN_PRIMARY };
    if (as_button(as_id("gs.play"), as_cut_top(&c, AS_H_BUTTON), &play, a->sheet_focus == 0) == AS_G_TAP) {
        a->sheet_focus = 0; app_launch(a, g, true); return;
    }
    as_cut_top(&c, AS_U(2));
    AsHit hit;
    as_group(as_id("gs.rows"), c.x, c.y, c.w, rows, m->count, a->sheet_focus - 1, &hit);
    if (hit.gesture == AS_G_TAP && hit.index >= 0) {
        a->sheet_focus = hit.index + 1;
        const MenuItem *it = &m->items[hit.index];
        game_sheet_act(a, it->id, it->cycler ? 1 : 0);
    }
    AsHint hints[] = { { AS_CONFIRM, 0, "Select" }, { AS_BACK, 0, "Close" } };
    as_hints(as_frame_hints(), hints, 2);
}


/* ---------------------------------------------------------------- save states sheet */
#define ST_CARD_W AS_U(24)          /* 192: thumbnails are 4:3, 192 x 144 */
#define ST_GAP AS_U(3)
static bool g_states_loaded;   /* a thumbnail was decoded this frame */

static void states_launch(App *a, int i) {
    if (i < 0 || i >= a->states_n) return;
    int slot = a->states[i].slot;
    Game g = a->sheet_game;
    states_free(a);
    app_launch_slot(a, &g, true, slot);
}

static void states_input(App *a) {
    if (as_pressed(AS_BACK)) { a->sheet_kind = SHEET_GAME; return; }
    if (as_nav(AS_LEFT) || as_nav(AS_RIGHT)) as_list_nav(&a->states_list, true, 4.f);
    if (as_pressed(AS_CONFIRM)) states_launch(a, a->states_list.index);
}

static AsGesture state_card(int i, AsRect r, bool focused, void *user) {
    App *a = user;
    SlotInfo *si = &a->states[i];
    /* one thumbnail decode per frame, so opening the sheet never stalls */
    if (!si->tried && !g_states_loaded) {
        g_states_loaded = true;
        si->tried = true;
        char p[PATH_MAX_LEN];
        state_file(&a->sheet_game, si->slot, true, p, sizeof(p));
        int w = 0, h = 0;
        uint8_t *px = as_rgba_load(p, 0, &w, &h);
        if (px) {
            float k = fminf(ST_CARD_W / (float)w, (ST_CARD_W * 0.75f) / (float)h);
            as_rgba_round_corners(px, w, h, AS_R_MD / k);
            si->thumb = as_image_rgba(px, w, h);
            free(px);
        }
    }
    char label[24], ago[40];
    if (si->slot) snprintf(label, sizeof(label), "Slot %d", si->slot);
    else str_copy(label, sizeof(label), "Backup");
    format_ago_short(si->time, ago, sizeof(ago));
    AsArt art = { si->thumb, label, ago, system_color(a->sheet_game.system), NULL };
    return as_cover(as_idx(as_id("st.card"), si->slot), r, 4.f / 3.f, &art, focused);
}

static void draw_states_sheet(App *a, float open) {
    g_states_loaded = false;
    float card_h = ST_CARD_W * 0.75f + AS_U(7);   /* thumbnail + caption (label, time) */
    float h = 2 * AS_U(4) + as_txt_h(AS_T_TITLE) + as_txt_h(AS_T_CALLOUT) + AS_U(3) + card_h + AS_U(2);
    AsRect box = as_center(as_screen(), AS_U(4) * 2 + 4 * ST_CARD_W + 3 * ST_GAP + AS_U(2), as_ceil8(h));
    box.x = roundf(box.x); box.y = roundf(box.y);
    AsRect c = as_sheet(box, open, true);
    as_txt(AS_T_TITLE, "Save states", c.x, c.y, TH->text, AS_AL_LEFT);
    as_cut_top(&c, as_txt_h(AS_T_TITLE));
    as_txt_fit(AS_T_CALLOUT, a->sheet_game.title, c.x, c.y, c.w, TH->text2, AS_AL_LEFT);
    as_cut_top(&c, as_txt_h(AS_T_CALLOUT) + AS_U(3));
    /* tap a card to focus it, tap it again to play from it */
    AsHit hit = as_shelf(as_id("st.shelf"), as_cut_top(&c, card_h), &a->states_list, ST_CARD_W, ST_GAP, true, state_card, a);
    if (hit.gesture == AS_G_TAP && a->sheet_kind == SHEET_STATES) {
        if (hit.index == a->states_list.index) { states_launch(a, hit.index); return; }
        as_list_focus(&a->states_list, hit.index, 4.f);
    }
    AsHint hints[] = { { AS_LEFT, AS_RIGHT, "Choose" }, { AS_CONFIRM, 0, "Play from here" }, { AS_BACK, 0, "Back" } };
    as_hints(as_frame_hints(), hints, 3);
}

/* ---------------------------------------------------------------- system sheet */
static void build_system_sheet(App *a) {
    const SystemInfo *s = system_get(a->sheet_system);
    Menu *m = &a->sheet;
    menu_reset(m, s->name, "Changes apply to this system only");
    MenuItem *it = menu_add(m, S_CORE, "Default emulator", system_core(s, settings_core_for(s->id))->name);
    it->icon = as_icon_gamepad;
    it->cycler = settings_installed_cores(s) > 1;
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
    as_input_consume();
}

static void system_sheet_act(App *a, MenuAction act, int id) {
    if (act == MENU_NONE) return;
    if (act == MENU_CLOSE) { close_sheet(a); return; }
    const SystemInfo *s = system_get(a->sheet_system);
    int dir = act == MENU_LEFT ? -1 : 1;
    if (id == S_CORE && act != MENU_ACTIVATE) settings_cycle_core(s, dir);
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
    float head = as_txt_h(AS_T_TITLE) + as_txt_h(AS_T_CALLOUT) + AS_U(3);
    float h = AS_MIN(AS_SCREEN_H - AS_U(8), 2 * AS_U(4) + head + menu_rows_h(m));
    AsRect box = as_center(as_screen(), AS_U(68), as_ceil8(h));
    box.x = roundf(box.x); box.y = roundf(box.y);
    AsRect c = as_sheet(box, open, true);
    as_txt_fit(AS_T_TITLE, m->title, c.x, c.y, c.w, TH->text, AS_AL_LEFT);
    as_txt_fit(AS_T_CALLOUT, m->subtitle, c.x, c.y + as_txt_h(AS_T_TITLE), c.w, TH->text2, AS_AL_LEFT);
    as_cut_top(&c, head);
    int id = 0;
    MenuAction act = menu_rows(m, as_id("ss.rows"), c, &id);
    system_sheet_act(a, act, id);
    AsHint h2[] = { { AS_LEFT, AS_RIGHT, "Change" }, { AS_BACK, 0, "Close" } };
    as_hints(as_frame_hints(), h2, 2);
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
    case SHEET_STATES: states_input(a); break;
    case SHEET_SYSTEM: { int id = 0; MenuAction act = menu_input(&a->sheet, &id); system_sheet_act(a, act, id); break; }
    case SHEET_CONFIRM:
        if (as_nav(AS_LEFT)) a->confirm.focus = 0;
        if (as_nav(AS_RIGHT)) a->confirm.focus = 1;
        if (as_pressed(AS_BACK)) confirm_choose(a, 0);
        else if (as_pressed(AS_CONFIRM)) confirm_choose(a, a->confirm.focus);
        break;
    default: break;
    }
    as_input_consume();   /* nothing under the sheet reacts to buttons */
}

void sheets_draw(App *a) {
    static SheetKind shown;   /* keeps drawing the last sheet while it closes */
    if (a->sheet_kind != SHEET_NONE) shown = a->sheet_kind;
    float open = as_spring(as_id("sheet.open"), a->sheet_kind != SHEET_NONE ? 1.f : 0.f, AS_SPRING_GLIDE);
    if (open < 0.01f || shown == SHEET_NONE) return;
    if (shown == SHEET_CONFIRM) {
        int choice = as_dialog(as_id("sheet.confirm"), &a->confirm, open);
        AsHint h[] = { { AS_LEFT, AS_RIGHT, "Choose" }, { AS_CONFIRM, 0, "Select" }, { AS_BACK, 0, "Cancel" } };
        as_hints(as_frame_hints(), h, 3);
        if (choice >= 0 && a->sheet_kind == SHEET_CONFIRM) confirm_choose(a, choice);
        return;
    }
    as_scrim(open);
    /* the scrim swallows touches meant for the screen beneath; tapping it closes the sheet */
    if (as_touch_block(as_id("sheet.scrim"), as_screen()) == AS_G_TAP && open > 0.9f) { close_sheet(a); return; }
    as_alpha_push(open);
    if (shown == SHEET_GAME) draw_game_sheet(a, open);
    else if (shown == SHEET_STATES) draw_states_sheet(a, open);
    else draw_system_sheet(a, open);
    as_alpha_pop();
}
