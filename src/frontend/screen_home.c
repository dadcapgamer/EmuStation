/* Home: four tabs switched with L/R.
 *   Library   hero (most recent game: cover, play time, resume point, Resume / Options) + shelf
 *   Systems   monochrome-logo tiles; ✕ opens the game list, △ system settings
 *   Favorites game list (screen_games.c body)
 *   Settings  grouped lists (screen_settings.c) */
#include "app.h"
#include "../common/paths.h"
#include "../common/settings.h"
#include "../common/util.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static const char *k_tabs[TAB_COUNT] = { "Library", "Systems", "Favorites", "Settings" };

#define TOP 82.0f
#define TILE_W 186.0f
#define TILE_GAP 32.0f

void home_enter(App *a) {
    library_invalidate();
    library_reload_meta();
    bool show_empty = settings_get("ui.show_empty", NULL);
    int keep = a->sys_count ? a->systems[a->sys_sel] : -1;
    a->sys_count = 0;
    for (int i = 0; i < system_count() && a->sys_count < MAX_SYSTEMS; i++) {
        if (!settings_system_playable(system_get(i)->id)) continue;
        if (show_empty || library_count(i) > 0) a->systems[a->sys_count++] = i;
    }
    if (!a->sys_count) /* nothing installed yet: list every playable system so empty states can guide */
        for (int i = 0; i < system_count() && a->sys_count < MAX_SYSTEMS; i++)
            if (settings_system_playable(system_get(i)->id)) a->systems[a->sys_count++] = i;
    a->sys_sel = 0;
    for (int i = 0; i < a->sys_count; i++) if (a->systems[i] == keep) a->sys_sel = i;
    a->recent_count = library_recent(a->recent, MAX_RECENT);
    a->shelf_sel = CLAMP(a->shelf_sel, 0, MAX(0, a->recent_count - 2));
    if (a->recent_count < 2) a->lib_zone = 0;
    if (a->tab == TAB_FAVORITES) games_enter(a, SYS_FAVORITES);
    if (a->tab == TAB_SETTINGS) settings_enter(a);
}

static void switch_tab(App *a, int dir) {
    a->tab = (a->tab + dir + TAB_COUNT) % TAB_COUNT;
    if (a->tab == TAB_FAVORITES) games_enter(a, SYS_FAVORITES);
    if (a->tab == TAB_SETTINGS) settings_enter(a);
    if (a->tab == TAB_LIBRARY || a->tab == TAB_SYSTEMS) home_enter(a);
    a->slide = ui_motion() ? 24.0f * dir : 0;
}

/* ---------------------------------------------------------------- library */
static void library_update(App *a) {
    Nav *n = &a->nav;
    int shelf_n = a->recent_count - 1; /* recent[0] is the hero */
    if (a->lib_zone == 0) {
        if (nav_hit(n, BTN_DOWN) && shelf_n > 0) a->lib_zone = 1;
        if (a->recent_count) {
            if (nav_hit(n, n->ok)) app_launch(a, &a->recent[0], true);
            if (nav_hit(n, BTN_TRIANGLE)) sheet_open_game(a, &a->recent[0]);
        } else if (nav_hit(n, n->ok)) switch_tab(a, 1); /* empty: "Browse systems" */
    } else {
        if (nav_hit(n, BTN_UP)) a->lib_zone = 0;
        if (nav_hit(n, BTN_LEFT) && a->shelf_sel > 0) a->shelf_sel--;
        if (nav_hit(n, BTN_RIGHT) && a->shelf_sel < shelf_n - 1) a->shelf_sel++;
        Game *g = &a->recent[1 + a->shelf_sel];
        if (nav_hit(n, n->ok)) app_launch(a, g, true);
        if (nav_hit(n, BTN_TRIANGLE)) sheet_open_game(a, g);
    }
}

static void library_draw(App *a, float ox) {
    const DsColors *c = ds();
    float x = DS_MARGIN + ox, y = TOP, w = SCREEN_W - 2 * DS_MARGIN, h = 214;
    ds_card(x, y, w, h, R_LG);
    if (!a->recent_count) {
        ds_empty(x + w / 2, y + 6, w - 200, icon_gamepad, "Nothing played yet",
                 "Pick a system to start. Games you play show up here.", "Browse systems", a->nav.ok);
        Hint hs[] = { { BTN_L, BTN_R, "Switch tab" }, { a->nav.ok, BTN_COUNT, "Browse systems" } };
        ui_hints(hs, 2);
        return;
    }
    Game *g = &a->recent[0];
    const SystemInfo *s = system_get(g->system);
    float ga = ds_mode() == DS_LIGHT ? 0.20f : 0.42f;
    gfx_rrect_grad(x, y, w * 0.65f, h, R_LG, col_alpha(rgb(s->color), ga), col_alpha(rgb(s->color), 0),
                   col_alpha(rgb(s->color2), ga * 0.8f), col_alpha(rgb(s->color), 0));
    app_cover(g, x + 22, y + 22, 150, h - 44, R_MD, false);
    float tx = x + 198, tw = w - (tx - x) - 22;
    ds_text_fit(TS_TITLE, g->title, tx, y + 26, tw, c->text, AL_LEFT);
    char pt[48], meta[128];
    format_playtime(g->playtime, pt, sizeof(pt));
    snprintf(meta, sizeof(meta), "%s · %s played", s->name, pt);
    ds_text_fit(TS_CALLOUT, meta, tx, y + 60, tw, c->text2, AL_LEFT);
    bool resume = app_has_auto_state(g) && settings_get("emu.autoload", s->id);
    if (resume) {
        char ago[48], strip[96];
        format_ago(app_auto_state_time(g), ago, sizeof(ago));
        ago[0] = (char)tolower((unsigned char)ago[0]);
        snprintf(strip, sizeof(strip), "Resume point · %s", ago);
        ds_info_strip(tx, y + 92, MIN(tw, ds_text_w(TS_SUBHEAD, strip) + 60), 36, icon_bookmark, strip, c->accent);
    } else {
        char ago[48], line[80];
        format_ago(g->last_played, ago, sizeof(ago));
        snprintf(line, sizeof(line), "Last played %s%s", g->last_played ? "" : "never", g->last_played ? ago : "");
        if (g->last_played) { char *p = line + 12; *p = (char)tolower((unsigned char)*p); }
        icon_clock(tx + 8, y + 108, 16, c->text3);
        ds_text(TS_CALLOUT, line, tx + 24, y + 98, c->text3, AL_LEFT);
    }
    float bx = tx, by = y + h - 22 - DS_BTN_L;
    bx += ds_button(bx, by, 0, DS_BTN_L, DSB_PRIMARY, a->lib_zone == 0 ? DS_FOCUSED : DS_DEFAULT,
                    resume ? "Resume" : "Play", NULL, a->nav.ok) + 14;
    ds_button(bx, by, 0, DS_BTN_L, DSB_SECONDARY, DS_DEFAULT, "Options", NULL, BTN_TRIANGLE);

    /* shelf */
    int shelf_n = a->recent_count - 1;
    if (shelf_n > 0) {
        ds_text(TS_TITLE2, "Recently played", x, 314, c->text, AL_LEFT);
        float cw = 132, gap = 16, sy = 348;
        float target = (float)MAX(0, a->shelf_sel - 4);
        a->shelf_anim = ui_motion() ? anim_smooth(a->shelf_anim, target, 16, a->dt) : target;
        gfx_clip(0, sy - 12, SCREEN_W, 200);
        for (int i = 0; i < shelf_n; i++) {
            Game *sg = &a->recent[1 + i];
            float cx = x + (i - a->shelf_anim) * (cw + gap);
            if (cx > SCREEN_W || cx + cw < 0) continue;
            bool f = a->lib_zone == 1 && i == a->shelf_sel;
            float lift = f ? 4 : 0;
            app_cover(sg, cx, sy - lift, cw, 102, R_MD, false);
            if (f) ds_focus_ring(cx, sy - lift, cw, 102, R_MD);
            ds_text_fit(TS_SUBHEAD, sg->title, cx, sy + 110, cw, f ? c->text : c->text2, AL_LEFT);
            char ago[40];
            format_ago_short(sg->last_played, ago, sizeof(ago));
            ds_text(TS_FOOTNOTE, ago, cx, sy + 130, c->text3, AL_LEFT);
        }
        gfx_unclip();
    }
    Hint hs[] = { { BTN_L, BTN_R, "Switch tab" }, { a->nav.ok, BTN_COUNT, a->lib_zone == 0 && resume ? "Resume" : "Play" },
                  { BTN_TRIANGLE, BTN_COUNT, "Options" } };
    ui_hints(hs, 3);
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

static void systems_update(App *a) {
    Nav *n = &a->nav;
    if (!a->sys_count) return;
    if (nav_hit(n, BTN_LEFT) && a->sys_sel > 0) a->sys_sel--;
    if (nav_hit(n, BTN_RIGHT) && a->sys_sel < a->sys_count - 1) a->sys_sel++;
    if (nav_hit(n, n->ok)) { games_enter(a, a->systems[a->sys_sel]); app_goto(a, SCR_GAMES, 1); }
    if (nav_hit(n, BTN_TRIANGLE)) sheet_open_system(a, a->systems[a->sys_sel]);
}

static void systems_draw(App *a, float ox) {
    const DsColors *c = ds();
    a->sys_anim = ui_motion() ? anim_smooth(a->sys_anim, (float)a->sys_sel, 18, a->dt) : a->sys_sel;
    int per_page = 4;
    float target = (float)CLAMP(a->sys_sel - 1, 0, MAX(0, a->sys_count - per_page));
    a->sys_scroll = ui_motion() ? anim_smooth(a->sys_scroll, target, 14, a->dt) : target;
    float x0 = DS_MARGIN + 6 + ox;
    for (int i = 0; i < a->sys_count; i++) {
        float x = x0 + (i - a->sys_scroll) * (TILE_W + TILE_GAP);
        if (x > SCREEN_W + 20 || x + TILE_W < -20) continue;
        const SystemInfo *s = system_get(a->systems[i]);
        float focus = CLAMP(1 - fabsf(i - a->sys_anim) * 1.6f, 0, 1);
        ds_tile(s->id, short_name(s), library_count(a->systems[i]), x, 112, TILE_W, TILE_W, focus);
    }
    int pages = (a->sys_count + per_page - 1) / per_page;
    if (pages > 1) ds_page_dots(SCREEN_W / 2.0f, 404, pages, a->sys_sel / per_page);
    /* detail line for the focused system */
    if (a->sys_count) {
        int sys = a->systems[a->sys_sel];
        const SystemInfo *s = system_get(sys);
        char line[200];
        const char *core = system_core(s, settings_core_for(s->id))->name;
        Game last;
        int found = 0;
        for (int i = 0; i < a->recent_count; i++) if (a->recent[i].system == sys) { last = a->recent[i]; found = 1; break; }
        if (found) snprintf(line, sizeof(line), "Last played %s · %s", last.title, core);
        else if (library_count(sys)) snprintf(line, sizeof(line), "%s · emulated by %s", s->maker, core);
        else snprintf(line, sizeof(line), "No games yet. Copy them to roms/%s", s->id);
        ds_text_fit(TS_CALLOUT, line, SCREEN_W / 2.0f, 428, SCREEN_W - 120, c->text2, AL_CENTER);
    }
    Hint hs[] = { { BTN_L, BTN_R, "Switch tab" }, { a->nav.ok, BTN_COUNT, "Open" }, { BTN_TRIANGLE, BTN_COUNT, "System settings" } };
    ui_hints(hs, 3);
}

/* ---------------------------------------------------------------- shell */
void home_update(App *a) {
    Nav *n = &a->nav;
    if (nav_hit(n, BTN_L)) { switch_tab(a, -1); return; }
    if (nav_hit(n, BTN_R)) { switch_tab(a, 1); return; }
    switch (a->tab) {
    case TAB_LIBRARY: library_update(a); break;
    case TAB_SYSTEMS: systems_update(a); break;
    case TAB_FAVORITES: games_body_update(a); break;
    case TAB_SETTINGS: settings_update(a); break;
    }
}

void home_draw(App *a) {
    const DsColors *c = ds();
    gfx_rect(0, 0, SCREEN_W, SCREEN_H, c->bg);
    ds_tabs(DS_MARGIN, 26, k_tabs, TAB_COUNT, a->tab, false);
    ds_status(SCREEN_W - DS_MARGIN, 30);
    float ox = a->slide;
    switch (a->tab) {
    case TAB_LIBRARY: library_draw(a, ox); break;
    case TAB_SYSTEMS: systems_draw(a, ox); break;
    case TAB_FAVORITES: games_body_draw(a, TOP, false); break;
    case TAB_SETTINGS: settings_draw(a, TOP); break;
    }
}
