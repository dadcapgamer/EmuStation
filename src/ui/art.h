/* art.h - asynchronous box-art cache. A worker thread finds and decodes images so scrolling
 * never stalls on the memory card; the main thread uploads at most a couple per frame.
 *
 * Lookup order for a ROM "Foo (USA).gba" in system "gba":
 *   media/gba/Foo (USA).png, .jpg, media/gba/Named_Boxarts/Foo (USA).png, media/gba/Foo.png  */
#pragma once
#include <SDL.h>

void art_init(void);
void art_shutdown(void);
void art_update(void);   /* call once per frame on the main thread */
/* Returns the texture if loaded; NULL while loading or when no art exists.
 * *missing is set once the lookup has finished without finding anything. */
SDL_Texture *art_get(const char *system_id, const char *rom_path, const char *title, int *w, int *h, int *missing);
