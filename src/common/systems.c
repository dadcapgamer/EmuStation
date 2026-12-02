#include "systems.h"
#include "util.h"

#include <string.h>

/* Core choices reflect what is known to run full speed on a stock Vita (444 MHz):
 *  - gpSP has an ARM dynarec and is the fastest GBA core on Vita; mGBA is more accurate.
 *  - snes9x2010 is the usual Vita SNES pick (snes9x2005 is faster, less accurate).
 *  - Genesis Plus GX covers SMS/GG/MD/SG-1000; PicoDrive (ARM asm) is the speed fallback. */
static const SystemInfo k_systems[] = {
    { "nes",  "Nintendo Entertainment System", "NES",  "Nintendo", 1983, ".nes;.fds;.unf;.unif",
      0xE04848, 0x8E1F2F, 4.0f / 3.0f, { { "fceumm", "FCEUmm" }, { "nestopia", "Nestopia UE" } } },
    { "snes", "Super Nintendo", "SNES", "Nintendo", 1990, ".sfc;.smc;.fig;.swc",
      0x7B61FF, 0x3A2A9E, 4.0f / 3.0f, { { "snes9x2005", "Snes9x 2005" }, { "snes9x2010", "Snes9x 2010" }, { "supafaust", "Supafaust" } } },
    { "gb",   "Game Boy", "GB", "Nintendo", 1989, ".gb",
      0x8BAC0F, 0x306230, 10.0f / 9.0f, { { "gambatte", "Gambatte" }, { "mgba", "mGBA" } } },
    { "gbc",  "Game Boy Color", "GBC", "Nintendo", 1998, ".gbc",
      0x2EC4B6, 0x1B6F8A, 10.0f / 9.0f, { { "gambatte", "Gambatte" }, { "mgba", "mGBA" } } },
    { "gba",  "Game Boy Advance", "GBA", "Nintendo", 2001, ".gba",
      0x5B5FEF, 0x2B2D8F, 3.0f / 2.0f, { { "gpsp", "gpSP" }, { "vba_next", "VBA Next" } } },
    { "sms",  "Master System", "SMS", "Sega", 1986, ".sms",
      0x3D7BFF, 0x1A3A8F, 4.0f / 3.0f, { { "genesis_plus_gx", "Genesis Plus GX" }, { "picodrive", "PicoDrive" } } },
    { "gg",   "Game Gear", "GG", "Sega", 1990, ".gg",
      0x4A4A5A, 0x1E1E28, 10.0f / 9.0f, { { "genesis_plus_gx", "Genesis Plus GX" }, { "picodrive", "PicoDrive" } } },
    { "md",   "Mega Drive / Genesis", "MD", "Sega", 1988, ".md;.gen;.smd;.bin",
      0x26262E, 0x0B0B10, 4.0f / 3.0f, { { "picodrive", "PicoDrive" }, { "genesis_plus_gx", "Genesis Plus GX" } } },
    { "pce",  "PC Engine / TurboGrafx-16", "PCE", "NEC", 1987, ".pce",
      0xF28C28, 0xA34A12, 4.0f / 3.0f, { { "mednafen_pce_fast", "Beetle PCE Fast" } } },
    { "ngp",  "Neo Geo Pocket Color", "NGP", "SNK", 1998, ".ngp;.ngc",
      0xC9A227, 0x6E5410, 20.0f / 19.0f, { { "race", "RACE" } } },
    { "ws",   "WonderSwan Color", "WS", "Bandai", 1999, ".ws;.wsc",
      0xE85D9A, 0x8A2457, 14.0f / 9.0f, { { "mednafen_wswan", "Beetle WonderSwan" } } },
    { "a26",  "Atari 2600", "2600", "Atari", 1977, ".a26",
      0xB5651D, 0x5C2E0A, 4.0f / 3.0f, { { "stella2014", "Stella 2014" } } },
};

int system_count(void) { return (int)ARRAY_LEN(k_systems); }

const SystemInfo *system_get(int i) {
    return (i >= 0 && i < system_count()) ? &k_systems[i] : NULL;
}

int system_index(const char *id) {
    for (int i = 0; i < system_count(); i++)
        if (!strcmp(k_systems[i].id, id)) return i;
    return -1;
}

const SystemInfo *system_find(const char *id) { return system_get(system_index(id)); }

int system_core_count(const SystemInfo *sys) {
    int n = 0;
    while (n < MAX_CORES_PER_SYSTEM && sys->cores[n].id) n++;
    return n;
}

const CoreInfo *system_core(const SystemInfo *sys, const char *core_id) {
    if (core_id)
        for (int i = 0; i < system_core_count(sys); i++)
            if (!strcmp(sys->cores[i].id, core_id)) return &sys->cores[i];
    return &sys->cores[0];
}

int system_matches_ext(const SystemInfo *sys, const char *filename) {
    const char *ext = path_ext(filename);
    if (!*ext) return 0;
    const char *p = sys->extensions;
    size_t el = strlen(ext);
    while (*p) {
        const char *semi = strchr(p, ';');
        size_t n = semi ? (size_t)(semi - p) : strlen(p);
        if (n == el) {
            char tmp[16];
            memcpy(tmp, p, MIN(n, sizeof(tmp) - 1));
            tmp[MIN(n, sizeof(tmp) - 1)] = 0;
            if (!str_cmp_ci(tmp, ext)) return 1;
        }
        if (!semi) break;
        p = semi + 1;
    }
    return 0;
}
