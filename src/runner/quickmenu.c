/* quickmenu.c - the in-game overlay: states with thumbnails, display options, core options. */
#include "runner.h"
#include "../common/library.h"
#include "../common/settings.h"
#include "../common/util.h"

#include <stdio.h>
#include <string.h>

enum {
    Q_RESUME = 1, Q_SLOT, Q_SAVE, Q_LOAD, Q_FF, Q_CORE_OPTS, Q_RESET, Q_EXIT,
    Q_SETTING_BASE = 100, Q_VAR_BASE = 300,
};

static void icon_exit(float cx, float cy, float s, Color c);

static void build(Runner *r) {
    Menu *m = &r->menu;
    int keep = m->sel;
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
        menu_add(m, 0, "Play", NULL)->header = true;
        menu_add(m, Q_RESUME, "Resume", NULL)->icon = icon_play;
        char slot[16];
        snprintf(slot, sizeof(slot), "Slot %d", r->slot);
        MenuItem *it = menu_add(m, Q_SLOT, "State slot", slot);
        it->cycler = true; it->icon = icon_bookmark;
        menu_add(m, Q_SAVE, "Save state", NULL)->icon = icon_check;
        it = menu_add(m, Q_LOAD, "Load state", NULL);
        it->icon = icon_restart; it->disabled = !state_exists(r, r->slot);
        it = menu_add(m, Q_FF, "Fast-forward", NULL);
        it->toggle = true; it->on = r->ff; it->icon = icon_ff;
        menu_add(m, 0, "Display", NULL)->header = true;
        for (int i = 0; i < settings_count(); i++) {
            const OptionDef *d = settings_def(i);
            if (!d->runner || strncmp(d->key, "display.", 8)) continue;
            int v = settings_get(d->key, r->sys->id);
            char val[64];
            settings_value_label(d, v, val, sizeof(val));
            it = menu_add(m, Q_SETTING_BASE + i, d->label, d->type == OPT_BOOL ? NULL : val);
            if (d->type == OPT_BOOL) { it->toggle = true; it->on = v != 0; } else it->cycler = true;
            it->icon = !strcmp(d->key, "display.aspect") ? icon_display : !strcmp(d->key, "display.filter") ? icon_sparkle :
                       !strcmp(d->key, "display.scale") ? icon_grid : icon_gauge;
        }
        menu_add(m, 0, "Game", NULL)->header = true;
        if (r->nvars) { it = menu_add(m, Q_CORE_OPTS, "Emulator options", NULL); it->chevron = true; it->icon = icon_gear; }
        menu_add(m, Q_RESET, "Reset", NULL)->icon = icon_restart;
        it = menu_add(m, Q_EXIT, "Exit to Crescent", NULL);
        it->icon = icon_exit;
    }
    m->sel = CLAMP(keep, 0, MAX(0, m->count - 1));
    m->active = true;
}

static void refresh_thumb(Runner *r) {
    if (r->slot_thumb_slot == r->slot) return;
    if (r->slot_thumb) SDL_DestroyTexture(r->slot_thumb);
    r->slot_thumb = NULL;
    r->slot_thumb_slot = r->slot;
    char p[PATH_MAX_LEN];
    state_path(r, r->slot, p, sizeof(p), true);
    if (file_exists(p)) r->slot_thumb = gfx_load_image(p, NULL, NULL);
    if (r->slot_thumb) SDL_SetTextureScaleMode(r->slot_thumb, SDL_ScaleModeNearest);
}

void qmenu_open(Runner *r) {
    r->menu_open = true;
    r->menu_core_opts = false;
    r->menu.sel = 0;
    r->slot_thumb_slot = -99;
    audio_set_muted(true);
    build(r);
}

static void close_menu(Runner *r) {
    r->menu_open = false;
    r->menu.active = false;
    r->suppress = r->in.held;
    core_vars_save(r);
    settings_save();
    audio_set_muted(!settings_get("audio.enabled", r->sys->id));
}

void qmenu_update(Runner *r) {
    int id = 0;
    MenuAction act = menu_update(&r->menu, &r->nav, &id);
    if (act == MENU_NONE) return;
    if (act == MENU_CLOSE) {
        if (r->menu_core_opts) { r->menu_core_opts = false; r->menu.sel = 0; build(r); }
        else close_menu(r);
        return;
    }
    int dir = act == MENU_LEFT ? -1 : 1;
    switch (id) {
    case Q_RESUME: close_menu(r); return;
    case Q_SLOT: r->slot = (r->slot + dir + 10) % 10; break;
    case Q_SAVE:
        { char t[48]; bool ok = state_save(r, r->slot); snprintf(t, sizeof(t), ok ? "State saved to slot %d" : "Couldn't save the state", r->slot);
          ui_toast_kind(t, ok ? TOAST_SUCCESS : TOAST_ERROR); }
        r->slot_thumb_slot = -99;
        break;
    case Q_LOAD:
        if (state_load(r, r->slot)) { ui_toast_kind("State loaded", TOAST_SUCCESS); close_menu(r); return; }
        ui_toast_kind("Couldn't load the state", TOAST_ERROR);
        break;
    case Q_FF: r->ff = !r->ff; break;
    case Q_CORE_OPTS: r->menu_core_opts = true; r->menu.sel = 0; break;
    case Q_RESET: r->core.reset(); ui_toast("Game reset"); close_menu(r); return;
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

static void icon_exit(float cx, float cy, float s, Color c) { icon_chevron(cx, cy, s, c, 1); }

static void draw_slot_preview(Runner *r, float x, float y, float w) {
    const DsColors *c = ds();
    refresh_thumb(r);
    float h = w * 3 / 4;
    ds_card(x, y, w, h + 64, R_LG);
    float ix = x + 16, iy = y + 16, iw2 = w - 32, ih2 = h - 16;
    if (r->slot_thumb) {
        int tw, th;
        SDL_QueryTexture(r->slot_thumb, NULL, NULL, &tw, &th);
        float fx, fy, fw, fh;
        gfx_fit(tw, th, ix, iy, iw2, ih2, &fx, &fy, &fw, &fh);
        gfx_image(r->slot_thumb, fx, fy, fw, fh, 1);
    } else {
        gfx_rrect(ix, iy, iw2, ih2, R_SM, c->surface2);
        ds_text(TS_SUBHEAD, "Empty slot", x + w / 2, iy + ih2 / 2 - 10, c->text3, AL_CENTER);
    }
    char label[48], ago[48];
    snprintf(label, sizeof(label), "Slot %d", r->slot);
    ds_text(TS_HEADLINE, label, ix, y + h + 14, c->text, AL_LEFT);
    if (r->slot_thumb) { format_ago(state_time(r, r->slot), ago, sizeof(ago)); ds_text(TS_FOOTNOTE, ago, x + w - 16, y + h + 18, c->text3, AL_RIGHT); }
    if (r->slot == 0) ds_text(TS_FOOTNOTE, "Backup from Start over", ix, y + h + 38, c->text3, AL_LEFT);
}

void qmenu_draw(Runner *r) {
    const DsColors *c = ds();
    Menu *m = &r->menu;
    r->menu_anim = ui_motion() ? anim_smooth(r->menu_anim, r->menu_open ? 1 : 0, 16, r->dt) : (r->menu_open ? 1 : 0);
    if (r->menu_anim < 0.01f) return;
    float o = ease_out_cubic(r->menu_anim);
    ds_scrim(o);
    /* panel: a floating sheet on the left, so the paused frame stays visible on the right */
    float pw = 420, px = 16 - (1 - o) * (pw + 20), py = 16, ph = SCREEN_H - 32;
    ds_sheet(px, py, pw, ph);
    char stem[160];
    path_stem(stem, sizeof(stem), r->rom);
    float x = px + 24;
    if (!ds_logo(r->sys->id, x, py + 22, 160, 22, c->text2, AL_LEFT))
        ds_text(TS_FOOTNOTE, r->sys->name, x, py + 24, c->text3, AL_LEFT);
    ds_text_fit(TS_TITLE, r->menu_core_opts ? "Emulator options" : stem, x, py + 52, pw - 48, c->text, AL_LEFT);
    menu_draw_rows(m, x, py + 96, pw - 48, ph - 96 - 20, r->dt);

    int sid = m->count ? m->items[m->sel].id : 0;
    if (!r->menu_core_opts && (sid == Q_SLOT || sid == Q_SAVE || sid == Q_LOAD))
        draw_slot_preview(r, px + pw + 40, 90, SCREEN_W - (px + pw + 40) - 40);

    Hint hints[] = { { r->nav.ok, BTN_COUNT, "Select" }, { r->nav.back, BTN_COUNT, r->menu_core_opts ? "Back" : "Resume" } };
    ui_hints(hints, 2);
}
