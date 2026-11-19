/* icons.h - vector icons drawn with gfx primitives, so they stay crisp at any size and ship
 * no artwork. s = icon size in pixels (the icon fits in an s x s box centred on cx, cy). */
#pragma once
#include "gfx.h"
#include "../common/systems.h"

typedef void (*IconFn)(float cx, float cy, float s, Color c);

/* Console silhouette for a system: portrait handheld, landscape handheld, pad or joystick. */
void icon_system(const SystemInfo *sys, float cx, float cy, float s, Color body, Color detail);

void icon_star(float cx, float cy, float s, Color c);
void icon_heart(float cx, float cy, float s, Color c);
void icon_clock(float cx, float cy, float s, Color c);
void icon_calendar(float cx, float cy, float s, Color c);
void icon_grid(float cx, float cy, float s, Color c);
void icon_bookmark(float cx, float cy, float s, Color c);
void icon_dots(float cx, float cy, float s, Color c);
void icon_chevron(float cx, float cy, float s, Color c, int dir); /* dir: 0 right, 1 left, 2 down */
void icon_play(float cx, float cy, float s, Color c);
void icon_gear(float cx, float cy, float s, Color c);
void icon_search(float cx, float cy, float s, Color c);
void icon_info(float cx, float cy, float s, Color c);
void icon_sparkle(float cx, float cy, float s, Color c);
void icon_volume(float cx, float cy, float s, Color c);
void icon_moon(float cx, float cy, float s, Color c);
void icon_gamepad(float cx, float cy, float s, Color c);
void icon_trophy(float cx, float cy, float s, Color c);
void icon_display(float cx, float cy, float s, Color c);
void icon_trash(float cx, float cy, float s, Color c);
/* outlined family (interface); filled icon_star / icon_heart are reserved for "on" state */
void icon_star_o(float cx, float cy, float s, Color c);
void icon_heart_o(float cx, float cy, float s, Color c);
void icon_ff(float cx, float cy, float s, Color c);
void icon_gauge(float cx, float cy, float s, Color c);
void icon_check(float cx, float cy, float s, Color c);
void icon_warning(float cx, float cy, float s, Color c);
void icon_folder(float cx, float cy, float s, Color c);
void icon_restart(float cx, float cy, float s, Color c);
