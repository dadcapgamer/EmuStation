#include "settings.h"
#include "launch.h"
#include "paths.h"
#include "systems.h"
#include "util.h"

#include <stdio.h>
#include <string.h>

#define E(...) (const char *const[]){ __VA_ARGS__ }
#define ENUM(ids, labels) ids, labels, (int)(sizeof(labels) / sizeof(char *))

static const char *const aspect_ids[] = { "core", "4x3", "pixel", "stretch" };
static const char *const aspect_lbl[] = { "Core provided", "4:3", "Square pixels", "Stretch" };
static const char *const scale_ids[]  = { "fit", "integer" };
static const char *const scale_lbl[]  = { "Fit screen", "Integer" };
static const char *const filter_ids[] = { "sharp", "nearest", "linear" };
static const char *const filter_lbl[] = { "Sharp bilinear", "Nearest", "Bilinear" };
static const char *const effect_ids[]  = { "off", "scanlines", "lcd", "lcd3x", "crt", "crt_curved" };
static const char *const effect_lbl[]  = { "Off", "Scanlines", "LCD grid", "LCD3x", "CRT (PVM)", "CRT (TV)" };
static const char *const colour_ids[]  = { "off", "gba", "dmg", "pocket", "light", "red", "sepia", "grey" };
static const char *const colour_lbl[]  = { "Off", "GBA screen", "Game Boy green", "Game Boy Pocket", "Game Boy Light", "Red on black", "Sepia", "Greyscale" };
static const char *const ghost_ids[]   = { "off", "light", "strong" };
static const char *const ghost_lbl[]   = { "Off", "Light", "Strong" };
static const char *const fxpow_ids[]   = { "light", "medium", "heavy" };
static const char *const fxpow_lbl[]   = { "Light", "Medium", "Heavy" };
static const char *const ff_ids[]     = { "2", "3", "4", "8" };
static const char *const ff_lbl[]     = { "2x", "3x", "4x", "8x" };
static const char *const rw_ids[]     = { "1", "2", "3", "4", "8" };
static const char *const rw_lbl[]     = { "1x", "2x", "3x", "4x", "8x" };
static const char *const sram_ids[]   = { "0", "5", "15", "60" };
static const char *const sram_lbl[]   = { "On exit only", "Every 5 s", "Every 15 s", "Every minute" };
static const char *const clock_ids[]  = { "333", "444", "500" };
static const char *const clock_lbl[]  = { "333 MHz (battery)", "444 MHz", "500 MHz (overclock)" };
/* stored by id, so the order can change; input.c's combo_mask() reads the ids.
 * No PS button: tried and dropped 2026-12-03 (see docs/ARCHITECTURE.md §6). A saved "ps" from that
 * build is reset to the default in settings_load(). */
static const char *const menu_ids[]   = { "select_start", "l_r_start", "l_r_select", "touch" };
static const char *const menu_lbl[]   = { "Select + Start", "L + R + Start", "L + R + Select", "Tap top-right corner" };
/* accents in the order of assets/theme.md's Accents table (Moonlight first, then Astro's five) */
static const char *const accent_ids[] = { "moonlight", "iris", "peach", "mint", "rose", "sky" };
static const char *const accent_lbl[] = { "Moonlight", "Iris", "Peach", "Mint", "Rose", "Sky" };
static const char *const confirm_ids[]= { "auto", "cross", "circle" };
static const char *const confirm_lbl[]= { "System default", "Cross", "Circle" };
static const char *const sort_ids[]   = { "name", "recent", "playtime" };
static const char *const sort_lbl[]   = { "Name", "Recently played", "Most played" };
static const char *const fskip_ids[]  = { "auto", "off" };
static const char *const fskip_lbl[]  = { "Auto", "Off" };

static const OptionDef k_defs[] = {
    /* Display */
    { "display.aspect", "Display", "Aspect ratio", "How the game image is shaped on the 16:9 screen.",
      OPT_ENUM, ENUM(aspect_ids, aspect_lbl), 0, 0, 0, 0, true, true },
    { "display.scale", "Display", "Scaling", "Integer scaling keeps every pixel the same size.",
      OPT_ENUM, ENUM(scale_ids, scale_lbl), 0, 0, 0, 0, true, true },
    { "display.filter", "Display", "Filter", "Sharp bilinear: crisp pixels without shimmering.",
      OPT_ENUM, ENUM(filter_ids, filter_lbl), 0, 0, 0, 0, true, true },
    { "display.effect", "Display", "Screen effect", "Scanlines: the dark lines between rows on a CRT TV. LCD grid: the gaps between pixels on a handheld's screen. LCD3x: a handheld's red, green and blue stripes. CRT (PVM): a sharp studio monitor, flat, with a stripe colour mask and glowing highlights. CRT (TV): a home TV, with a curved tube, rounded corners, a slot colour mask and softer pixels.",
      OPT_ENUM, ENUM(effect_ids, effect_lbl), 0, 0, 0, 0, true, true },
    { "display.effect_strength", "Display", "Effect strength", NULL,
      OPT_ENUM, ENUM(fxpow_ids, fxpow_lbl), 1, 0, 0, 0, true, true },
    { "display.colour", "Display", "Colour", "GBA screen: the darker, softer colours of the original Game Boy Advance. The others tint the picture by brightness: the first Game Boy's green, the Pocket's grey, the Light's blue-green backlight, red on black, old photo sepia or plain grey.",
      OPT_ENUM, ENUM(colour_ids, colour_lbl), 0, 0, 0, 0, true, true },
    { "display.ghosting", "Display", "LCD ghosting", "Leaves a faint trail behind moving things, like an old handheld's slow screen. Some games flicker sprites on purpose and look right with it.",
      OPT_ENUM, ENUM(ghost_ids, ghost_lbl), 0, 0, 0, 0, true, true },
    { "display.show_fps", "Display", "Show FPS", "Frame rate counter in the corner while playing.",
      OPT_BOOL, NULL, NULL, 0, 0, 0, 1, 1, false, true },
    /* Audio */
    { "audio.enabled", "Audio", "Sound", "Turn sound off for this system.", OPT_BOOL, NULL, NULL, 0, 1, 0, 1, 1, true, true },
    { "audio.volume", "Audio", "Volume", NULL, OPT_INT, NULL, NULL, 0, 100, 0, 100, 10, false, true },
    /* Emulation */
    { "emu.autosave", "Emulation", "Save state on exit", "Writes an auto state when you leave a game.",
      OPT_BOOL, NULL, NULL, 0, 1, 0, 1, 1, true, false },
    { "emu.autoload", "Emulation", "Resume on launch", "Continues from the auto state when one exists.",
      OPT_BOOL, NULL, NULL, 0, 1, 0, 1, 1, true, false },
    { "emu.sram_interval", "Emulation", "Battery save flush", "How often in-game saves are written to the memory card.",
      OPT_ENUM, ENUM(sram_ids, sram_lbl), 1, 0, 0, 0, false, false },
    { "emu.frameskip", "Emulation", "Frame skip", "Auto: when a game can't keep up (Super FX games like Yoshi's Island), the emulator skips drawing some frames so the game and its sound stay at full speed. Off: every frame is drawn, and heavy games slow down.",
      OPT_ENUM, ENUM(fskip_ids, fskip_lbl), 0, 0, 0, 0, true, true },
    { "emu.ff_speed", "Emulation", "Fast-forward speed", "How many times faster than normal play. Heavy games may not reach the higher speeds.",
      OPT_ENUM, ENUM(ff_ids, ff_lbl), 1, 0, 0, 0, false, true },
    { "emu.rewind_speed", "Emulation", "Rewind speed", "How many times faster than normal play. Faster covers more ground, slower makes it easier to stop at the right moment.",
      OPT_ENUM, ENUM(rw_ids, rw_lbl), 1, 0, 0, 0, false, true },
    { "emu.rewind", "Emulation", "Rewind history", "Keeps the last minutes of play in memory, so you can go back. Double-tap the left side of the screen to rewind, then press Cross to play on from there. In games that need the Vita's full speed it steps back more coarsely, or not at all.",
      OPT_BOOL, NULL, NULL, 0, 1, 0, 1, 1, false, false },
    { "emu.cpu_clock", "Emulation", "CPU clock", "Higher clocks help demanding cores at some battery cost.",
      OPT_ENUM, ENUM(clock_ids, clock_lbl), 1, 0, 0, 0, true, false },
    /* Controls */
    { "input.analog_dpad", "Controls", "Left stick as D-pad", NULL,
      OPT_BOOL, NULL, NULL, 0, 1, 0, 1, 1, true, true },
    { "input.swap_ab", "Controls", "Swap A / B", "Puts A on Cross and B on Square.",
      OPT_BOOL, NULL, NULL, 0, 0, 0, 1, 1, true, true },
    { "input.menu_combo", "Controls", "Quick menu shortcut", "Opens the menu while you play. A tap in the top-right corner always works too.",
      OPT_ENUM, ENUM(menu_ids, menu_lbl), 0, 0, 0, 0, false, false },
    { "input.double_tap", "Controls", "Double-tap shortcuts", "While you play, double-tap the left side of the touchscreen to rewind or the right side to fast-forward. Cross stops either one. Turning this off turns off both rewind and fast-forward.",
      OPT_BOOL, NULL, NULL, 0, 1, 0, 1, 1, false, false },
    /* Interface */
    { "ui.theme", "Interface", "Theme", NULL, OPT_THEME, NULL, NULL, 0, 0, 0, 0, 0, false, false },
    { "ui.accent", "Interface", "Accent", "The colour of focus, buttons and highlights.",
      OPT_ENUM, ENUM(accent_ids, accent_lbl), 0, 0, 0, 0, false, false },
    { "ui.confirm", "Interface", "Confirm button", NULL,
      OPT_ENUM, ENUM(confirm_ids, confirm_lbl), 0, 0, 0, 0, false, false },
    { "ui.sort", "Interface", "Sort games by", NULL,
      OPT_ENUM, ENUM(sort_ids, sort_lbl), 0, 0, 0, 0, false, false },
    { "ui.show_empty", "Interface", "Show empty systems", NULL,
      OPT_BOOL, NULL, NULL, 0, 0, 0, 1, 1, false, false },
    { "ui.animations", "Interface", "Motion", "Turn off for instant transitions.",
      OPT_BOOL, NULL, NULL, 0, 1, 0, 1, 1, false, false },
    { "ui.clock_24h", "Interface", "24-hour clock", NULL,
      OPT_BOOL, NULL, NULL, 0, 1, 0, 1, 1, false, false },
};

static Ini g_ini;
static char g_path[PATH_MAX_LEN];
static const char *const *g_theme_names;
static int g_theme_count;

int settings_count(void) { return (int)ARRAY_LEN(k_defs); }
const OptionDef *settings_def(int i) { return &k_defs[i]; }
Ini *settings_ini(void) { return &g_ini; }

const OptionDef *settings_find(const char *key) {
    for (int i = 0; i < settings_count(); i++)
        if (!strcmp(k_defs[i].key, key)) return &k_defs[i];
    return NULL;
}

void settings_load(void) {
    ini_free(&g_ini);
    ini_init(&g_ini);
    paths_data(g_path, sizeof(g_path), "config.ini");
    ini_load(&g_ini, g_path);
    /* the PS button shortcut was withdrawn: back to the default, written on the next save */
    const char *combo = ini_get(&g_ini, "input.menu_combo", NULL);
    if (combo && !strcmp(combo, "ps")) settings_set("input.menu_combo", NULL, settings_find("input.menu_combo")->def);
    /* Rewind history was per system in test builds: one setting for all now, so the old values go */
    for (int i = 0; i < system_count(); i++)
        if (settings_has_override("emu.rewind", system_get(i)->id)) settings_clear_override("emu.rewind", system_get(i)->id);
}

void settings_save(void) {
    if (g_ini.dirty) ini_save(&g_ini, g_path);
}

static void override_key(char *dst, int cap, const char *key, const char *sys) {
    snprintf(dst, cap, "system.%s.%s", sys, key);
}

static int parse_value(const OptionDef *d, const char *v) {
    switch (d->type) {
    case OPT_ENUM:
        for (int i = 0; i < d->count; i++) if (!strcmp(d->ids[i], v)) return i;
        return d->def;
    case OPT_BOOL:
        return !strcmp(v, "1") || !str_cmp_ci(v, "true") || !str_cmp_ci(v, "on");
    case OPT_THEME:
        for (int i = 0; i < g_theme_count; i++) if (!str_cmp_ci(g_theme_names[i], v)) return i;
        return 0;
    default: {
        int n = 0;
        sscanf(v, "%d", &n);
        return CLAMP(n, d->min, d->max);
    }
    }
}

int settings_get(const char *key, const char *sys) {
    const OptionDef *d = settings_find(key);
    if (!d) return 0;
    const char *v = NULL;
    if (sys && d->per_system) {
        char ok[160];
        override_key(ok, sizeof(ok), key, sys);
        v = ini_get(&g_ini, ok, NULL);
    }
    if (!v) v = ini_get(&g_ini, key, NULL);
    return v ? parse_value(d, v) : d->def;
}

const char *settings_get_id(const char *key, const char *sys) {
    const OptionDef *d = settings_find(key);
    if (!d || d->type != OPT_ENUM) return "";
    return d->ids[settings_get(key, sys)];
}

static void encode(const OptionDef *d, int value, char *buf, int cap) {
    switch (d->type) {
    case OPT_ENUM: str_copy(buf, cap, d->ids[CLAMP(value, 0, d->count - 1)]); break;
    case OPT_THEME: str_copy(buf, cap, g_theme_count ? g_theme_names[CLAMP(value, 0, g_theme_count - 1)] : "Night"); break;
    default: snprintf(buf, cap, "%d", value); break;
    }
}

void settings_set(const char *key, const char *sys, int value) {
    const OptionDef *d = settings_find(key);
    if (!d) return;
    char buf[64];
    encode(d, value, buf, sizeof(buf));
    if (sys && d->per_system) {
        char ok[160];
        override_key(ok, sizeof(ok), key, sys);
        ini_set(&g_ini, ok, buf);
    } else {
        ini_set(&g_ini, key, buf);
    }
}

bool settings_has_override(const char *key, const char *sys) {
    char ok[160];
    override_key(ok, sizeof(ok), key, sys);
    return ini_get(&g_ini, ok, NULL) != NULL;
}

void settings_clear_override(const char *key, const char *sys) {
    char ok[160];
    override_key(ok, sizeof(ok), key, sys);
    ini_remove(&g_ini, ok);
}

void settings_value_label(const OptionDef *d, int value, char *dst, int cap) {
    switch (d->type) {
    case OPT_ENUM: str_copy(dst, cap, d->labels[CLAMP(value, 0, d->count - 1)]); break;
    case OPT_BOOL: str_copy(dst, cap, value ? "On" : "Off"); break;
    case OPT_THEME: str_copy(dst, cap, g_theme_count ? g_theme_names[CLAMP(value, 0, g_theme_count - 1)] : "Night"); break;
    case OPT_INT:
        if (!strcmp(d->key, "audio.volume")) snprintf(dst, cap, "%d%%", value);
        else snprintf(dst, cap, "%d", value);
        break;
    }
}

bool settings_system_playable(const char *sys) {
    const SystemInfo *si = system_find(sys);
    for (int i = 0; si && i < system_core_count(si); i++)
        if (launch_core_available(si->cores[i].id)) return true;
    return false;
}

const char *settings_core_for(const char *sys) {
    char k[96];
    snprintf(k, sizeof(k), "system.%s.core", sys);
    const SystemInfo *si = system_find(sys);
    const char *v = ini_get(&g_ini, k, NULL);
    const CoreInfo *c = system_core(si, v);
    if (launch_core_available(c->id)) return c->id;
    for (int i = 0; i < system_core_count(si); i++)       /* chosen core not shipped: use one that is */
        if (launch_core_available(si->cores[i].id)) return si->cores[i].id;
    return c->id;
}

void settings_set_core_for(const char *sys, const char *core_id) {
    char k[96];
    snprintf(k, sizeof(k), "system.%s.core", sys);
    ini_set(&g_ini, k, core_id);
}

void settings_set_theme_names(const char *const *names, int count) {
    g_theme_names = names;
    g_theme_count = count;
}

const char *settings_theme_name(void) {
    const char *v = ini_get(&g_ini, "ui.theme", "Night");
    return v;
}

int settings_installed_cores(const SystemInfo *s) {
    int n = 0;
    for (int i = 0; i < system_core_count(s); i++) n += launch_core_available(s->cores[i].id) ? 1 : 0;
    return n;
}

void settings_cycle_core(const SystemInfo *s, int dir) {
    int n = system_core_count(s), cur = 0;
    const char *id = settings_core_for(s->id);
    for (int i = 0; i < n; i++) if (!strcmp(s->cores[i].id, id)) cur = i;
    for (int step = 1; step <= n; step++) {
        const char *next = s->cores[((cur + dir * step) % n + n) % n].id;
        if (launch_core_available(next)) { settings_set_core_for(s->id, next); break; }
    }
    settings_save();
}
