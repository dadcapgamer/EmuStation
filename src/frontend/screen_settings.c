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

#define ROWS_W AS_U(66)

enum { ST_OPT_BASE = 1000, ST_CORE_BASE = 500, ST_VERSION = 1, ST_DATA, ST_CORES, ST_LOGOS, ST_ROMS, ST_ROMS_RESET };

static AsIcon icon_for(const char *key) {
    static const struct { const char *k; AsIcon f; } map[] = {
        { "display.aspect", as_icon_display }, { "display.scale", as_icon_grid }, { "display.filter", as_icon_image },
        { "display.effect", as_icon_list }, { "display.effect_strength", as_icon_sun }, { "display.colour", as_icon_image }, { "display.ghosting", as_icon_moon },
        { "display.show_fps", as_icon_info }, { "audio.enabled", as_icon_volume }, { "audio.volume", as_icon_volume },
        { "emu.autosave", as_icon_download }, { "emu.autoload", as_icon_play }, { "emu.sram_interval", as_icon_clock },
        { "emu.ff_speed", as_icon_next }, { "emu.cpu_clock", as_icon_refresh }, { "input.analog_dpad", as_icon_gamepad },
        { "input.swap_ab", as_icon_gamepad }, { "input.menu_combo", as_icon_more },
        { "input.double_tap", as_icon_next }, { "emu.rewind", as_icon_prev }, { "emu.rewind_speed", as_icon_prev },
        { "ui.theme", as_icon_moon }, { "ui.accent", as_icon_sun }, { "ui.confirm", as_icon_check }, { "ui.sort", as_icon_list },
        { "ui.show_empty", as_icon_folder }, { "ui.animations", as_icon_refresh }, { "ui.clock_24h", as_icon_clock },
    };
    for (size_t i = 0; i < ARRAY_LEN(map); i++) if (!strcmp(map[i].k, key)) return map[i].f;
    return as_icon_gear;
}

/* The home Settings tab holds only app-wide options. Picture, sound, frame skip and CPU options
 * belong to a system or a game: they live in each system's settings (Systems tab, then Triangle) and
 * in the in-game quick menu. Fast-forward and rewind are switched on
 * and off only here, and are the same for every system. A leading "#" starts a group; "@roms" is the ROM folder rows. */
static const char *const k_home[] = {
    "#Appearance", "ui.theme", "ui.accent", "ui.animations", "ui.clock_24h",
    "#Library",    "@roms", "ui.sort", "ui.show_empty",
    "#Controls",   "ui.confirm", "input.swap_ab", "input.analog_dpad", "input.menu_combo",
    "#Saving",     "emu.autoload", "emu.autosave", "emu.sram_interval",
    "#Fast-forward & rewind", "input.double_tap", "emu.rewind", "emu.ff_speed", "emu.rewind_speed",
};

static int def_index(const char *key) {
    for (int i = 0; i < settings_count(); i++) if (!strcmp(settings_def(i)->key, key)) return i;
    return -1;
}

static void build(App *a) {
    Menu *m = &a->settings;
    menu_reset(m, "Settings", NULL);
    for (size_t k = 0; k < ARRAY_LEN(k_home); k++) {
        if (k_home[k][0] == '#') { menu_add_header(m, k_home[k] + 1); continue; }
        if (!strcmp(k_home[k], "@roms")) {
            MenuItem *it = menu_add(m, ST_ROMS, "ROM folder", library_rom_root());
            it->icon = as_icon_folder;   /* a value row (Astro chevron rows show no value); ✕ opens the picker */
            if (library_rom_root_saved()) menu_add(m, ST_ROMS_RESET, "Reset to default", NULL)->icon = as_icon_refresh;
            continue;
        }
        int i = def_index(k_home[k]);
        if (i < 0) continue;
        const OptionDef *d = settings_def(i);
        int v = settings_get(d->key, NULL);
        char val[64];
        settings_value_label(d, v, val, sizeof(val));
        MenuItem *it = menu_add(m, ST_OPT_BASE + i, d->label, d->type == OPT_BOOL ? NULL : val);
        it->icon = icon_for(d->key);
        if (d->type == OPT_BOOL) { it->toggle = true; it->on = v != 0; }
        else it->cycler = true;
    }
    /* one row per system that has an emulator in this build; the same choice as the system sheet */
    menu_add_header(m, "Emulators");
    for (int i = 0; i < system_count(); i++) {
        const SystemInfo *si = system_get(i);
        int n = settings_installed_cores(si);
        if (!n) continue;
        MenuItem *it = menu_add(m, ST_CORE_BASE + i, si->name, system_core(si, settings_core_for(si->id))->name);
        it->icon = as_icon_gamepad;
        it->cycler = n > 1;
    }
    menu_add_header(m, "About");
    menu_add(m, ST_VERSION, "Version", EMUSTATION_VERSION)->icon = as_icon_info;
    menu_add(m, ST_DATA, "Data folder", paths_root())->icon = as_icon_folder;
    int cores = 0;
    for (int i = 0; i < system_count(); i++) {
        const SystemInfo *s = system_get(i);
        for (int k = 0; k < system_core_count(s); k++) cores += launch_core_available(s->cores[k].id) ? 1 : 0;
    }
    char nc[32];
    snprintf(nc, sizeof(nc), "%d installed", cores);
    menu_add(m, ST_CORES, "Emulators", nc)->icon = as_icon_gamepad;
    menu_add(m, ST_LOGOS, "System logos", "HVR88")->icon = as_icon_star;
    m->active = true;
}

void settings_focus(App *a, int id) {
    for (int i = 0; i < a->settings.count; i++) if (a->settings.items[i].id == id) a->settings.sel = i;
}

void settings_enter(App *a) {
    if (!a->settings.sel) a->settings.sel = 1;
    build(a);
}

static void change(App *a, MenuAction act, int id) {
    if (act == MENU_NONE || act == MENU_CLOSE) return;
    if (id == ST_ROMS && act == MENU_ACTIVATE) { picker_enter(a); return; }
    if (id == ST_ROMS_RESET && act == MENU_ACTIVATE) {
        library_set_rom_root(NULL);
        home_enter(a);   /* rescan */
        build(a);
        settings_focus(a, ST_ROMS);   /* the reset row is gone: stay on the folder row */
        as_toast_show(AS_TOAST_SUCCESS, "ROM folder reset to the default");
        return;
    }
    if (id >= ST_CORE_BASE && id < ST_OPT_BASE) {
        settings_cycle_core(system_get(id - ST_CORE_BASE), act == MENU_LEFT ? -1 : 1);
        build(a);
        return;
    }
    if (id < ST_OPT_BASE) return;
    const OptionDef *d = settings_def(id - ST_OPT_BASE);
    int dir = act == MENU_LEFT ? -1 : 1;
    int v = settings_get(d->key, NULL);
    switch (d->type) {
    case OPT_ENUM: v = (v + dir + d->count) % d->count; break;
    case OPT_BOOL: v = !v; break;
    case OPT_INT: v = CLAMP(v + dir * d->step, d->min, d->max); break;
    case OPT_THEME: v = (v + dir + AS_MODE_COUNT) % AS_MODE_COUNT; break;
    }
    settings_set(d->key, NULL, v);
    if (!strncmp(d->key, "ui.", 3)) prefs_apply();
    if (!strcmp(d->key, "ui.sort") || !strcmp(d->key, "ui.show_empty")) home_enter(a);
    settings_save();
    build(a);
}

static const char *help_for(const MenuItem *it, const char **note) {
    *note = NULL;
    if (it->id >= ST_OPT_BASE) {
        const OptionDef *d = settings_def(it->id - ST_OPT_BASE);
        if (d->per_system) *note = "This is the default for every system. Change it for one system in the Systems tab with Triangle.";
        if (d->help) return d->help;
        return d->type == OPT_BOOL ? "Press to switch on or off." : "Use left and right to change.";
    }
    if (it->id >= ST_CORE_BASE && it->id < ST_OPT_BASE) {
        *note = "This is the default for the system. A game can use a different one: open its details with Triangle.";
        const SystemInfo *si = system_get(it->id - ST_CORE_BASE);
        const char *c = settings_core_for(si->id);
        if (!strcmp(c, "snes9x2005")) return "Fast and light: runs nearly every SNES game at full speed on the Vita. Default.";
        if (!strcmp(c, "snes9x2010")) return "More accurate than Snes9x 2005, but heavier: some games slow down on the Vita.";
        if (!strcmp(c, "supafaust")) return "Spreads the work over the Vita's processor cores. Worth trying for Super FX games like Yoshi's Island.";
        if (!strcmp(c, "picodrive")) return "Fast, built for ARM processors like the Vita's. Default for Mega Drive.";
        if (!strcmp(c, "genesis_plus_gx")) return "Very accurate Sega emulator. Heavier than PicoDrive on Mega Drive games.";
        if (!strcmp(c, "gpsp")) return "Fastest GBA emulator on the Vita, using a recompiler. Default.";
        if (!strcmp(c, "vba_next")) return "Interpreter-based GBA emulator: try it when a game misbehaves in gpSP. Slower.";
        if (!strcmp(c, "fceumm")) return "Fast and compatible NES emulator. Default.";
        if (!strcmp(c, "nestopia")) return "Very accurate NES emulator, a little heavier than FCEUmm.";
        if (!strcmp(c, "gambatte")) return "Accurate and fast Game Boy emulator. Default.";
        return "The emulator used for this system's games. Use left and right to change.";
    }
    switch (it->id) {
    case ST_LOGOS: return "Monochrome system logos by HVR88, from github.com/HVR88/Monochrome-Gaming-Logos. "
                          "Logos are trademarks of their owners and are used for identification only.";
    case ST_DATA: return "Box art, saves, states, BIOS files and settings live here, and ROMs unless you choose another ROM folder.";
    case ST_ROMS: {
        static char buf[PATH_MAX_LEN + 160];
        if (library_rom_root_missing()) {
            snprintf(buf, sizeof(buf), "Couldn't find %s, so the default folder is in use. Insert that memory card, "
                     "or choose another folder.", library_rom_root_saved());
            *note = "Reset to default forgets the missing folder.";
        } else {
            snprintf(buf, sizeof(buf), "Holds one folder per system: gba, snes, md and so on. "
                     "Press to choose another folder on any memory card.");
            *note = "Box art stays in the data folder's media folder, and EmuStation also scans ux0:roms.";
        }
        return buf;
    }
    case ST_ROMS_RESET: {
        static char buf[PATH_MAX_LEN + 64];
        char def[PATH_MAX_LEN];
        library_default_rom_root(def, sizeof(def));
        snprintf(buf, sizeof(buf), "Go back to %s and scan it again. Your chosen folder isn't touched.", def);
        return buf;
    }
    case ST_CORES: return "Each system's emulator can be changed in its system settings.";
    default: return "EmuStation, a libretro frontend for the PlayStation Vita.";
    }
}

void settings_body(App *a, AsRect body) {
    Menu *m = &a->settings;
    as_ambient(as_hexa(0, 0));
    if (a->live) {
        int id = 0;
        MenuAction act = menu_input(m, &id);
        change(a, act, id);
    }
    AsRect rows = as_cut_left(&body, ROWS_W);
    as_cut_left(&body, AS_U(4));
    int id = 0;
    MenuAction act = menu_rows(m, as_id("settings.rows"), rows, &id);
    if (a->live) change(a, act, id);

    /* what the focused row does, in a card beside the list */
    const MenuItem *it = menu_current(m);
    if (it && !it->header) {
        const char *note;
        const char *help = help_for(it, &note);
        float w = body.w - 2 * AS_U(3);
        float hh = as_txt_wrap(AS_T_CALLOUT, help, 0, 0, w, as_hexa(0, 0), AS_AL_LEFT, 0);
        float nh = note ? AS_U(2) + as_txt_wrap(AS_T_META, note, 0, 0, w, as_hexa(0, 0), AS_AL_LEFT, 0) : 0;
        float h = as_ceil8(AS_U(3) + AS_U(3) + AS_U(2) + hh + nh + AS_U(3));
        AsRect card = as_rect(body.x, body.y + AS_HALF, body.w, h);
        as_card(card);
        AsRect c = as_inset(card, AS_U(3));
        AsRect head = as_cut_top(&c, AS_U(3));
        if (it->icon) { it->icon(head.x + AS_GLYPH * 0.5f, as_cy(head), AS_GLYPH, TH->accent_text); as_cut_left(&head, AS_GLYPH + AS_U(2)); }
        as_txt_mid(AS_T_LABEL, it->label, head, TH->text, AS_AL_LEFT);
        as_cut_top(&c, AS_U(2));
        float y = c.y + as_txt_wrap(AS_T_CALLOUT, help, c.x, c.y, c.w, TH->text2, AS_AL_LEFT, 0);
        if (note) as_txt_wrap(AS_T_META, note, c.x, y + AS_U(2), c.w, TH->text3, AS_AL_LEFT, 0);
    }
    bool opens = it && (it->id == ST_ROMS || it->id == ST_ROMS_RESET);
    AsHint h[] = { { AS_L, AS_R, "Switch tab" }, { AS_LEFT, AS_RIGHT, "Change" }, { AS_START, 0, "Back" } };
    if (opens) h[1] = (AsHint){ AS_CONFIRM, 0, it->id == ST_ROMS ? "Choose" : "Reset" };
    app_hints(a, h, 3);
}
