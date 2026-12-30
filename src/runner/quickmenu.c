/* quickmenu.c - the in-game overlay, drawn with Astro: states with thumbnails, display options,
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
    Q_RESUME = 1, Q_SLOT, Q_SAVE, Q_LOAD, Q_FF, Q_REWIND, Q_CORE_OPTS, Q_RESET, Q_EXIT,
    Q_SETTING_BASE = 100, Q_VAR_BASE = 300,
};

#define PANEL_W AS_U(54)
#define TH (as_theme())

static AsIcon display_icon(const char *key) {
    if (!strcmp(key, "display.aspect")) return as_icon_display;
    if (!strcmp(key, "display.filter")) return as_icon_image;
    if (!strcmp(key, "display.scale")) return as_icon_grid;
    if (!strcmp(key, "display.effect")) return as_icon_list;
    if (!strcmp(key, "display.effect_strength")) return as_icon_sun;
    if (!strcmp(key, "display.colour")) return as_icon_image;
    if (!strcmp(key, "display.ghosting")) return as_icon_moon;
    return as_icon_info;
}

static void build(Runner *r) {
    Menu *m = &r->menu;
    if (r->menu_core_opts) {
        menu_reset(m, "Emulator options", r->info.library_name);
        for (int i = 0; i < r->nvars && i < MENU_MAX; i++) {
            CoreVar *v = &r->vars[i];
            size_t kl = strlen(v->key);
            if (kl > 10 && !strcmp(v->key + kl - 10, "_frameskip")) continue;   /* driven by Frame skip */
            MenuItem *it = menu_add(m, Q_VAR_BASE + i, v->desc, v->nvalues ? v->values[v->cur] : "");
            it->cycler = v->nvalues > 1;
        }
        if (!r->nvars) menu_add(m, 0, "This core has no options", NULL)->disabled = true;
    } else {
        menu_reset(m, "", "");
        menu_add_header(m, "Play");
        menu_add(m, Q_RESUME, "Resume", NULL)->icon = as_icon_play;
        char slot[16];
        snprintf(slot, sizeof(slot), "Slot %d", r->slot);
        MenuItem *it = menu_add(m, Q_SLOT, "State slot", slot);
        it->cycler = true; it->icon = as_icon_grid;
        menu_add(m, Q_SAVE, "Save state", NULL)->icon = as_icon_download;
        it = menu_add(m, Q_LOAD, "Load state", NULL);
        it->icon = as_icon_refresh; it->disabled = !state_exists(r, r->slot);
        if (!plat_has_touchscreen()) {   /* PS TV can't double-tap: these rows are its way in */
            it = menu_add(m, Q_FF, "Fast-forward", NULL);
            it->toggle = true; it->on = r->ff; it->icon = as_icon_next;
            char back[24];
            int secs = (int)rewind_seconds(r);
            if (secs >= 60) snprintf(back, sizeof(back), "%d min %d s", secs / 60, secs % 60);
            else snprintf(back, sizeof(back), "%d s", secs);
            menu_add(m, Q_REWIND, "Rewind", rewind_unavailable() ? "Not available" : back)->icon = as_icon_prev;
        }
        /* in-game options (flag "runner" in the settings table), grouped by key prefix */
        static const struct { const char *title, *prefix; } groups[] = {
            { "Speed", "emu." }, { "Display", "display." }, { "Sound", "audio." }, { "Controls", "input." } };
        for (size_t g = 0; g < ARRAY_LEN(groups); g++) {
            menu_add_header(m, groups[g].title);
            for (int i = 0; i < settings_count(); i++) {
                const OptionDef *d = settings_def(i);
                bool display = !strncmp(d->key, "display.", 8);
                bool in_group = !strncmp(d->key, groups[g].prefix, strlen(groups[g].prefix));
                if (!d->runner || !in_group) continue;
                int v = settings_get(d->key, r->sys->id);
                char val[64];
                settings_value_label(d, v, val, sizeof(val));
                it = menu_add(m, Q_SETTING_BASE + i, d->label, d->type == OPT_BOOL ? NULL : val);
                if (d->type == OPT_BOOL) { it->toggle = true; it->on = v != 0; } else it->cycler = true;
                it->icon = display ? display_icon(d->key) : !strncmp(d->key, "audio.", 6) ? as_icon_volume
                         : !strncmp(d->key, "input.", 6) ? as_icon_gamepad : !strcmp(d->key, "emu.rewind_speed") ? as_icon_prev : as_icon_next;
            }
        }
        menu_add_header(m, "Game");
        if (r->nvars) { it = menu_add(m, Q_CORE_OPTS, "Emulator options", NULL); it->chevron = true; it->icon = as_icon_gear; }
        menu_add(m, Q_RESET, "Reset", NULL)->icon = as_icon_refresh;
        menu_add(m, Q_EXIT, "Exit to EmuStation", NULL)->icon = as_icon_home;
    }
    m->active = true;
}

/* The slot's thumbnail, with its corners baked round at the size it is shown, drawn sharp. */
static void refresh_thumb(Runner *r, float box_w, float box_h) {
    if (r->slot_thumb_slot == r->slot) return;
    if (r->slot_thumb) as_image_free(r->slot_thumb);
    r->slot_thumb = NULL;
    r->slot_thumb_slot = r->slot;
    r->slot_time = state_time(r, r->slot);
    char p[PATH_MAX_LEN];
    state_path(r, r->slot, p, sizeof(p), true);
    if (!file_exists(p)) return;
    int w = 0, h = 0;
    uint8_t *px = as_rgba_load(p, 0, &w, &h);
    if (!px) return;
    float s = fminf(box_w / w, box_h / h);
    as_rgba_round_corners(px, w, h, AS_R_MD / s);
    r->slot_thumb = as_image_rgba(px, w, h);
    free(px);
    if (r->slot_thumb) as_image_smooth(r->slot_thumb, false);
}

void qmenu_open(Runner *r) {
    emu_thread_pause(r);   /* the menu reads and changes the core: it must be idle */
    r->menu_open = true;
    r->menu_core_opts = false;
    r->menu.sel = 0; r->menu.scroll = 0; r->menu.shown = 0;
    r->slot_thumb_slot = -99;
    audio_set_muted(true);
    build(r);
    as_input_consume();   /* the shortcut that opened it must not act inside it */
}

static void close_menu(Runner *r) {
    r->menu_open = false;
    r->menu.active = false;
    r->suppress = r->in.held;
    core_vars_save(r);
    settings_save();
    audio_set_muted(!settings_get("audio.enabled", r->sys->id));
    rewind_sync(r);   /* an emulator option may have changed the state's size */
    emu_thread_resume(r);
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
        as_toast_show(ok ? AS_TOAST_SUCCESS : AS_TOAST_ERROR, t);
        r->slot_thumb_slot = -99;
        break;
    }
    case Q_LOAD:
        if (state_load(r, r->slot)) { as_toast_show(AS_TOAST_SUCCESS, "State loaded"); close_menu(r); return; }
        as_toast_show(AS_TOAST_ERROR, "Couldn't load the state");
        break;
    case Q_FF: r->ff = !r->ff; r->ff_keys = false; break;
    case Q_REWIND:
        if (rewind_unavailable()) { as_toast_show(AS_TOAST_INFO, rewind_unavailable()); return; }
        close_menu(r);
        rewind_play_start(r);
        return;
    case Q_CORE_OPTS: r->menu_core_opts = true; r->menu.sel = 0; r->menu.scroll = 0; r->menu.shown = 0; break;
    case Q_RESET: r->core.reset(); as_toast_show(AS_TOAST_INFO, "Game reset"); close_menu(r); return;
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
            else if (d->type == OPT_INT) v = CLAMP(v + dir * d->step, d->min, d->max);
            settings_set(d->key, d->per_system ? r->sys->id : NULL, v);
            if (!strcmp(d->key, "audio.volume")) audio_set_volume(v);
            if (!strcmp(d->key, "emu.frameskip")) r->vars_dirty = true;   /* the core re-reads its options */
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
static void draw_slot_card(Runner *r, AsRect area, float open) {
    const float tw = AS_U(48), th = AS_U(36);
    refresh_thumb(r, tw, th);
    float h = as_ceil8(AS_U(3) + th + AS_U(2) + as_txt_h(AS_T_LABEL) + (r->slot == 0 ? as_txt_h(AS_T_META) : 0) + AS_U(3));
    AsRect card = as_rect(area.x, area.y, area.w, h);
    card = as_offset(card, roundf((1 - open) * AS_U(3)), 0);
    as_alpha_push(open);
    as_card(card);
    AsRect c = as_inset(card, AS_U(3));
    AsRect box = as_cut_top(&c, th);
    if (r->slot_thumb) {
        int iw, ih;
        as_image_size(r->slot_thumb, &iw, &ih);
        float s = fminf(box.w / iw, box.h / ih);
        as_image(r->slot_thumb, as_center(box, roundf(iw * s), roundf(ih * s)), 1.f);
    } else {
        as_surface(box, AS_R_MD, AS_SUNKEN, 0);
        as_txt_mid(AS_T_LABEL, "Empty slot", box, TH->text3, AS_AL_CENTER);
    }
    as_cut_top(&c, AS_U(2));
    char label[32], ago[48];
    snprintf(label, sizeof(label), "Slot %d", r->slot);
    AsRect line = as_cut_top(&c, as_txt_h(AS_T_LABEL));
    as_txt_mid(AS_T_LABEL, label, line, TH->text, AS_AL_LEFT);
    if (r->slot_thumb) {
        format_ago(r->slot_time, ago, sizeof(ago));
        as_txt_mid(AS_T_META, ago, line, TH->text3, AS_AL_RIGHT);
    }
    if (r->slot == 0) as_txt(AS_T_META, "Backup from Start over", c.x, c.y, TH->text3, AS_AL_LEFT);
    as_alpha_pop();
}

/* Where the menu's drawing time goes (us, summed per second; runner_main.c logs and resets them):
 * 0 scrim + panel, 1 header (logo + title), 2 rows, 3 slot card + hints. */
uint64_t g_qm_time[4];

/* Fits the header text to w once (binary search on whole UTF-8 characters, with an ellipsis). */
static void fit_head(Runner *r, float w) {
    const char *src = r->menu_core_opts ? "Emulator options" : r->title;
    r->menu_head_w = w;
    r->menu_head_opts = r->menu_core_opts;
    str_copy(r->menu_head, sizeof(r->menu_head), src);
    if (as_txt_w(AS_T_TITLE, src) <= w) return;
    int lo = 0, hi = (int)strlen(src), best = 0;
    char t[200];
    while (lo <= hi) {
        int mid = (lo + hi) / 2, cut = mid;
        while (cut > 0 && (src[cut] & 0xC0) == 0x80) cut--;
        int e = cut;
        while (e > 0 && src[e - 1] == ' ') e--;
        snprintf(t, sizeof(t), "%.*s\xE2\x80\xA6", e, src);
        if (as_txt_w(AS_T_TITLE, t) <= w) { best = e; lo = mid + 1; } else hi = mid - 1;
    }
    snprintf(r->menu_head, sizeof(r->menu_head), "%.*s\xE2\x80\xA6", best, src);
}

void qmenu_draw(Runner *r) {
    Menu *m = &r->menu;
    uint64_t q0 = plat_ticks_us();
    float open = as_spring(as_id("qm.open"), r->menu_open ? 1.f : 0.f, AS_SPRING_GLIDE);
    if (open < 0.01f) return;
    as_scrim(open);
    /* tapping the paused game (outside the panel) resumes */
    if (as_touch_block(as_id("qm.scrim"), as_screen()) == AS_G_TAP && r->menu_open && open > 0.9f) { close_menu(r); return; }

    AsRect panel = as_rect(AS_MARGIN, AS_MARGIN, PANEL_W, AS_SCREEN_H - 2 * AS_MARGIN);
    panel = as_offset(panel, -roundf((1 - open) * (PANEL_W + AS_MARGIN)), 0);
    as_elevation(panel, AS_R_XL, AS_ELEV_3);
    as_surface(panel, AS_R_XL, AS_RAISED, 0);
    as_touch_block(as_id("qm.panel"), panel);
    AsRect c = as_inset(panel, AS_U(3));
    uint64_t q1 = plat_ticks_us();
    g_qm_time[0] += q1 - q0;

    /* header: the system's logo (or name), then the game or the submenu's title */
    if (!r->logo) {
        char rel[64];
        snprintf(rel, sizeof(rel), "assets/logos/%s.png", r->sys->id);
        r->logo = as_image_load(as_asset(rel), 0);
    }
    AsRect logo = as_cut_top(&c, AS_U(3));
    if (r->logo) {
        int iw, ih;
        as_image_size(r->logo, &iw, &ih);
        float w = fminf(roundf(iw * logo.h / AS_MAX(ih, 1)), logo.w);
        as_image_tint(r->logo, as_rect(logo.x, logo.y, w, roundf(ih * w / AS_MAX(iw, 1))), TH->text2);
    } else {
        as_txt_mid(AS_T_META, r->sys->name, logo, TH->text3, AS_AL_LEFT);
    }
    as_cut_top(&c, AS_U(1));
    if (r->menu_head_w != c.w || r->menu_head_opts != r->menu_core_opts || !r->menu_head[0])
        fit_head(r, c.w);
    as_txt(AS_T_TITLE, r->menu_head, c.x, c.y, TH->text, AS_AL_LEFT);
    as_cut_top(&c, as_txt_h(AS_T_TITLE) + AS_U(2));

    uint64_t q2 = plat_ticks_us();
    g_qm_time[1] += q2 - q1;
    int id = 0;
    MenuAction a = menu_rows(m, as_id("qm.rows"), c, &id);
    uint64_t q3 = plat_ticks_us();
    g_qm_time[2] += q3 - q2;
    if (r->menu_open) act(r, a, id);

    const MenuItem *cur = menu_current(m);
    int sid = cur ? cur->id : 0;
    if (!r->menu_core_opts && (sid == Q_SLOT || sid == Q_SAVE || sid == Q_LOAD)) {
        float x = AS_MARGIN + PANEL_W + AS_U(4);
        draw_slot_card(r, as_rect(x, AS_MARGIN, AS_SCREEN_W - AS_MARGIN - x, 0), open);   /* level with the panel */
    }
    AsHint hints[] = { { AS_LEFT, AS_RIGHT, "Change" }, { AS_CONFIRM, 0, "Select" },
                       { AS_BACK, 0, r->menu_core_opts ? "Back" : "Resume" } };
    as_hints(as_frame_hints(), hints, 3);
    g_qm_time[3] += plat_ticks_us() - q3;
}

void qmenu_free(Runner *r) {
    if (r->slot_thumb) as_image_free(r->slot_thumb);
    if (r->logo) as_image_free(r->logo);
    r->slot_thumb = r->logo = NULL;
}
