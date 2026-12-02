/* game_art.h - the art shown for a game, shared by the frontend (covers.c) and the runner's
 * loading card, so both draw exactly the same picture.
 *
 * Box art lookup for "Foo (USA).gba" on gba:
 *   media/gba/Foo (USA).png, .jpg, media/gba/Named_Boxarts/Foo (USA).png, media/gba/<title>.png
 * A game without art gets its system's cover: the system's two colours lit from the top-left
 * with its monochrome logo in white. Corners are baked round (radius = 10% of the short side). */
#pragma once
#include "astro/astro.h"
#include "../common/systems.h"
#include <stdbool.h>

#define GAME_ART_RADIUS_K 0.1f
#define GAME_ART_MAX_SIDE 512

/* Path of the game's box art, if there is one. */
bool game_art_find(const char *system_id, const char *rom_path, const char *title, char *out, int cap);
/* Decoded box art with round corners (RGBA, caller frees), or NULL. Reads the memory card. */
uint8_t *game_art_load(const char *system_id, const char *rom_path, const char *title, int *w, int *h);
/* The generated system cover. logo may be NULL (white-on-transparent RGBA, lw x lh). */
AsImage *game_art_system_cover(const SystemInfo *s, const uint8_t *logo, int lw, int lh);
