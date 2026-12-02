#include "launch.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __vita__
#include <psp2/appmgr.h>
#include <psp2/kernel/processmgr.h>

/* Runners sit in the root of app0:. On hardware LoadExec rejects SELFs in a subfolder with
 * SCE_APPMGR_ERROR_INVALID_SELF_PATH (0x8080201E); Vita3K does not check this. */

int launch_game(const char *core_id, const char *system_id, const char *rom_path, const char *title, int resume, int slot) {
    char self[128], slot_s[8];
    snprintf(self, sizeof(self), "app0:%s_libretro.self", core_id);
    snprintf(slot_s, sizeof(slot_s), "%d", slot);
    char *argv[10];
    int n = 0;
    argv[n++] = "--system"; argv[n++] = (char *)system_id;
    argv[n++] = "--rom"; argv[n++] = (char *)rom_path;
    argv[n++] = "--title"; argv[n++] = (char *)(title ? title : "");
    if (slot >= 0) { argv[n++] = "--slot"; argv[n++] = slot_s; }
    else if (!resume) argv[n++] = "--fresh";
    argv[n] = NULL;
    LOG("loadexec %s --system %s --rom %s%s (slot %d)", self, system_id, rom_path, resume ? "" : " --fresh", slot);
    int ret = sceAppMgrLoadExec(self, argv, NULL);
    LOG("loadexec failed: 0x%08X", (unsigned)ret);
    return ret;
}

void launch_frontend_error(int code) {
    char buf[16];
    snprintf(buf, sizeof(buf), "%08X", (unsigned)code);
    char *argv[] = { "--launch-error", buf, NULL };
    sceAppMgrLoadExec("app0:eboot.bin", argv, NULL);
}

void launch_frontend(void) {
    char *argv[] = { "--return", NULL };
    sceAppMgrLoadExec("app0:eboot.bin", argv, NULL);
}

const char *launch_core_dir(void) { return "app0:"; }

int launch_core_available(const char *core_id) {
    char self[128];
    snprintf(self, sizeof(self), "app0:%s_libretro.self", core_id);
    return file_exists(self);
}

#else
#include <unistd.h>

static char g_bin_dir[PATH_MAX_LEN] = ".";

const char *launch_core_dir(void) {
    const char *env = getenv("EMUSTATION_CORES");
    return env ? env : "cores";
}

int launch_core_available(const char *core_id) {
    char p[PATH_MAX_LEN];
#if defined(__APPLE__)
    snprintf(p, sizeof(p), "%s/%s_libretro.dylib", launch_core_dir(), core_id);
#else
    snprintf(p, sizeof(p), "%s/%s_libretro.so", launch_core_dir(), core_id);
#endif
    return file_exists(p) || getenv("EMUSTATION_ALL_CORES") != NULL;
}

static const char *bin_dir(void) {
    const char *env = getenv("EMUSTATION_BIN");
    return env ? env : g_bin_dir;
}

int launch_game(const char *core_id, const char *system_id, const char *rom_path, const char *title, int resume, int slot) {
    char runner[PATH_MAX_LEN], slot_s[8];
    path_join(runner, sizeof(runner), bin_dir(), "emustation_runner");
    snprintf(slot_s, sizeof(slot_s), "%d", slot);
    char *argv[14];
    int n = 0;
    argv[n++] = runner; argv[n++] = "--core"; argv[n++] = (char *)core_id;
    argv[n++] = "--system"; argv[n++] = (char *)system_id;
    argv[n++] = "--rom"; argv[n++] = (char *)rom_path;
    argv[n++] = "--title"; argv[n++] = (char *)(title ? title : "");
    if (slot >= 0) { argv[n++] = "--slot"; argv[n++] = slot_s; }
    else if (!resume) argv[n++] = "--fresh";
    argv[n] = NULL;
    LOG("exec %s --core %s %s", runner, core_id, rom_path);
    execv(runner, argv);
    LOG("exec failed - is emustation_runner built next to emustation?");
    return -1;
}

void launch_frontend_error(int code) {
    char fe[PATH_MAX_LEN], buf[16];
    path_join(fe, sizeof(fe), bin_dir(), "emustation");
    snprintf(buf, sizeof(buf), "%08X", (unsigned)code);
    char *argv[] = { fe, "--launch-error", buf, NULL };
    execv(fe, argv);
}

void launch_frontend(void) {
    char fe[PATH_MAX_LEN];
    path_join(fe, sizeof(fe), bin_dir(), "emustation");
    char *argv[] = { fe, "--return", NULL };
    execv(fe, argv);
    exit(0);
}
#endif
