/* Settings tab: grouped lists generated from the settings table (common/settings.c), with a card
 * on the right describing the focused option. ←/→ or ✕ change values. */
#include "app.h"
#include "../common/launch.h"
#include "../common/paths.h"
#include "../common/settings.h"
#include "../common/util.h"

#include <stdio.h>
#include <string.h>

enum { ST_OPT_BASE = 1000, ST_VERSION = 1, ST_DATA, ST_CORES, ST_LOGOS };

static IconFn icon_for(const char *key) {
    static const struct { const char *k; IconFn f; } map[] = {
        { "display.aspect", icon_display }, { "display.scale", icon_grid }, { "display.filter", icon_sparkle },
        { "display.show_fps", icon_gauge }, { "audio.enabled", icon_volume }, { "audio.volume", icon_volume },
        { "emu.autosave", icon_bookmark }, { "emu.autoload", icon_play }, { "emu.sram_interval", icon_clock },
        { "emu.ff_speed", icon_ff }, { "emu.cpu_clock", icon_gauge }, { "input.analog_dpad", icon_gamepad },
        { "input.swap_ab", icon_gamepad }, { "input.menu_combo", icon_dots }, { "input.rear_touch", icon_gamepad },
        { "ui.theme", icon_moon }, { "ui.confirm", icon_check }, { "ui.sort", icon_grid },
        { "ui.show_empty", icon_folder }, { "ui.animations", icon_sparkle }, { "ui.clock_24h", icon_clock },
    };
    for (size_t i = 0; i < ARRAY_LEN(map); i++) if (!strcmp(map[i].k, key)) return map[i].f;
    return icon_gear;
}

static void build(App *a, int keep) {
    Menu *m = &a->settings;
    menu_reset(m, "Settings", NULL);
    const char *cat = "";
    for (int i = 0; i < settings_count(); i++) {
        const OptionDef *d = settings_def(i);
        if (strcmp(cat, d->category)) { cat = d->category; menu_add(m, 0, cat, NULL)->header = true; }
        int v = settings_get(d->key, NULL);
        char val[64];
        settings_value_label(d, v, val, sizeof(val));
        MenuItem *it = menu_add(m, ST_OPT_BASE + i, d->label, d->type == OPT_BOOL ? NULL : val);
        it->icon = icon_for(d->key);
        if (d->type == OPT_BOOL) { it->toggle = true; it->on = v != 0; }
        else it->cycler = true;
    }
    menu_add(m, 0, "About", NULL)->header = true;
    menu_add(m, ST_VERSION, "Version", CRESCENT_VERSION)->icon = icon_info;
    menu_add(m, ST_DATA, "Data folder", paths_root())->icon = icon_folder;
    int cores = 0;
    for (int i = 0; i < system_count(); i++) {
        const SystemInfo *s = system_get(i);
        for (int k = 0; k < system_core_count(s); k++) cores += launch_core_available(s->cores[k].id) ? 1 : 0;
    }
    char nc[32];
    snprintf(nc, sizeof(nc), "%d installed", cores);
    menu_add(m, ST_CORES, "Emulators", nc)->icon = icon_gamepad;
    menu_add(m, ST_LOGOS, "System logos", "HVR88")->icon = icon_star_o;
    m->sel = keep;
    m->active = true;
}

void settings_enter(App *a) { build(a, a->settings.sel ? a->settings.sel : 1); }

void settings_update(App *a) {
    int id = 0;
    MenuAction act = menu_update(&a->settings, &a->nav, &id);
    if (act == MENU_NONE || act == MENU_CLOSE || id < ST_OPT_BASE) return;
    const OptionDef *d = settings_def(id - ST_OPT_BASE);
    int dir = act == MENU_LEFT ? -1 : 1;
    int v = settings_get(d->key, NULL);
    switch (d->type) {
    case OPT_ENUM: v = (v + dir + d->count) % d->count; break;
    case OPT_BOOL: v = !v; break;
    case OPT_INT: v = CLAMP(v + dir * d->step, d->min, d->max); break;
    case OPT_THEME: v = (v + dir + theme_count()) % theme_count(); break;
    }
    settings_set(d->key, NULL, v);
    if (d->type == OPT_THEME) theme_apply(theme_name(v));
    if (!strcmp(d->key, "ui.confirm")) nav_resolve_confirm(&a->nav);
    settings_save();
    build(a, a->settings.sel);
}

void settings_draw(App *a, float top) {
    const DsColors *c = ds();
    float x = DS_MARGIN + a->slide, w = 520, h = SCREEN_H - top - 56;
    menu_draw_rows(&a->settings, x, top + 4, w, h - 4, a->dt);

    /* explanation card for the focused row */
    float px = x + w + 24, pw = SCREEN_W - DS_MARGIN - px;
    ds_card(px, top + 4, pw, 200, R_LG);
    MenuItem *it = &a->settings.items[a->settings.sel];
    if (it->icon) it->icon(px + 30, top + 34, 24, c->accent);
    ds_text_fit(TS_HEADLINE, it->label, px + 54, top + 24, pw - 70, c->text, AL_LEFT);
    const char *help = NULL;
    if (it->id >= ST_OPT_BASE) {
        const OptionDef *d = settings_def(it->id - ST_OPT_BASE);
        help = d->help;
        if (!help) help = d->type == OPT_BOOL ? "Press to switch on or off." : "Use left and right to change.";
        if (d->per_system)
            ds_wrap(TS_FOOTNOTE, "Can be overridden per system: Systems tab, then Triangle.", px + 20, top + 160, pw - 40, c->text3, AL_LEFT);
    } else if (it->id == ST_LOGOS) {
        help = "Monochrome system logos by HVR88, from github.com/HVR88/Monochrome-Gaming-Logos. "
               "Logos are trademarks of their owners and are used for identification only.";
    } else if (it->id == ST_DATA) {
        help = "ROMs, box art, saves, states and settings all live here.";
    } else if (it->id == ST_CORES) {
        help = "Each system's emulator can be changed in its system settings.";
    } else {
        help = "Crescent, a libretro frontend for the PlayStation Vita.";
    }
    ds_wrap(TS_CALLOUT, help, px + 20, top + 62, pw - 40, c->text2, AL_LEFT);
    Hint hs[] = { { BTN_L, BTN_R, "Switch tab" }, { BTN_LEFT, BTN_RIGHT, "Change" } };
    ui_hints(hs, 2);
}
