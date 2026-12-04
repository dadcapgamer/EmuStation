/* library.h - ROM discovery and per-game metadata (favorites, play time, last played).
 * Metadata is keyed by "<system>/<file name>" so it survives moving the ROM folder. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "ini.h"

typedef struct Game {
    char path[512];
    char title[160];     /* file stem with "(USA)" style tags stripped */
    char tags[48];       /* "USA, Rev 1" */
    int system;          /* index into the system registry */
    bool favorite;
    uint32_t playtime;   /* seconds */
    int64_t last_played; /* epoch seconds, 0 = never */
} Game;

typedef struct GameList {
    Game *items;
    int count, cap;
} GameList;

void library_init(void);
void library_shutdown(void);
void library_reload_meta(void);

/* Scans every configured folder for one system. Fills `out` (cleared first). */
void library_scan_system(int system, GameList *out);
/* Fast count used by the home carousel (cached after the first scan). */
int  library_count(int system);
void library_invalidate(void);

/* sort_mode: 0 name, 1 recent, 2 playtime. Favorites never reorder; they get a star. */
void library_sort(GameList *list, int sort_mode);
/* Most recently played games across every system. */
int  library_recent(Game *out, int max);
/* Every game on every system, sorted by name. */
void library_all(GameList *out);
/* Played games across every system, most recent first (up to max). */
void library_recent_list(GameList *out, int max);
/* Favorites across every system. */
void library_favorites(GameList *out);

void library_set_favorite(Game *g, bool fav);
void library_add_playtime(int system, const char *rom_path, uint32_t seconds);
void library_save(void);

/* "/a;/b" folders scanned for a system (<ROM folder>/<id>, plus ux0:roms/<id> on Vita). */
void library_rom_dirs(int system, char *dst, int cap);

/* The ROM folder: holds one subfolder per system (gba, snes, ...). The default is <root>/roms;
 * Settings can pick another folder anywhere on the card ("library.rom_root" in config.ini).
 * A saved folder that is missing at launch (card swapped, folder deleted) is kept in config.ini
 * but the default is used until it comes back or the user resets it. */
const char *library_rom_root(void);           /* the folder in use */
void library_default_rom_root(char *dst, int cap);
const char *library_rom_root_saved(void);     /* the chosen folder, NULL when using the default */
bool library_rom_root_missing(void);          /* a chosen folder is set but wasn't found */
void library_set_rom_root(const char *dir);   /* NULL = back to the default; saves config.ini */
/* How many of the systems have a subfolder in dir (to warn about a folder with none). */
int  library_system_folders_in(const char *dir);

void gamelist_free(GameList *l);
void gamelist_push(GameList *l, const Game *g);

void format_playtime(uint32_t secs, char *dst, int cap);
/* Per-game emulator: NULL means "use the system's". library_core_for() is what a launch uses: the
 * game's own choice if that emulator ships, otherwise the system's. */
const char *library_game_core(int system, const char *rom_path);
void library_set_game_core(int system, const char *rom_path, const char *core_id);   /* NULL clears */
const char *library_core_for(int system, const char *rom_path);
void format_ago(int64_t epoch, char *dst, int cap);
/* Compact form for tight spaces: "Today", "1 h ago", "Yesterday", "3 d ago". */
void format_ago_short(int64_t epoch, char *dst, int cap);
