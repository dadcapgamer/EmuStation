/* Settings tab: grouped lists generated from the settings table (common/settings.c), with a card
 * on the right explaining the focused option. ← / → or ✕ change values; tapping a row does what
 * ✕ does.
 *
 * Layout: rows x 32..560 (scrolling), help card x 592..928, both from y 88. */
#include "app.h"
#include "../common/launch.h"
#include "../common/paths.h"
#include "../common/settings.h"
#include "../common/util.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define ROWS_W FE_U(66)

enum { ST_OPT_BASE = 1000, ST_VERSION = 1, ST_DATA, ST_CORES, ST_LOGOS };

static FeIcon icon_for(const char *key) {
    static const struct { const char *k; FeIcon f; } map[] = {
        { "display.aspect", fe_icon_display }, { "display.scale", fe_icon_grid }, { "display.filter", fe_icon_image },
        { "display.show_fps", fe_icon_info }, { "audio.enabled", fe_icon_volume }, { "audio.volume", fe_icon_volume },
        { "emu.autosave", fe_icon_download }, { "emu.autoload", fe_icon_play }, { "emu.sram_interval", fe_icon_clock },
        { "emu.ff_speed", fe_icon_next }, { "emu.cpu_clock", fe_icon_refresh }, { "input.analog_dpad", fe_icon_gamepad },
        { "input.swap_ab", fe_icon_gamepad }, { "input.menu_combo", fe_icon_more }, { "input.rear_touch", fe_icon_gamepad },
        { "ui.theme", fe_icon_moon }, { "ui.confirm", fe_icon_check }, { "ui.sort", fe_icon_list },
        { "ui.show_empty", fe_icon_folder }, { "ui.animations", fe_icon_refresh }, { "ui.clock_24h", fe_icon_clock },
    };
    for (size_t i = 0; i < ARRAY_LEN(map); i++) if (!strcmp(map[i].k, key)) return map[i].f;
    return fe_icon_gear;
}

static void build(App *a) {
    Menu *m = &a->settings;
    menu_reset(m, "Settings", NULL);
    const char *cat = "";
    for (int i = 0; i < settings_count(); i++) {
        const OptionDef *d = settings_def(i);
        if (strcmp(cat, d->category)) { cat = d->category; menu_add_header(m, cat); }
        int v = settings_get(d->key, NULL);
        char val[64];
        settings_value_label(d, v, val, sizeof(val));
        MenuItem *it = menu_add(m, ST_OPT_BASE + i, d->label, d->type == OPT_BOOL ? NULL : val);
        it->icon = icon_for(d->key);
        if (d->type == OPT_BOOL) { it->toggle = true; it->on = v != 0; }
        else it->cycler = true;
    }
    menu_add_header(m, "About");
    menu_add(m, ST_VERSION, "Version", CRESCENT_VERSION)->icon = fe_icon_info;
    menu_add(m, ST_DATA, "Data folder", paths_root())->icon = fe_icon_folder;
    int cores = 0;
    for (int i = 0; i < system_count(); i++) {
        const SystemInfo *s = system_get(i);
        for (int k = 0; k < system_core_count(s); k++) cores += launch_core_available(s->cores[k].id) ? 1 : 0;
    }
    char nc[32];
    snprintf(nc, sizeof(nc), "%d installed", cores);
    menu_add(m, ST_CORES, "Emulators", nc)->icon = fe_icon_gamepad;
    menu_add(m, ST_LOGOS, "System logos", "HVR88")->icon = fe_icon_star;
    m->active = true;
}

void settings_enter(App *a) {
    if (!a->settings.sel) a->settings.sel = 1;
    build(a);
}

static void change(App *a, MenuAction act, int id) {
    if (act == MENU_NONE || act == MENU_CLOSE || id < ST_OPT_BASE) return;
    const OptionDef *d = settings_def(id - ST_OPT_BASE);
    int dir = act == MENU_LEFT ? -1 : 1;
    int v = settings_get(d->key, NULL);
    switch (d->type) {
    case OPT_ENUM: v = (v + dir + d->count) % d->count; break;
    case OPT_BOOL: v = !v; break;
    case OPT_INT: v = CLAMP(v + dir * d->step, d->min, d->max); break;
    case OPT_THEME: v = (v + dir + FE_MODE_COUNT) % FE_MODE_COUNT; break;
    }
    settings_set(d->key, NULL, v);
    if (!strncmp(d->key, "ui.", 3)) app_apply_settings();
    if (!strcmp(d->key, "ui.sort") || !strcmp(d->key, "ui.show_empty")) home_enter(a);
    settings_save();
    build(a);
}

static const char *help_for(const MenuItem *it, const char **note) {
    *note = NULL;
    if (it->id >= ST_OPT_BASE) {
        const OptionDef *d = settings_def(it->id - ST_OPT_BASE);
        if (d->per_system) *note = "Can be changed per system: Systems tab, then Triangle.";
        if (d->help) return d->help;
        return d->type == OPT_BOOL ? "Press to switch on or off." : "Use left and right to change.";
    }
    switch (it->id) {
    case ST_LOGOS: return "Monochrome system logos by HVR88, from github.com/HVR88/Monochrome-Gaming-Logos. "
                          "Logos are trademarks of their owners and are used for identification only.";
    case ST_DATA: return "ROMs, box art, saves, states and settings all live here.";
    case ST_CORES: return "Each system's emulator can be changed in its system settings.";
    default: return "Crescent, a libretro frontend for the PlayStation Vita.";
    }
}

void settings_body(App *a, FeRect body) {
    Menu *m = &a->settings;
    fe_ambient(fe_hexa(0, 0));
    if (a->live) {
        int id = 0;
        MenuAction act = menu_input(m, &id);
        change(a, act, id);
    }
    FeRect rows = fe_cut_left(&body, ROWS_W);
    fe_cut_left(&body, FE_U(4));
    int id = 0;
    MenuAction act = menu_rows(m, fe_id("settings.rows"), rows, &id);
    if (a->live) change(a, act, id);

    /* what the focused row does, in a card beside the list */
    const MenuItem *it = menu_current(m);
    if (it && !it->header) {
        const char *note;
        const char *help = help_for(it, &note);
        float w = body.w - 2 * FE_U(3);
        float hh = fe_txt_wrap(FE_T_CALLOUT, help, 0, 0, w, fe_hexa(0, 0), FE_AL_LEFT, 0);
        float nh = note ? FE_U(2) + fe_txt_wrap(FE_T_META, note, 0, 0, w, fe_hexa(0, 0), FE_AL_LEFT, 0) : 0;
        float h = fe_ceil8(FE_U(3) + FE_U(3) + FE_U(2) + hh + nh + FE_U(3));
        FeRect card = fe_rect(body.x, body.y + FE_HALF, body.w, h);
        fe_card(card);
        FeRect c = fe_inset(card, FE_U(3));
        FeRect head = fe_cut_top(&c, FE_U(3));
        if (it->icon) { it->icon(head.x + FE_GLYPH * 0.5f, fe_cy(head), FE_GLYPH, TH->accent_text); fe_cut_left(&head, FE_GLYPH + FE_U(2)); }
        fe_txt_mid(FE_T_LABEL, it->label, head, TH->text, FE_AL_LEFT);
        fe_cut_top(&c, FE_U(2));
        float y = c.y + fe_txt_wrap(FE_T_CALLOUT, help, c.x, c.y, c.w, TH->text2, FE_AL_LEFT, 0);
        if (note) fe_txt_wrap(FE_T_META, note, c.x, y + FE_U(2), c.w, TH->text3, FE_AL_LEFT, 0);
    }
    FeHint h[] = { { FE_L, FE_R, "Switch tab" }, { FE_LEFT, FE_RIGHT, "Change" } };
    app_hints(a, h, 2);
}
