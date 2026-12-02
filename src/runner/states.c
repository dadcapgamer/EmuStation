/* states.c - save states (slots 0-9 + auto) with PNG thumbnails, and battery-save handling. */
#include "runner.h"
#include "../common/paths.h"
#include "../common/util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* Our own private copy: Astro compiles its stb static, so it no longer exports stbi_write_png. */
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "stb_image_write.h"
#pragma GCC diagnostic pop

void state_path(Runner *r, int slot, char *dst, int cap, bool thumb) {
    char suffix[16];
    if (slot < 0) snprintf(suffix, sizeof(suffix), thumb ? ".auto.png" : ".auto");
    else snprintf(suffix, sizeof(suffix), thumb ? ".st%d.png" : ".st%d", slot);
    paths_for_game(dst, cap, "states", r->sys->id, r->rom, suffix);
}

bool state_exists(Runner *r, int slot) {
    char p[PATH_MAX_LEN];
    state_path(r, slot, p, sizeof(p), false);
    return file_exists(p);
}

int64_t state_time(Runner *r, int slot) {
    char p[PATH_MAX_LEN];
    state_path(r, slot, p, sizeof(p), false);
    struct stat st;
    return stat(p, &st) == 0 ? (int64_t)st.st_mtime : 0;
}

bool state_save(Runner *r, int slot) {
    size_t size = r->core.serialize_size();
    if (!size) return false;
    void *buf = malloc(size);
    if (!buf) return false;
    bool ok = r->core.serialize(buf, size);
    char p[PATH_MAX_LEN];
    state_path(r, slot, p, sizeof(p), false);
    if (ok) ok = file_write_all(p, buf, size);
    free(buf);
    if (ok) {
        int w, h;
        uint8_t *px = video_snapshot(r, &w, &h);
        if (px) {
            state_path(r, slot, p, sizeof(p), true);
            stbi_write_png(p, w, h, 4, px, w * 4);
            free(px);
        }
    }
    LOG("save state %d: %s", slot, ok ? "ok" : "failed");
    return ok;
}

bool state_load(Runner *r, int slot) {
    char p[PATH_MAX_LEN];
    state_path(r, slot, p, sizeof(p), false);
    size_t size = 0;
    void *buf = file_read_all(p, &size);
    if (!buf) return false;
    bool ok = r->core.unserialize(buf, size);
    free(buf);
    LOG("load state %d: %s", slot, ok ? "ok" : "failed");
    return ok;
}

static void sram_path(Runner *r, char *dst, int cap) {
    paths_for_game(dst, cap, "saves", r->sys->id, r->rom, ".srm");
}

void sram_load(Runner *r) {
    void *mem = r->core.get_memory_data(RETRO_MEMORY_SAVE_RAM);
    size_t size = r->core.get_memory_size(RETRO_MEMORY_SAVE_RAM);
    if (!mem || !size) return;
    char p[PATH_MAX_LEN];
    sram_path(r, p, sizeof(p));
    size_t got = 0;
    void *buf = file_read_all(p, &got);
    if (buf) {
        memcpy(mem, buf, MIN(got, size));
        free(buf);
    }
    r->sram_hash = fnv1a(mem, size);
}

void sram_save(Runner *r, bool force) {
    void *mem = r->core.get_memory_data(RETRO_MEMORY_SAVE_RAM);
    size_t size = r->core.get_memory_size(RETRO_MEMORY_SAVE_RAM);
    if (!mem || !size) return;
    uint32_t h = fnv1a(mem, size);
    if (!force && h == r->sram_hash) return;
    char p[PATH_MAX_LEN];
    sram_path(r, p, sizeof(p));
    if (file_write_all(p, mem, size)) r->sram_hash = h;
}
