#include "paths.h"
#include "util.h"
#include "systems.h"
#include "launch.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __vita__
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#else
#include <unistd.h>
#endif

static char g_root[PATH_MAX_LEN];
static char g_app[PATH_MAX_LEN];

#ifdef __vita__
#define OLD_ROOT "ux0:data/Crescent"   /* the app's name before EmuStation */
#define NEW_ROOT "ux0:data/EmuStation"

/* Swap the old root for the new one inside a small text file (config.ini can hold extra ROM
 * folders, session.ini the last game's path). Written to a temp file first, then renamed over. */
static void retarget_file(const char *rel) {
    char path[PATH_MAX_LEN], tmp[PATH_MAX_LEN];
    snprintf(path, sizeof(path), NEW_ROOT "/%s", rel);
    snprintf(tmp, sizeof(tmp), NEW_ROOT "/%s.tmp", rel);
    SceUID f = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (f < 0) return;
    static char in[65536], out[65536 + 4096];
    int n = sceIoRead(f, in, sizeof(in) - 1);
    sceIoClose(f);
    if (n <= 0 || n >= (int)sizeof(in) - 1) return;   /* empty, unreadable or too big: leave it */
    in[n] = 0;
    size_t o = 0, ol = strlen(OLD_ROOT), nl = strlen(NEW_ROOT);
    bool changed = false;
    for (const char *s = in; *s;) {
        if (!strncmp(s, OLD_ROOT, ol) && o + nl < sizeof(out)) { memcpy(out + o, NEW_ROOT, nl); o += nl; s += ol; changed = true; }
        else if (o + 1 < sizeof(out)) out[o++] = *s++;
        else return;
    }
    if (!changed) return;
    SceUID w = sceIoOpen(tmp, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (w < 0) return;
    int wr = sceIoWrite(w, out, (SceSize)o);
    sceIoClose(w);
    if (wr != (int)o) { sceIoRemove(tmp); return; }
    sceIoRemove(path);
    sceIoRename(tmp, path);
}

/* First launch after the rename: move ux0:data/Crescent to ux0:data/EmuStation in one rename
 * (same device, so nothing is copied) and fix the paths saved inside it. Does nothing once the new
 * folder exists, so a half-finished move is never repeated over real data. Returns the result. */
static int migrate_old_root(void) {
    SceIoStat st;
    if (sceIoGetstat(NEW_ROOT, &st) >= 0) return 0;          /* already moved, or a fresh install */
    if (sceIoGetstat(OLD_ROOT, &st) < 0) return 0;           /* nothing to move */
    int r = sceIoRename(OLD_ROOT, NEW_ROOT);
    if (r < 0) return r;
    retarget_file("config.ini");
    retarget_file("session.ini");
    return 1;
}
#endif

void paths_init(const char *argv0) {
    (void)argv0;
#ifdef __vita__
    int moved = migrate_old_root();
    str_copy(g_root, sizeof(g_root), NEW_ROOT);
    str_copy(g_app, sizeof(g_app), "app0:assets");
#else
    const char *env = getenv("EMUSTATION_DATA");
    str_copy(g_root, sizeof(g_root), env ? env : "data");
    const char *assets = getenv("EMUSTATION_ASSETS");
    str_copy(g_app, sizeof(g_app), assets ? assets : "assets");
#endif
    static const char *dirs[] = { "", "roms", "media", "saves", "states", "system",
                                  "core_options", "themes" };
    for (size_t i = 0; i < ARRAY_LEN(dirs); i++) {
        char p[PATH_MAX_LEN];
        paths_data(p, sizeof(p), dirs[i]);
        mkdir_p(p);
    }
    /* One folder per system this build can play, so players see where games go. Systems with no
     * core in the VPK get none, and an empty one left by an older version is removed (rmdir only
     * removes empty folders, so games put there are never touched). */
    for (int i = 0; i < system_count(); i++) {
        const SystemInfo *s = system_get(i);
        bool playable = false;
        for (int k = 0; k < system_core_count(s) && !playable; k++)
            playable = launch_core_available(s->cores[k].id);
        char p[PATH_MAX_LEN];
        snprintf(p, sizeof(p), "%s/roms/%s", g_root, s->id);
        if (playable) mkdir_p(p);
#ifdef __vita__
        else sceIoRmdir(p);
#else
        else rmdir(p);
#endif
    }
#ifdef __vita__
    if (moved > 0) LOG("moved " OLD_ROOT " to " NEW_ROOT);
    else if (moved < 0) LOG("couldn't move " OLD_ROOT " to " NEW_ROOT ": 0x%08x", (unsigned)moved);
#endif
}

const char *paths_root(void) { return g_root; }
const char *paths_app(void) { return g_app; }

void paths_data(char *dst, size_t cap, const char *rel) {
    if (!rel || !*rel) str_copy(dst, cap, g_root);
    else path_join(dst, cap, g_root, rel);
}

void paths_asset(char *dst, size_t cap, const char *rel) { path_join(dst, cap, g_app, rel); }

void paths_for_game(char *dst, size_t cap, const char *kind, const char *system_id,
                    const char *rom_path, const char *suffix) {
    char dir[PATH_MAX_LEN], stem[256];
    snprintf(dir, sizeof(dir), "%s/%s/%s", g_root, kind, system_id);
    /* called every frame for visible games (resume checks): create each folder once, not per call */
    static char made[32][PATH_MAX_LEN];
    static int n_made;
    bool known = false;
    for (int i = 0; i < n_made && !known; i++) known = !strcmp(made[i], dir);
    if (!known && mkdir_p(dir) && n_made < 32) str_copy(made[n_made++], PATH_MAX_LEN, dir);
    path_stem(stem, sizeof(stem), rom_path);
    snprintf(dst, cap, "%s/%s%s", dir, stem, suffix ? suffix : "");
}
