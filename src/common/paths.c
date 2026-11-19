#include "paths.h"
#include "util.h"
#include "systems.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char g_root[PATH_MAX_LEN];
static char g_app[PATH_MAX_LEN];

void paths_init(const char *argv0) {
    (void)argv0;
#ifdef __vita__
    str_copy(g_root, sizeof(g_root), "ux0:data/Crescent");
    str_copy(g_app, sizeof(g_app), "app0:assets");
#else
    const char *env = getenv("CRESCENT_DATA");
    str_copy(g_root, sizeof(g_root), env ? env : "data");
    const char *assets = getenv("CRESCENT_ASSETS");
    str_copy(g_app, sizeof(g_app), assets ? assets : "assets");
#endif
    static const char *dirs[] = { "", "roms", "media", "saves", "states", "system",
                                  "core_options", "themes" };
    for (size_t i = 0; i < ARRAY_LEN(dirs); i++) {
        char p[PATH_MAX_LEN];
        paths_data(p, sizeof(p), dirs[i]);
        mkdir_p(p);
    }
    /* one folder per system so players can see where games go */
    for (int i = 0; i < system_count(); i++) {
        char p[PATH_MAX_LEN];
        snprintf(p, sizeof(p), "%s/roms/%s", g_root, system_get(i)->id);
        mkdir_p(p);
    }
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
    mkdir_p(dir);
    path_stem(stem, sizeof(stem), rom_path);
    snprintf(dst, cap, "%s/%s%s", dir, stem, suffix ? suffix : "");
}
