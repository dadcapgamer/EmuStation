/* quickmenu.c - the in-game overlay, drawn with Felt: states with thumbnails, display options,
 * core options.
 *
 * A panel slides in from the left (x 32..464) so the paused game stays visible on the right;
 * while a state row is focused, the slot's thumbnail shows there in a card (x 496..928, from y 32).
 * Buttons: up / down move, ← / → change, ✕ selects, ○ resumes (or leaves Emulator options).
 * Touch: tap a row to do what ✕ does, drag to scroll, tap outside the panel to resume. */
#include "runner.h"
#include "../common/library.h"
#include "../common/settings.h"
#include "../common/util.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    Q_RESUME = 1, Q_SLOT, Q_SAVE, Q_LOAD, Q_FF, Q_CORE_OPTS, Q_RESET, Q_EXIT,
    Q_SETTING_BASE = 100, Q_VAR_BASE = 300,
};

#define PANEL_W FE_U(54)
#define TH (fe_theme())

static FeIcon display_icon(const char *key) {
    if (!strcmp(key, "display.aspect")) return fe_icon_display;
    if (!strcmp(key, "display.filter")) return fe_icon_image;
    if (!strcmp(key, "display.scale")) return fe_icon_grid;
    return fe_icon_info;
}

static void build(Runner *r) {
    Menu *m = &r->menu;
    if (r->menu_core_opts) {
        menu_reset(m, "Emulator options", r->info.library_name);
        for (int i = 0; i < r->nvars && i < MENU_MAX; i++) {
            CoreVar *v = &r->vars[i];
            MenuItem *it = menu_add(m, Q_VAR_BASE + i, v->desc, v->nvalues ? v->values[v->cur] : "");
            it->cycler = v->nvalues > 1;
        }
        if (!r->nvars) menu_add(m, 0, "This core has no options", NULL)->disabled = true;
    } else {
        menu_reset(m, "", "");
        menu_add_header(m, "Play");
        menu_add(m, Q_RESUME, "Resume", NULL)->icon = fe_icon_play;
        char slot[16];
        snprintf(slot, sizeof(slot), "Slot %d", r->slot);
        MenuItem *it = menu_add(m, Q_SLOT, "State slot", slot);
        it->cycler = true; it->icon = fe_icon_grid;
        menu_add(m, Q_SAVE, "Save state", NULL)->icon = fe_icon_download;
        it = menu_add(m, Q_LOAD, "Load state", NULL);
        it->icon = fe_icon_refresh; it->disabled = !state_exists(r, r->slot);
        it = menu_add(m, Q_FF, "Fast-forward", NULL);
        it->toggle = true; it->on = r->ff; it->icon = fe_icon_next;
        menu_add_header(m, "Display");
        for (int i = 0; i < settings_count(); i++) {
            const OptionDef *d = settings_def(i);
            if (!d->runner || strncmp(d->key, "display.", 8)) continue;
            int v = settings_get(d->key, r->sys->id);
            char val[64];
            settings_value_label(d, v, val, sizeof(val));
            it = menu_add(m, Q_SETTING_BASE + i, d->label, d->type == OPT_BOOL ? NULL : val);
            if (d->type == OPT_BOOL) { it->toggle = true; it->on = v != 0; } else it->cycler = true;
            it->icon = display_icon(d->key);
        }
        menu_add_header(m, "Game");
        if (r->nvars) { it = menu_add(m, Q_CORE_OPTS, "Emulator options", NULL); it->chevron = true; it->icon = fe_icon_gear; }
        menu_add(m, Q_RESET, "Reset", NULL)->icon = fe_icon_refresh;
        menu_add(m, Q_EXIT, "Exit to Crescent", NULL)->icon = fe_icon_home;
    }
    m->active = true;
}

/* The slot's thumbnail, with its corners baked round at the size it is shown, drawn sharp. */
static void refresh_thumb(Runner *r, float box_w, float box_h) {
    if (r->slot_thumb_slot == r->slot) return;
    if (r->slot_thumb) fe_image_free(r->slot_thumb);
    r->slot_thumb = NULL;
    r->slot_thumb_slot = r->slot;
    char p[PATH_MAX_LEN];
    state_path(r, r->slot, p, sizeof(p), true);
    if (!file_exists(p)) return;
    int w = 0, h = 0;
    uint8_t *px = fe_rgba_load(p, 0, &w, &h);
    if (!px) return;
    float s = fminf(box_w / w, box_h / h);
    fe_rgba_round_corners(px, w, h, FE_R_MD / s);
    r->slot_thumb = fe_image_rgba(px, w, h);
    free(px);
    if (r->slot_thumb) fe_image_smooth(r->slot_thumb, false);
}

void qmenu_open(Runner *r) {
    r->menu_open = true;
    r->menu_core_opts = false;
    r->menu.sel = 0; r->menu.scroll = 0; r->menu.shown = 0;
    r->slot_thumb_slot = -99;
    audio_set_muted(true);
    build(r);
    fe_input_consume();   /* the shortcut that opened it must not act inside it */
}

static void close_menu(Runner *r) {
    r->menu_open = false;
    r->menu.active = false;
    r->suppress = r->in.held;
    core_vars_save(r);
    settings_save();
    audio_set_muted(!settings_get("audio.enabled", r->sys->id));
}

/* One handler for buttons and touch. */
static void act(Runner *r, MenuAction a, int id) {
    if (a == MENU_NONE) return;
    if (a == MENU_CLOSE) {
        if (r->menu_core_opts) { r->menu_core_opts = false; r->menu.sel = 0; r->menu.shown = 0; build(r); }
        else close_menu(r);
        return;
    }
    int dir = a == MENU_LEFT ? -1 : 1;
    switch (id) {
    case Q_RESUME: close_menu(r); return;
    case Q_SLOT: r->slot = (r->slot + dir + 10) % 10; break;
    case Q_SAVE: {
        char t[48];
        bool ok = state_save(r, r->slot);
        snprintf(t, sizeof(t), ok ? "State saved to slot %d" : "Couldn't save the state", r->slot);
        fe_toast_show(ok ? FE_TOAST_SUCCESS : FE_TOAST_ERROR, t);
        r->slot_thumb_slot = -99;
        break;
    }
    case Q_LOAD:
        if (state_load(r, r->slot)) { fe_toast_show(FE_TOAST_SUCCESS, "State loaded"); close_menu(r); return; }
        fe_toast_show(FE_TOAST_ERROR, "Couldn't load the state");
        break;
    case Q_FF: r->ff = !r->ff; break;
    case Q_CORE_OPTS: r->menu_core_opts = true; r->menu.sel = 0; r->menu.scroll = 0; r->menu.shown = 0; break;
    case Q_RESET: r->core.reset(); fe_toast_show(FE_TOAST_INFO, "Game reset"); close_menu(r); return;
    case Q_EXIT: runner_exit(r); return;
    default:
        if (id >= Q_VAR_BASE) {
            CoreVar *v = &r->vars[id - Q_VAR_BASE];
            if (v->nvalues) v->cur = (v->cur + dir + v->nvalues) % v->nvalues;
            r->vars_dirty = r->vars_changed = true;
        } else if (id >= Q_SETTING_BASE) {
            const OptionDef *d = settings_def(id - Q_SETTING_BASE);
            int v = settings_get(d->key, r->sys->id);
            if (d->type == OPT_ENUM) v = (v + dir + d->count) % d->count;
            else if (d->type == OPT_BOOL) v = !v;
            settings_set(d->key, d->per_system ? r->sys->id : NULL, v);
        }
        break;
    }
    build(r);
}

void qmenu_update(Runner *r) {
    int id = 0;
    MenuAction a = menu_input(&r->menu, &id);
    act(r, a, id);
}

/* Slot card: thumbnail 384 x 288 (4:3) · 16 · "Slot n" / saved when · backup note. */
static void draw_slot_card(Runner *r, FeRect area, float open) {
    const float tw = FE_U(48), th = FE_U(36);
    refresh_thumb(r, tw, th);
    float h = fe_ceil8(FE_U(3) + th + FE_U(2) + fe_txt_h(FE_T_LABEL) + (r->slot == 0 ? fe_txt_h(FE_T_META) : 0) + FE_U(3));
    FeRect card = fe_rect(area.x, area.y, area.w, h);
    card = fe_offset(card, roundf((1 - open) * FE_U(3)), 0);
    fe_alpha_push(open);
    fe_card(card);
    FeRect c = fe_inset(card, FE_U(3));
    FeRect box = fe_cut_top(&c, th);
    if (r->slot_thumb) {
        int iw, ih;
        fe_image_size(r->slot_thumb, &iw, &ih);
        float s = fminf(box.w / iw, box.h / ih);
        fe_image(r->slot_thumb, fe_center(box, roundf(iw * s), roundf(ih * s)), 1.f);
    } else {
        fe_surface(box, FE_R_MD, FE_SUNKEN, 0);
        fe_txt_mid(FE_T_LABEL, "Empty slot", box, TH->text3, FE_AL_CENTER);
    }
    fe_cut_top(&c, FE_U(2));
    char label[32], ago[48];
    snprintf(label, sizeof(label), "Slot %d", r->slot);
    FeRect line = fe_cut_top(&c, fe_txt_h(FE_T_LABEL));
    fe_txt_mid(FE_T_LABEL, label, line, TH->text, FE_AL_LEFT);
    if (r->slot_thumb) {
        format_ago(state_time(r, r->slot), ago, sizeof(ago));
        fe_txt_mid(FE_T_META, ago, line, TH->text3, FE_AL_RIGHT);
    }
    if (r->slot == 0) fe_txt(FE_T_META, "Backup from Start over", c.x, c.y, TH->text3, FE_AL_LEFT);
    fe_alpha_pop();
}

void qmenu_draw(Runner *r) {
    Menu *m = &r->menu;
    float open = fe_spring(fe_id("qm.open"), r->menu_open ? 1.f : 0.f, FE_SPRING_GLIDE);
    if (open < 0.01f) return;
    fe_scrim(open);
    /* tapping the paused game (outside the panel) resumes */
    if (fe_touch_block(fe_id("qm.scrim"), fe_screen()) == FE_G_TAP && r->menu_open && open > 0.9f) { close_menu(r); return; }

    FeRect panel = fe_rect(FE_MARGIN, FE_MARGIN, PANEL_W, FE_SCREEN_H - 2 * FE_MARGIN);
    panel = fe_offset(panel, -roundf((1 - open) * (PANEL_W + FE_MARGIN)), 0);
    fe_elevation(panel, FE_R_XL, FE_ELEV_3);
    fe_surface(panel, FE_R_XL, FE_RAISED, 0);
    fe_touch_block(fe_id("qm.panel"), panel);
    FeRect c = fe_inset(panel, FE_U(3));

    /* header: the system's logo (or name), then the game or the submenu's title */
    if (!r->logo) {
        char rel[64];
        snprintf(rel, sizeof(rel), "assets/logos/%s.png", r->sys->id);
        r->logo = fe_image_load(fe_asset(rel), 0);
    }
    FeRect logo = fe_cut_top(&c, FE_U(3));
    if (r->logo) {
        int iw, ih;
        fe_image_size(r->logo, &iw, &ih);
        float w = fminf(roundf(iw * logo.h / FE_MAX(ih, 1)), logo.w);
        fe_image_tint(r->logo, fe_rect(logo.x, logo.y, w, roundf(ih * w / FE_MAX(iw, 1))), TH->text2);
    } else {
        fe_txt_mid(FE_T_META, r->sys->name, logo, TH->text3, FE_AL_LEFT);
    }
    fe_cut_top(&c, FE_U(1));
    char stem[160];
    path_stem(stem, sizeof(stem), r->rom);
    fe_txt_fit(FE_T_TITLE, r->menu_core_opts ? "Emulator options" : stem, c.x, c.y, c.w, TH->text, FE_AL_LEFT);
    fe_cut_top(&c, fe_txt_h(FE_T_TITLE) + FE_U(2));

    int id = 0;
    MenuAction a = menu_rows(m, fe_id("qm.rows"), c, &id);
    if (r->menu_open) act(r, a, id);

    const MenuItem *cur = menu_current(m);
    int sid = cur ? cur->id : 0;
    if (!r->menu_core_opts && (sid == Q_SLOT || sid == Q_SAVE || sid == Q_LOAD)) {
        float x = FE_MARGIN + PANEL_W + FE_U(4);
        draw_slot_card(r, fe_rect(x, FE_MARGIN, FE_SCREEN_W - FE_MARGIN - x, 0), open);   /* level with the panel */
    }
    FeHint hints[] = { { FE_LEFT, FE_RIGHT, "Change" }, { FE_CONFIRM, 0, "Select" },
                       { FE_BACK, 0, r->menu_core_opts ? "Back" : "Resume" } };
    fe_hints(fe_frame_hints(), hints, 3);
}

void qmenu_free(Runner *r) {
    if (r->slot_thumb) fe_image_free(r->slot_thumb);
    if (r->logo) fe_image_free(r->logo);
    r->slot_thumb = r->logo = NULL;
}
