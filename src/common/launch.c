#include "launch.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __vita__
#include <psp2/appmgr.h>
#include <psp2/kernel/processmgr.h>

void launch_game(const char *core_id, const char *system_id, const char *rom_path, int resume) {
    char self[128];
    snprintf(self, sizeof(self), "app0:cores/%s.self", core_id);
    char *argv[] = { "--system", (char *)system_id, "--rom", (char *)rom_path, resume ? NULL : "--fresh", NULL };
    LOG("loadexec %s %s", self, rom_path);
    sceAppMgrLoadExec(self, argv, NULL);
}

void launch_frontend(void) {
    char *argv[] = { "--return", NULL };
    sceAppMgrLoadExec("app0:eboot.bin", argv, NULL);
}

const char *launch_core_dir(void) { return "app0:cores"; }

int launch_core_available(const char *core_id) {
    char self[128];
    snprintf(self, sizeof(self), "app0:cores/%s.self", core_id);
    return file_exists(self);
}

#else
#include <unistd.h>

static char g_bin_dir[PATH_MAX_LEN] = ".";

const char *launch_core_dir(void) {
    const char *env = getenv("CRESCENT_CORES");
    return env ? env : "cores";
}

int launch_core_available(const char *core_id) {
    char p[PATH_MAX_LEN];
#if defined(__APPLE__)
    snprintf(p, sizeof(p), "%s/%s_libretro.dylib", launch_core_dir(), core_id);
#else
    snprintf(p, sizeof(p), "%s/%s_libretro.so", launch_core_dir(), core_id);
#endif
    return file_exists(p) || getenv("CRESCENT_ALL_CORES") != NULL;
}

static const char *bin_dir(void) {
    const char *env = getenv("CRESCENT_BIN");
    return env ? env : g_bin_dir;
}

void launch_game(const char *core_id, const char *system_id, const char *rom_path, int resume) {
    char runner[PATH_MAX_LEN];
    path_join(runner, sizeof(runner), bin_dir(), "crescent_runner");
    char *argv[] = { runner, "--core", (char *)core_id, "--system", (char *)system_id,
                     "--rom", (char *)rom_path, resume ? NULL : "--fresh", NULL };
    LOG("exec %s --core %s %s", runner, core_id, rom_path);
    execv(runner, argv);
    LOG("exec failed - is crescent_runner built next to crescent?");
}

void launch_frontend(void) {
    char fe[PATH_MAX_LEN];
    path_join(fe, sizeof(fe), bin_dir(), "crescent");
    char *argv[] = { fe, "--return", NULL };
    execv(fe, argv);
    exit(0);
}
#endif
