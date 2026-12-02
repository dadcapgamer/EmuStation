/* systems.h - the data-driven registry of consoles and the libretro cores that run them.
 * Adding a console = one row in systems.c + one core entry in cores/cores.cmake. */
#pragma once
#include <stdint.h>

#define MAX_CORES_PER_SYSTEM 3

typedef struct CoreInfo {
    const char *id;        /* runner binary name: app0:<id>_libretro.self */
    const char *name;      /* shown in UI */
} CoreInfo;

typedef struct SystemInfo {
    const char *id;            /* folder name: roms/<id>, saves/<id> ... */
    const char *name;          /* "Game Boy Advance" */
    const char *short_name;    /* "GBA" - monogram on the card */
    const char *maker;
    int year;
    const char *extensions;    /* ";"-separated, lower-case, with dot */
    uint32_t color;            /* 0xRRGGBB accent */
    uint32_t color2;           /* gradient end */
    float default_aspect;      /* display aspect for "Core" mode when core reports none */
    CoreInfo cores[MAX_CORES_PER_SYSTEM];
} SystemInfo;

int system_count(void);
const SystemInfo *system_get(int index);
const SystemInfo *system_find(const char *id);
int system_index(const char *id);
const CoreInfo *system_core(const SystemInfo *sys, const char *core_id); /* NULL id -> default */
int system_core_count(const SystemInfo *sys);
int system_matches_ext(const SystemInfo *sys, const char *filename);
