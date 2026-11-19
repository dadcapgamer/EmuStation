/* theme.h - colour tokens. Built-in themes live in theme.c; users can add
 * <root>/themes/<Name>/theme.ini (any token below, as #RRGGBB or #RRGGBBAA) + optional bg.png. */
#pragma once
#include "gfx.h"

typedef struct Theme {
    char name[32];
    Color bg_top, bg_bottom;     /* backdrop gradient */
    Color surface, surface_hi;   /* cards, rows / focused row */
    Color stroke;                /* hairlines */
    Color text, text_dim, text_faint;
    Color accent, on_accent;     /* focus colour and text on it */
    Color shadow;
    Color glyph_bg, glyph_fg;    /* button hint discs */
    float system_tint;           /* 0..1: how much the focused system colours the backdrop */
    bool light;
    SDL_Texture *bg_image;
} Theme;

void theme_init(void);           /* discovers themes, registers names with settings */
void theme_shutdown(void);
void theme_apply(const char *name);
const Theme *theme(void);
int theme_count(void);
const char *theme_name(int i);
