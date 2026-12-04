/* paths.h - every on-disk location EmuStation uses, derived from one data root.
 *
 *   Vita:    ux0:data/EmuStation/  (moved from ux0:data/Crescent on first launch)
 *   Desktop: $EMUSTATION_DATA or ./data/
 *
 *   <root>/config.ini            global settings + per-system overrides
 *   <root>/library.ini           favorites, play time, last played
 *   <root>/session.ini           frontend cursor, restored after a game exits
 *   <root>/roms/<system>/        default ROM folders; Settings > ROM folder can pick another
 *                                folder for the per-system folders (library_rom_root())
 *   <root>/media/<system>/       box art: <rom stem>.png (libretro-thumbnails names work)
 *   <root>/saves/<system>/       battery saves (.srm)
 *   <root>/states/<system>/      save states (.st0-.st9, .auto) + .png thumbnails
 *   <root>/system/               BIOS files (gba_bios.bin, ...)
 *   <root>/core_options/         <core>.ini, libretro core variables
 *   <root>/themes/<name>/        user themes (theme.ini + optional bg.png)
 */
#pragma once
#include <stddef.h>

void paths_init(const char *argv0);
const char *paths_root(void);
const char *paths_app(void);   /* read-only bundle: app0: on Vita, ./assets on desktop */

void paths_data(char *dst, size_t cap, const char *rel);
void paths_asset(char *dst, size_t cap, const char *rel);
/* <root>/<kind>/<system>/<rom stem><suffix> — creates the directory. */
void paths_for_game(char *dst, size_t cap, const char *kind, const char *system_id,
                    const char *rom_path, const char *suffix);
