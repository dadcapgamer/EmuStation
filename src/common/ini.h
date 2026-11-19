/* ini.h - tiny key/value store persisted as an INI file.
 * Keys are flattened as "section.key". Values are strings; typed getters parse on demand. */
#pragma once
#include <stdbool.h>

typedef struct IniEntry { char *key; char *value; } IniEntry;

typedef struct Ini {
    IniEntry *items;
    int count, cap;
    bool dirty;
} Ini;

void ini_init(Ini *ini);
void ini_free(Ini *ini);
bool ini_load(Ini *ini, const char *path);   /* merges into existing entries */
bool ini_save(Ini *ini, const char *path);

const char *ini_get(const Ini *ini, const char *key, const char *def);
int  ini_get_int(const Ini *ini, const char *key, int def);
bool ini_get_bool(const Ini *ini, const char *key, bool def);
void ini_set(Ini *ini, const char *key, const char *value);
void ini_set_int(Ini *ini, const char *key, int v);
void ini_remove(Ini *ini, const char *key);
