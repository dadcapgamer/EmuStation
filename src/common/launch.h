/* launch.h - the hand-off between the frontend (eboot.bin) and a core runner.
 *
 * The Vita has no dlopen for homebrew, and libretro cores all export the same retro_* symbols, so
 * each core is linked into its own runner executable: app0:<core>_libretro.self. The frontend
 * replaces itself with the runner via sceAppMgrLoadExec, and the runner replaces itself with the
 * frontend when the player exits. Process replacement gives each core the full memory budget.
 *
 *   frontend -> runner:  <core>.self --system gba --rom "ux0:.../game.gba" --title "Game" [--fresh | --slot N]
 *   runner -> frontend:  eboot.bin --return
 * Cursor position survives via session.ini, written by the frontend before it exits.      */
#pragma once

/* resume=false adds --fresh so the runner skips the auto state. */
/* Only returns when launching failed; the result is the error code. */
/* slot >= 0 starts from that save state (--slot N) instead of the resume point. */
int launch_game(const char *core_id, const char *system_id, const char *rom_path, const char *title, int resume, int slot);
/* Restart the frontend so it can report a failed launch (--launch-error <hex code>). */
void launch_frontend_error(int code);
void launch_frontend(void);
/* True when the runner for core_id ships in this build (app0:<id>_libretro.self, or the desktop dylib). */
int launch_core_available(const char *core_id);
/* Desktop only: directory holding <core>_libretro.{dylib,so,dll}. */
const char *launch_core_dir(void);
