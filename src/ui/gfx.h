/* gfx.h - immediate-mode drawing on top of SDL_Renderer.
 * Everything is built from SDL_RenderGeometry triangles (supported by SDL's Vita GXM backend),
 * so rounded cards, gradients and soft shadows cost a single draw call each. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <SDL.h>
#include "../platform/platform.h"

typedef struct Color { uint8_t r, g, b, a; } Color;

static inline Color rgb(uint32_t hex) { Color c = { (uint8_t)(hex >> 16), (uint8_t)(hex >> 8), (uint8_t)hex, 255 }; return c; }
static inline Color rgba(uint32_t hex, uint8_t a) { Color c = rgb(hex); c.a = a; return c; }
Color col_alpha(Color c, float a);          /* multiplies alpha */
Color col_mix(Color a, Color b, float t);
Color col_lighten(Color c, float t);        /* towards white */
Color col_darken(Color c, float t);         /* towards black */

typedef enum { FW_REGULAR, FW_SEMIBOLD, FW_BOLD, FW_COUNT } FontWeight;
typedef enum { AL_LEFT, AL_CENTER, AL_RIGHT } Align;

bool gfx_init(SDL_Renderer *r);
void gfx_shutdown(void);
void gfx_begin_frame(void);
SDL_Renderer *gfx_renderer(void);

void gfx_clear(Color c);
void gfx_rect(float x, float y, float w, float h, Color c);
void gfx_rrect(float x, float y, float w, float h, float r, Color c);
/* Corner colours top-left, top-right, bottom-left, bottom-right. */
void gfx_rrect_grad(float x, float y, float w, float h, float r, Color tl, Color tr, Color bl, Color br);
void gfx_rrect_stroke(float x, float y, float w, float h, float r, float t, Color c);
void gfx_shadow(float x, float y, float w, float h, float r, float blur, Color c);
void gfx_circle(float cx, float cy, float r, Color c);
void gfx_ring(float cx, float cy, float r, float t, Color c);
void gfx_line(float x0, float y0, float x1, float y1, float t, Color c);
void gfx_triangle(float x0, float y0, float x1, float y1, float x2, float y2, Color c);

/* Text. Returns drawn width. y is the top of the line box. */
float gfx_text(const char *s, float x, float y, int size, FontWeight w, Color c, Align al);
/* Truncates with an ellipsis to max_w. */
float gfx_text_fit(const char *s, float x, float y, float max_w, int size, FontWeight w, Color c, Align al);
float gfx_text_width(const char *s, int size, FontWeight w);
int   gfx_line_height(int size, FontWeight w);
/* Word-wrapped paragraph; returns height used. */
float gfx_text_wrap(const char *s, float x, float y, float max_w, int size, FontWeight w, Color c, float line_gap);

/* Textures */
SDL_Texture *gfx_texture_from_rgba(const uint8_t *px, int w, int h);
SDL_Texture *gfx_load_image(const char *path, int *w, int *h);
void gfx_image(SDL_Texture *t, float x, float y, float w, float h, float alpha);
void gfx_image_rounded(SDL_Texture *t, float x, float y, float w, float h, float r, float alpha);
/* Fits an image inside a box keeping its aspect; writes the used rect. */
void gfx_fit(int iw, int ih, float bx, float by, float bw, float bh, float *x, float *y, float *w, float *h);

void gfx_clip(float x, float y, float w, float h);
void gfx_unclip(void);

/* PlayStation face/shoulder button glyph centred on (cx, cy). */
void gfx_button_glyph(Button b, float cx, float cy, float size, Color bg, Color fg);
/* When on, face-button symbols use fg instead of the PlayStation colours (for glyphs inside buttons). */
void gfx_glyph_mono(bool on);

/* Animation helpers */
float anim_smooth(float cur, float target, float speed, float dt);
float ease_out_cubic(float t);
float ease_in_out(float t);
