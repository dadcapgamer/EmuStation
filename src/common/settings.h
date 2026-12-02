/* settings.h - one declarative table describes every option. The Settings screen, the in-game
 * quick menu and the runner all read from it, so adding an option is a one-line change.
 *
 * Values live in config.ini. Lookups check a per-system override first:
 *     [display]  aspect = "core"            global
 *     [system]   gba.display.aspect = "4x3" GBA only                                         */
#pragma once
#include <stdbool.h>
#include "ini.h"
#include "systems.h"

typedef enum { OPT_ENUM, OPT_BOOL, OPT_INT, OPT_THEME } OptType;

typedef struct OptionDef {
    const char *key;         /* "display.aspect" */
    const char *category;    /* "Display" */
    const char *label;
    const char *help;
    OptType type;
    const char *const *ids;     /* OPT_ENUM: stored values */
    const char *const *labels;  /* OPT_ENUM: shown values */
    int count;
    int def;                 /* default index (enum) / value (int, bool) */
    int min, max, step;      /* OPT_INT */
    bool per_system;         /* may be overridden per system */
    bool runner;             /* exposed in the in-game quick menu */
} OptionDef;

int settings_count(void);
const OptionDef *settings_def(int i);
const OptionDef *settings_find(const char *key);

void settings_load(void);
void settings_save(void);
Ini *settings_ini(void);

/* system_id may be NULL for the global value. */
int  settings_get(const char *key, const char *system_id);          /* enum index / int / bool */
const char *settings_get_id(const char *key, const char *system_id);/* enum id string */
void settings_set(const char *key, const char *system_id, int value);
bool settings_has_override(const char *key, const char *system_id);
void settings_clear_override(const char *key, const char *system_id);
/* Human readable current value, e.g. "4:3" or "70%". */
void settings_value_label(const OptionDef *d, int value, char *dst, int cap);

/* Per-system core choice ("system.<id>.core"). Falls back to an installed core. */
bool settings_system_playable(const char *system_id);
const char *settings_core_for(const char *system_id);
void settings_set_core_for(const char *system_id, const char *core_id);
/* How many of the system's emulators ship in this build. */
int settings_installed_cores(const SystemInfo *s);
/* Step the system's emulator to the next (dir 1) or previous (dir -1) installed one, and save. */
void settings_cycle_core(const SystemInfo *s, int dir);

/* Theme names are discovered at runtime and registered here. */
void settings_set_theme_names(const char *const *names, int count);
const char *settings_theme_name(void);
