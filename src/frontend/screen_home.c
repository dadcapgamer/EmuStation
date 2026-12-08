/* Home: four tabs, switched with L / R, a swipe, or a tap on the tab.
 *   Library   hero (most recent game: art, play time, resume point, Resume / Options) + shelf
 *   Systems   a carousel of system tiles; ✕ opens the game list, △ system settings
 *   Favorites game list (screen_games.c)
 *   Settings  grouped lists (screen_settings.c)
 *
 * Library    hero y 88..264 (art 176 · 32 · text), section y 288..320, shelf y 328..488
 * Systems    tiles y 112..312 (176 x 200, 24 apart), dots y 344, name y 368, line y 400 */
#include "app.h"
#include "../common/settings.h"
#include "../common/util.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static const char *const k_tabs[TAB_COUNT] = { "Library", "Systems", "Favorites", "Settings" };

#define SHELF_VISIBLE 7.f
#define SYS_VISIBLE 4.6f

void home_enter(App *a) {
    library_invalidate();
    library_reload_meta();
    bool show_empty = settings_get("ui.show_empty", NULL);
    int keep = a->sys_count ? a->systems[a->sys.index] : -1;
    a->sys_count = 0;
    for (int i = 0; i < system_count() && a->sys_count < MAX_SYSTEMS; i++) {
        if (!settings_system_playable(system_get(i)->id)) continue;
        if (show_empty || library_count(i) > 0) a->systems[a->sys_count++] = i;
    }
    if (!a->sys_count) /* nothing installed yet: list every playable system so empty states can guide */
        for (int i = 0; i < system_count() && a->sys_count < MAX_SYSTEMS; i++)
            if (settings_system_playable(system_get(i)->id)) a->systems[a->sys_count++] = i;
    int sel = 0;
    for (int i = 0; i < a->sys_count; i++) if (a->systems[i] == keep) sel = i;
    as_list_set(&a->sys, a->sys_count, sel);
    a->sys.touch_selects = true;   /* a carousel: swiping moves the current tile and the dots */
    a->recent_count = library_recent(a->recent, MAX_RECENT);
    as_list_set(&a->shelf, MAX(0, a->recent_count - 1), a->shelf.index);
    if (a->recent_count < 2) a->lib_zone = 0;
}

void home_switch_tab(App *a, int tab) {
    a->tab = tab;
    if (tab == TAB_FAVORITES) games_enter(a, SYS_FAVORITES);
    else if (tab == TAB_SETTINGS) settings_enter(a);
    else home_enter(a);
    as_spring_set(as_id("app.fade"), 0.5f);
}

/* ---------------------------------------------------------------- library */
static void play_or_options(App *a, const Game *g, int btn) {
    if (btn == 0) app_launch(a, g, true);
    else sheet_open_game(a, g);
}

static AsGesture shelf_item(int i, AsRect r, bool focused, void *user) {
    App *a = user;
    const Game *g = &a->recent[1 + i];
    char ago[40];
    format_ago_short(g->last_played, ago, sizeof(ago));
    AsArt art = cover_art(g);
    art.meta = ago;
    return as_cover(as_idx(as_id("lib.cover"), i), r, 1.f, &art, focused);
}

static void library_body(App *a, AsRect body) {
    if (!a->recent_count) {
        as_ambient(as_hexa(0, 0));
        /* tapping the action presses confirm, so both inputs land here */
        as_empty(body, as_icon_gamepad, "Nothing played yet", "Pick a system to start. Games you play show up here.",
                 AS_CONFIRM, "Browse systems");
        if (a->live && as_pressed(AS_CONFIRM)) home_switch_tab(a, TAB_SYSTEMS);
        AsHint h[] = { { AS_L, AS_R, "Switch tab" }, { AS_CONFIRM, 0, "Browse systems" }, { AS_START, 0, "Settings" } };
        app_hints(a, h, 3);
        return;
    }
    int shelf_n = a->recent_count - 1;   /* recent[0] is the hero */
    if (a->live) {
        if (a->lib_zone == 0) {
            if (as_nav(AS_LEFT)) a->lib_btn = 0;
            if (as_nav(AS_RIGHT)) a->lib_btn = 1;
            if (as_nav(AS_DOWN) && shelf_n > 0) a->lib_zone = 1;
            if (as_pressed(AS_CONFIRM)) play_or_options(a, &a->recent[0], a->lib_btn);
            if (as_pressed(AS_TRIANGLE)) sheet_open_game(a, &a->recent[0]);
        } else {
            if (as_nav(AS_LEFT) || as_nav(AS_RIGHT)) as_list_nav(&a->shelf, true, SHELF_VISIBLE);
            if (as_nav(AS_UP)) a->lib_zone = 0;
            const Game *g = &a->recent[1 + a->shelf.index];
            if (as_pressed(AS_CONFIRM)) app_launch(a, g, true);
            if (as_pressed(AS_TRIANGLE)) sheet_open_game(a, g);
        }
    }
    const Game *g = &a->recent[0];
    const SystemInfo *s = system_get(g->system);
    AsArt art = cover_art(g);
    const Game *focus_g = a->lib_zone == 1 && shelf_n > 0 ? &a->recent[1 + a->shelf.index] : g;
    AsArt focus_art = cover_art(focus_g);
    as_ambient(as_art_color(&focus_art));

    AsRect hero = as_cut_top(&body, AS_U(22));
    AsRect ar = as_cut_left(&hero, AS_U(22));
    as_elevation(as_art_rect(ar, &art), AS_R_LG, AS_ELEV_3);
    as_art(ar, AS_R_LG, &art);
    as_cut_left(&hero, AS_U(4));
    float y = hero.y;
    as_txt_fit(AS_T_DISPLAY, g->title, hero.x, y, hero.w, TH->text, AS_AL_LEFT);
    y += as_txt_h(AS_T_DISPLAY);
    char pt[48], meta[128];
    format_playtime(g->playtime, pt, sizeof(pt));
    snprintf(meta, sizeof(meta), "%s  \xC2\xB7  %s played", s->name, pt);
    as_txt_fit(AS_T_CALLOUT, meta, hero.x, y, hero.w, TH->text2, AS_AL_LEFT);
    y += as_txt_h(AS_T_CALLOUT) + AS_U(1);
    bool resume = app_resumes(g);
    char line[96], ago[48];
    format_ago(resume ? app_auto_state_time(g) : g->last_played, ago, sizeof(ago));
    ago[0] = (char)tolower((unsigned char)ago[0]);
    if (resume) snprintf(line, sizeof(line), "Resume point saved %s", ago);
    else if (g->last_played) snprintf(line, sizeof(line), "Last played %s", ago);
    else snprintf(line, sizeof(line), "Not played yet");
    as_icon_clock(hero.x + AS_U(1), y + as_txt_h(AS_T_META) * 0.5f, AS_U(2), TH->text3);
    as_txt_fit(AS_T_META, line, hero.x + AS_U(3), y, hero.w - AS_U(3), TH->text3, AS_AL_LEFT);

    AsButtonSpec play = { resume ? "Resume" : "Play", NULL, AS_CONFIRM, AS_BTN_PRIMARY };
    AsButtonSpec opt = { "Options", NULL, AS_TRIANGLE, AS_BTN_SECONDARY };
    AsRect br = as_rect(hero.x, as_bottom(hero) - AS_H_BUTTON, as_button_w(&play), AS_H_BUTTON);
    if (as_button(as_id("lib.play"), br, &play, a->lib_zone == 0 && a->lib_btn == 0) == AS_G_TAP) {
        a->lib_zone = 0; a->lib_btn = 0; play_or_options(a, g, 0);
    }
    br.x += br.w + AS_U(2); br.w = as_button_w(&opt);
    if (as_button(as_id("lib.opt"), br, &opt, a->lib_zone == 0 && a->lib_btn == 1) == AS_G_TAP) {
        a->lib_zone = 0; a->lib_btn = 1; play_or_options(a, g, 1);
    }

    if (shelf_n > 0) {
        as_cut_top(&body, AS_U(3));
        char count[32];
        snprintf(count, sizeof(count), "%d game%s", shelf_n, shelf_n == 1 ? "" : "s");
        as_section(as_cut_top(&body, AS_U(4)), "Recently played", count);
        as_cut_top(&body, AS_U(1));
        /* tap a cover to focus it, tap it again to play; long press = options */
        AsHit hit = as_shelf(as_id("lib.shelf"), body, &a->shelf, AS_U(13), AS_U(3), a->lib_zone == 1, shelf_item, a);
        if (hit.gesture == AS_G_TAP) {
            if (a->lib_zone == 1 && hit.index == a->shelf.index) app_launch(a, &a->recent[1 + hit.index], true);
            else { a->lib_zone = 1; as_list_focus(&a->shelf, hit.index, SHELF_VISIBLE); }
        } else if (hit.gesture == AS_G_LONG_PRESS) {
            a->lib_zone = 1; as_list_focus(&a->shelf, hit.index, SHELF_VISIBLE);
            sheet_open_game(a, &a->recent[1 + hit.index]);
        }
    }
    AsHint h[] = { { AS_L, AS_R, "Switch tab" }, { AS_CONFIRM, 0, a->lib_zone == 0 && resume ? "Resume" : "Play" },
                   { AS_TRIANGLE, 0, "Options" }, { AS_START, 0, "Settings" } };
    app_hints(a, h, 4);
}

/* ---------------------------------------------------------------- systems */
static const char *short_name(const SystemInfo *s) {
    static const struct { const char *id, *name; } names[] = {
        { "nes", "NES" }, { "snes", "Super NES" }, { "gb", "Game Boy" }, { "gbc", "Game Boy Color" },
        { "gba", "Game Boy Advance" }, { "sms", "Master System" }, { "gg", "Game Gear" }, { "md", "Mega Drive" },
        { "pce", "PC Engine" }, { "ngp", "Neo Geo Pocket" }, { "ws", "WonderSwan" }, { "a26", "Atari 2600" } };
    for (size_t i = 0; i < ARRAY_LEN(names); i++) if (!strcmp(names[i].id, s->id)) return names[i].name;
    return s->name;
}

static void open_system(App *a, int i) {
    games_enter(a, a->systems[i]);
    app_goto(a, SCR_GAMES);
}

static AsGesture tile_item(int i, AsRect r, bool focused, void *user) {
    App *a = user;
    int sys = a->systems[i];
    const SystemInfo *s = system_get(sys);
    int n = library_count(sys);
    char count[32];
    if (n) snprintf(count, sizeof(count), "%d game%s", n, n == 1 ? "" : "s");
    else snprintf(count, sizeof(count), "No games");
    AsArt art = { system_logo(sys), short_name(s), NULL, system_color(sys), NULL };
    return as_tile(as_idx(as_id("sys.tile"), i), r, &art, count, focused);
}

static void systems_body(App *a, AsRect body) {
    if (!a->sys_count) return;
    if (a->live) {
        /* only on a press: called every frame it would pull a touch scroll back to the focus */
        if (as_nav(AS_LEFT) || as_nav(AS_RIGHT)) as_list_nav(&a->sys, true, SYS_VISIBLE);
        if (as_pressed(AS_CONFIRM)) { open_system(a, a->sys.index); return; }
        if (as_pressed(AS_TRIANGLE)) sheet_open_system(a, a->systems[a->sys.index]);
    }
    int sys = a->systems[a->sys.index];
    const SystemInfo *s = system_get(sys);
    as_ambient(system_color(sys));

    AsHit hit = as_shelf(as_id("sys.row"), as_rect(body.x, AS_U(14), body.w, AS_U(25)), &a->sys, AS_U(22), AS_U(3),
                         true, tile_item, a);
    if (hit.gesture == AS_G_TAP) {
        if (hit.index == a->sys.index) { open_system(a, hit.index); return; }
        as_list_focus(&a->sys, hit.index, SYS_VISIBLE);
    } else if (hit.gesture == AS_G_LONG_PRESS) {
        as_list_focus(&a->sys, hit.index, SYS_VISIBLE);
        sheet_open_system(a, a->systems[hit.index]);
    }
    if (a->sys_count > 1) {
        int dot = as_page_dots(AS_SCREEN_W * 0.5f, AS_U(43), a->sys_count, a->sys.index);
        if (dot >= 0) as_list_focus(&a->sys, dot, SYS_VISIBLE);
    }
    /* the focused system, named in full, and what to do with it */
    as_txt_fit(AS_T_HEADING, s->name, AS_SCREEN_W * 0.5f, AS_U(46), body.w, TH->text, AS_AL_CENTER);
    char line[200];
    const char *core = system_core(s, settings_core_for(s->id))->name;
    const Game *last = NULL;
    for (int i = 0; i < a->recent_count; i++) if (a->recent[i].system == sys) { last = &a->recent[i]; break; }
    if (last) snprintf(line, sizeof(line), "Last played %s  \xC2\xB7  %s", last->title, core);
    else if (library_count(sys)) snprintf(line, sizeof(line), "%s  \xC2\xB7  emulated by %s", s->maker, core);
    else snprintf(line, sizeof(line), "No games yet. Copy them to roms/%s", s->id);
    as_txt_fit(AS_T_CALLOUT, line, AS_SCREEN_W * 0.5f, AS_U(50), body.w, TH->text2, AS_AL_CENTER);
    AsHint h[] = { { AS_L, AS_R, "Switch tab" }, { AS_CONFIRM, 0, "Open" }, { AS_TRIANGLE, 0, "System settings" },
                   { AS_START, 0, "Settings" } };
    app_hints(a, h, 4);
}

/* ---------------------------------------------------------------- shell */
void home_frame(App *a) {
    if (a->live) {
        int tab = a->tab;
        if (as_tabs_nav(&tab, TAB_COUNT, true)) home_switch_tab(a, tab);
        /* Start opens Settings and closes it again, as in Mixtape and Cutscene */
        else if (as_pressed(AS_START)) {
            if (a->tab != TAB_SETTINGS) { a->tab_before_settings = a->tab; home_switch_tab(a, TAB_SETTINGS); }
            else home_switch_tab(a, a->tab_before_settings);
        }
    }
    as_backdrop();
    AsRect bar = as_frame_top();
    int t = as_tabs(as_id("home.tabs"), bar, k_tabs, TAB_COUNT, a->tab);
    if (t >= 0 && t != a->tab && a->live) home_switch_tab(a, t);
    as_status(as_right(bar), as_cy(bar));
    AsRect body = as_frame_body();
    switch (a->tab) {
    case TAB_LIBRARY: library_body(a, body); break;
    case TAB_SYSTEMS: systems_body(a, body); break;
    case TAB_FAVORITES: games_body(a, body, true); break;
    case TAB_SETTINGS: settings_body(a, body); break;
    }
}
