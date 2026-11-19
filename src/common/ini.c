#include "ini.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void ini_init(Ini *ini) { memset(ini, 0, sizeof(*ini)); }

void ini_free(Ini *ini) {
    for (int i = 0; i < ini->count; i++) { free(ini->items[i].key); free(ini->items[i].value); }
    free(ini->items);
    memset(ini, 0, sizeof(*ini));
}

static int ini_find(const Ini *ini, const char *key) {
    for (int i = 0; i < ini->count; i++)
        if (strcmp(ini->items[i].key, key) == 0) return i;
    return -1;
}

void ini_set(Ini *ini, const char *key, const char *value) {
    int i = ini_find(ini, key);
    if (i >= 0) {
        if (strcmp(ini->items[i].value, value) == 0) return;
        free(ini->items[i].value);
        ini->items[i].value = strdup(value);
    } else {
        if (ini->count == ini->cap) {
            ini->cap = ini->cap ? ini->cap * 2 : 64;
            ini->items = realloc(ini->items, sizeof(IniEntry) * ini->cap);
        }
        ini->items[ini->count].key = strdup(key);
        ini->items[ini->count].value = strdup(value);
        ini->count++;
    }
    ini->dirty = true;
}

void ini_set_int(Ini *ini, const char *key, int v) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%d", v);
    ini_set(ini, key, buf);
}

void ini_remove(Ini *ini, const char *key) {
    int i = ini_find(ini, key);
    if (i < 0) return;
    free(ini->items[i].key);
    free(ini->items[i].value);
    ini->items[i] = ini->items[--ini->count];
    ini->dirty = true;
}

const char *ini_get(const Ini *ini, const char *key, const char *def) {
    int i = ini_find(ini, key);
    return i >= 0 ? ini->items[i].value : def;
}

int ini_get_int(const Ini *ini, const char *key, int def) {
    const char *v = ini_get(ini, key, NULL);
    return v ? atoi(v) : def;
}

bool ini_get_bool(const Ini *ini, const char *key, bool def) {
    const char *v = ini_get(ini, key, NULL);
    if (!v) return def;
    return !strcmp(v, "1") || !str_cmp_ci(v, "true") || !str_cmp_ci(v, "on") || !str_cmp_ci(v, "yes");
}

bool ini_load(Ini *ini, const char *path) {
    char *text = file_read_all(path, NULL);
    if (!text) return false;
    char section[128] = "";
    for (char *line = strtok(text, "\r\n"); line; line = strtok(NULL, "\r\n")) {
        char *s = str_trim(line);
        if (!*s || *s == ';' || *s == '#') continue;
        if (*s == '[') {
            char *e = strchr(s, ']');
            if (e) { *e = 0; str_copy(section, sizeof(section), s + 1); }
            continue;
        }
        char *eq = strchr(s, '=');
        if (!eq) continue;
        *eq = 0;
        char *k = str_trim(s), *v = str_trim(eq + 1);
        size_t vl = strlen(v);
        if (vl >= 2 && v[0] == '"' && v[vl - 1] == '"') { v[vl - 1] = 0; v++; }
        char full[512];
        if (*section) snprintf(full, sizeof(full), "%s.%s", section, k);
        else str_copy(full, sizeof(full), k);
        ini_set(ini, full, v);
    }
    free(text);
    ini->dirty = false;
    return true;
}

static int cmp_entry(const void *a, const void *b) {
    return strcmp(((const IniEntry *)a)->key, ((const IniEntry *)b)->key);
}

bool ini_save(Ini *ini, const char *path) {
    qsort(ini->items, ini->count, sizeof(IniEntry), cmp_entry);
    size_t cap = 4096, len = 0;
    char *out = malloc(cap);
    char cur[128] = "\x01";
    for (int i = 0; i < ini->count; i++) {
        const char *key = ini->items[i].key;
        const char *dot = strchr(key, '.');
        char sec[128] = "";
        const char *k = key;
        if (dot) {
            size_t n = MIN((size_t)(dot - key), sizeof(sec) - 1);
            memcpy(sec, key, n); sec[n] = 0;
            k = dot + 1;
        }
        char line[1200];
        int n = 0;
        if (strcmp(sec, cur) != 0) {
            n += snprintf(line + n, sizeof(line) - n, "%s[%s]\n", len ? "\n" : "", sec);
            str_copy(cur, sizeof(cur), sec);
        }
        n += snprintf(line + n, sizeof(line) - n, "%s = \"%s\"\n", k, ini->items[i].value);
        if (n >= (int)sizeof(line)) n = sizeof(line) - 1;
        while (len + n + 1 > cap) { cap *= 2; out = realloc(out, cap); }
        memcpy(out + len, line, n);
        len += n;
    }
    bool ok = file_write_all(path, out, len);
    free(out);
    if (ok) ini->dirty = false;
    return ok;
}
