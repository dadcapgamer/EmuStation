#include "library.h"
#include "launch.h"
#include "paths.h"
#include "settings.h"
#include "systems.h"
#include "util.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Ini g_meta;
static char g_meta_path[PATH_MAX_LEN];
static int g_counts[64];
static bool g_counts_valid[64];

void library_init(void) {
    ini_init(&g_meta);
    paths_data(g_meta_path, sizeof(g_meta_path), "library.ini");
    ini_load(&g_meta, g_meta_path);
}

void library_reload_meta(void) {
    ini_free(&g_meta);
    ini_init(&g_meta);
    ini_load(&g_meta, g_meta_path);
}

void library_shutdown(void) {
    library_save();
    ini_free(&g_meta);
}

void library_save(void) {
    if (g_meta.dirty) ini_save(&g_meta, g_meta_path);
}

void library_invalidate(void) { memset(g_counts_valid, 0, sizeof(g_counts_valid)); }

void gamelist_free(GameList *l) { free(l->items); memset(l, 0, sizeof(*l)); }

void gamelist_push(GameList *l, const Game *g) {
    if (l->count == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 128;
        l->items = realloc(l->items, sizeof(Game) * l->cap);
    }
    l->items[l->count++] = *g;
}

/* meta keys: "fav.<sys>/<file>", "time.<sys>/<file>", "last.<sys>/<file>" */
static void meta_key(char *dst, int cap, const char *kind, int system, const char *rom_path) {
    char file[256];
    str_copy(file, sizeof(file), path_filename(rom_path));
    for (char *p = file; *p; p++) if (*p == '=' || *p == '[' || *p == ']') *p = '_';
    snprintf(dst, cap, "%s.%s/%s", kind, system_get(system)->id, file);
}

static void split_title(const char *stem, char *title, int tcap, char *tags, int gcap) {
    /* "Name (USA) (Rev 1) [!]" -> title "Name", tags "USA, Rev 1" */
    tags[0] = 0;
    const char *cut = NULL;
    for (const char *p = stem; *p; p++)
        if ((*p == '(' || *p == '[') && p > stem && p[-1] == ' ') { cut = p; break; }
    if (!cut) { str_copy(title, tcap, stem); return; }
    int n = (int)(cut - stem);
    while (n > 0 && stem[n - 1] == ' ') n--;
    snprintf(title, tcap, "%.*s", n, stem);
    for (const char *p = cut; *p;) {
        if (*p == '(') {
            const char *e = strchr(p, ')');
            if (!e) break;
            char part[48];
            snprintf(part, sizeof(part), "%.*s", (int)(e - p - 1), p + 1);
            if (*tags) str_append(tags, gcap, ", ");
            str_append(tags, gcap, part);
            p = e + 1;
        } else p++;
    }
    /* No-Intro "Legend of Zelda, The" -> "The Legend of Zelda" */
    char *comma = strstr(title, ", The");
    if (comma && comma[5] == 0) {
        char tmp[160];
        *comma = 0;
        snprintf(tmp, sizeof(tmp), "The %s", title);
        str_copy(title, tcap, tmp);
    }
}

#define ROM_ROOT_KEY "library.rom_root"
static char g_rom_root[PATH_MAX_LEN];
static bool g_rom_root_missing;

void library_default_rom_root(char *dst, int cap) { paths_data(dst, cap, "roms"); }

const char *library_rom_root_saved(void) {
    const char *v = ini_get(settings_ini(), ROM_ROOT_KEY, NULL);
    return v && *v ? v : NULL;
}

/* opendir, not stat: stat fails on a bare device root ("uma0:") on the Vita */
static bool folder_ok(const char *dir) {
    DIR *d = opendir(dir);
    if (d) closedir(d);
    return d != NULL;
}

static void resolve_rom_root(void) {
    const char *saved = library_rom_root_saved();
    g_rom_root_missing = saved && !folder_ok(saved);
    if (saved && !g_rom_root_missing) str_copy(g_rom_root, sizeof(g_rom_root), saved);
    else library_default_rom_root(g_rom_root, sizeof(g_rom_root));
    if (g_rom_root_missing) LOG("rom folder %s not found, using %s", saved, g_rom_root);
}

const char *library_rom_root(void) {
    if (!g_rom_root[0]) resolve_rom_root();
    return g_rom_root;
}

bool library_rom_root_missing(void) {
    library_rom_root();
    return g_rom_root_missing;
}

void library_set_rom_root(const char *dir) {
    char def[PATH_MAX_LEN];
    library_default_rom_root(def, sizeof(def));
    if (dir && *dir && str_cmp_ci(dir, def)) ini_set(settings_ini(), ROM_ROOT_KEY, dir);
    else ini_remove(settings_ini(), ROM_ROOT_KEY);   /* choosing the default folder is a reset */
    settings_save();
    resolve_rom_root();
    library_invalidate();
    LOG("rom folder: %s", g_rom_root);
}

int library_system_folders_in(const char *dir) {
    int n = 0;
    for (int i = 0; i < system_count(); i++) {
        char p[PATH_MAX_LEN];
        path_join(p, sizeof(p), dir, system_get(i)->id);
        n += dir_exists(p) ? 1 : 0;
    }
    return n;
}

/* Adds dir to the ";" list unless it's already there (a chosen ROM folder of ux0:roms would
 * otherwise list every game twice). */
static void add_dir(char *dst, int cap, const char *dir) {
    char tmp[1024];
    str_copy(tmp, sizeof(tmp), dst);
    for (char *t = strtok(tmp, ";"); t; t = strtok(NULL, ";")) if (!str_cmp_ci(t, dir)) return;
    if (*dst) str_append(dst, cap, ";");
    str_append(dst, cap, dir);
}

void library_rom_dirs(int system, char *dst, int cap) {
    const SystemInfo *s = system_get(system);
    char key[96], dir[PATH_MAX_LEN];
    snprintf(key, sizeof(key), "system.%s.rom_dirs", s->id);
    const char *custom = ini_get(settings_ini(), key, NULL);
    dst[0] = 0;
    path_join(dir, sizeof(dir), library_rom_root(), s->id);
    add_dir(dst, cap, dir);
#ifdef __vita__
    /* Also pick up the folder layout other Vita emulators use. */
    snprintf(dir, sizeof(dir), "ux0:roms/%s", s->id);            add_dir(dst, cap, dir);
    snprintf(dir, sizeof(dir), "ux0:data/EMU4VITA/roms/%s", s->id); add_dir(dst, cap, dir);
#endif
    if (custom && *custom) { str_append(dst, cap, ";"); str_append(dst, cap, custom); }
}

static void scan_dir(int system, const char *dir, GameList *out, int depth) {
    DIR *d = opendir(dir);
    if (!d) return;
    const SystemInfo *s = system_get(system);
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char full[PATH_MAX_LEN];
        path_join(full, sizeof(full), dir, e->d_name);
        if (dir_exists(full)) {
            if (depth < 2) scan_dir(system, full, out, depth + 1);
            continue;
        }
        if (!system_matches_ext(s, e->d_name)) continue;
        Game g;
        memset(&g, 0, sizeof(g));
        str_copy(g.path, sizeof(g.path), full);
        char stem[256];
        path_stem(stem, sizeof(stem), e->d_name);
        split_title(stem, g.title, sizeof(g.title), g.tags, sizeof(g.tags));
        g.system = system;
        char k[400];
        meta_key(k, sizeof(k), "fav", system, full);  g.favorite = ini_get_bool(&g_meta, k, false);
        meta_key(k, sizeof(k), "time", system, full); g.playtime = (uint32_t)ini_get_int(&g_meta, k, 0);
        meta_key(k, sizeof(k), "last", system, full);
        const char *lp = ini_get(&g_meta, k, NULL);
        g.last_played = lp ? strtoll(lp, NULL, 10) : 0;
        gamelist_push(out, &g);
    }
    closedir(d);
}

void library_scan_system(int system, GameList *out) {
    out->count = 0;
    char dirs[1024];
    library_rom_dirs(system, dirs, sizeof(dirs));
    for (char *tok = strtok(dirs, ";"); tok; tok = strtok(NULL, ";"))
        scan_dir(system, tok, out, 0);
    if (system < (int)ARRAY_LEN(g_counts)) {
        g_counts[system] = out->count;
        g_counts_valid[system] = true;
    }
}

int library_count(int system) {
    if (system < (int)ARRAY_LEN(g_counts) && g_counts_valid[system]) return g_counts[system];
    GameList tmp = {0};
    library_scan_system(system, &tmp);
    gamelist_free(&tmp);
    return g_counts[system];
}

static int cmp_name(const void *a, const void *b) {
    const Game *x = a, *y = b;
    int c = str_cmp_ci(x->title, y->title);
    return c ? c : str_cmp_ci(x->tags, y->tags);
}
static int cmp_recent(const void *a, const void *b) {
    const Game *x = a, *y = b;
    if (x->last_played != y->last_played) return x->last_played < y->last_played ? 1 : -1;
    return cmp_name(a, b);
}
static int cmp_time(const void *a, const void *b) {
    const Game *x = a, *y = b;
    if (x->playtime != y->playtime) return x->playtime < y->playtime ? 1 : -1;
    return cmp_name(a, b);
}

void library_sort(GameList *l, int mode) {
    qsort(l->items, l->count, sizeof(Game), mode == 1 ? cmp_recent : mode == 2 ? cmp_time : cmp_name);
}

int library_recent(Game *out, int max) {
    GameList all = {0}, tmp = {0};
    for (int s = 0; s < system_count(); s++) {
        library_scan_system(s, &tmp);
        for (int i = 0; i < tmp.count; i++)
            if (tmp.items[i].last_played) gamelist_push(&all, &tmp.items[i]);
    }
    library_sort(&all, 1);
    int n = MIN(all.count, max);
    memcpy(out, all.items, sizeof(Game) * n);
    gamelist_free(&all);
    gamelist_free(&tmp);
    return n;
}

void library_all(GameList *out) {
    GameList tmp = {0};
    out->count = 0;
    for (int s = 0; s < system_count(); s++) {
        if (!settings_system_playable(system_get(s)->id)) continue;
        library_scan_system(s, &tmp);
        for (int i = 0; i < tmp.count; i++) gamelist_push(out, &tmp.items[i]);
    }
    gamelist_free(&tmp);
    library_sort(out, 0);
}

void library_recent_list(GameList *out, int max) {
    GameList tmp = {0};
    out->count = 0;
    for (int s = 0; s < system_count(); s++) {
        library_scan_system(s, &tmp);
        for (int i = 0; i < tmp.count; i++)
            if (tmp.items[i].last_played) gamelist_push(out, &tmp.items[i]);
    }
    gamelist_free(&tmp);
    library_sort(out, 1);
    if (out->count > max) out->count = max;
}

void library_favorites(GameList *out) {
    GameList tmp = {0};
    out->count = 0;
    for (int s = 0; s < system_count(); s++) {
        library_scan_system(s, &tmp);
        for (int i = 0; i < tmp.count; i++)
            if (tmp.items[i].favorite) gamelist_push(out, &tmp.items[i]);
    }
    gamelist_free(&tmp);
    library_sort(out, 0);
}

void library_set_favorite(Game *g, bool fav) {
    char k[400];
    meta_key(k, sizeof(k), "fav", g->system, g->path);
    if (fav) ini_set(&g_meta, k, "1"); else ini_remove(&g_meta, k);
    g->favorite = fav;
    library_save();
}

/* ---- per-game emulator ("core.<system>/<file> = <core id>" in library.ini) ---- */
const char *library_game_core(int system, const char *rom_path) {
    char k[400];
    meta_key(k, sizeof(k), "core", system, rom_path);
    return ini_get(&g_meta, k, NULL);
}

void library_set_game_core(int system, const char *rom_path, const char *core_id) {
    char k[400];
    meta_key(k, sizeof(k), "core", system, rom_path);
    if (core_id && *core_id) ini_set(&g_meta, k, core_id); else ini_remove(&g_meta, k);
    library_save();
}

const char *library_core_for(int system, const char *rom_path) {
    const char *c = library_game_core(system, rom_path);
    if (c && launch_core_available(c)) return c;   /* this game's own choice, if it still ships */
    return settings_core_for(system_get(system)->id);
}

void library_add_playtime(int system, const char *rom_path, uint32_t seconds) {
    char k[400], v[32];
    meta_key(k, sizeof(k), "time", system, rom_path);
    ini_set_int(&g_meta, k, ini_get_int(&g_meta, k, 0) + (int)seconds);
    meta_key(k, sizeof(k), "last", system, rom_path);
    snprintf(v, sizeof(v), "%lld", (long long)time_now_epoch());
    ini_set(&g_meta, k, v);
    library_save();
}

void format_playtime(uint32_t s, char *dst, int cap) {
    if (s < 60) snprintf(dst, cap, s ? "Under a minute" : "Never played");
    else if (s < 3600) snprintf(dst, cap, "%u min", s / 60);
    else snprintf(dst, cap, "%u h %02u min", s / 3600, (s / 60) % 60);
}

void format_ago(int64_t t, char *dst, int cap) {
    if (!t) { str_copy(dst, cap, "Never"); return; }
    int64_t d = time_now_epoch() - t;
    if (d < 120) str_copy(dst, cap, "Just now");
    else if (d < 3600) snprintf(dst, cap, "%d minutes ago", (int)(d / 60));
    else if (d < 7200) str_copy(dst, cap, "An hour ago");
    else if (d < 86400) snprintf(dst, cap, "%d hours ago", (int)(d / 3600));
    else if (d < 86400 * 2) str_copy(dst, cap, "Yesterday");
    else snprintf(dst, cap, "%d days ago", (int)(d / 86400));
}

void format_ago_short(int64_t t, char *dst, int cap) {
    if (!t) { str_copy(dst, cap, "Never"); return; }
    int64_t d = time_now_epoch() - t;
    if (d < 3600) str_copy(dst, cap, "Today");
    else if (d < 86400) snprintf(dst, cap, "%d h ago", (int)(d / 3600));
    else if (d < 86400 * 2) str_copy(dst, cap, "Yesterday");
    else if (d < 86400 * 60) snprintf(dst, cap, "%d d ago", (int)(d / 86400));
    else snprintf(dst, cap, "%d mo ago", (int)(d / (86400 * 30)));
}
