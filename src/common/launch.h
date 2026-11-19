/* launch.h - the hand-off between the frontend (eboot.bin) and a core runner.
 *
 * The Vita has no dlopen for homebrew, and libretro cores all export the same retro_* symbols, so
 * each core is linked into its own runner executable: app0:cores/<core>.self. The frontend
 * replaces itself with the runner via sceAppMgrLoadExec, and the runner replaces itself with the
 * frontend when the player exits. Process replacement gives each core the full memory budget.
 *
 *   frontend -> runner:  <core>.self --system gba --rom "ux0:.../game.gba"
 *   runner -> frontend:  eboot.bin --return
 * Cursor position survives via session.ini, written by the frontend before it exits.      */
#pragma once

/* resume=false adds --fresh so the runner skips the auto state. */
void launch_game(const char *core_id, const char *system_id, const char *rom_path, int resume);
void launch_frontend(void);
/* True when the runner for core_id ships in this build (app0:cores/<id>.self, or the desktop dylib). */
int launch_core_available(const char *core_id);
/* Desktop only: directory holding <core>_libretro.{dylib,so,dll}. */
const char *launch_core_dir(void);
