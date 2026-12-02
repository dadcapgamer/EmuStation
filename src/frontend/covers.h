/* covers.h - box art, system logos and the covers drawn when a game has no art.
 *
 * Box art is found and decoded on a worker thread so scrolling never stalls on the memory card;
 * the main thread uploads at most two images a frame. Lookup order for "Foo (USA).gba" on gba:
 *   media/gba/Foo (USA).png, .jpg, media/gba/Named_Boxarts/Foo (USA).png, media/gba/<title>.png
 *
 * A game without art gets its system's cover: the system's colours with its monochrome logo,
 * generated once per system as an image so Astro's covers and tiles animate it like real art. */
#pragma once
#include "astro/astro.h"
#include "../common/library.h"

void covers_init(void);
void covers_shutdown(void);
void covers_update(void);                  /* once per frame, main thread */

AsArt cover_art(const Game *g);            /* box art, or the system cover while it loads */
const AsImage *system_logo(int system);    /* white logo on transparent, NULL if missing */
const AsImage *system_cover(int system);   /* generated cover, never NULL after init */
AsColor system_color(int system);
