/* ds.h - Crescent design system (v3, "Moonlight"): tokens + primitive components.
 *
 * Clean, modern console UI: Inter throughout, pill controls, soft cards, monochrome system logos.
 * Every component uses untextured geometry, text and plain texture copies only (the paths
 * verified on the Vita's GXM backend), sized for a 960x544 screen driven by a D-pad.
 *
 * Rules (see docs/DESIGN.md):
 *   - Focus is the brightest thing on screen: a 3 px ring in the text colour plus a small lift.
 *     "Selected" (current tab, active filter) is an accent underline, never a solid fill.
 *   - One accent per mode: moonlight gold (Night, OLED), forest green (Day).
 *   - System colours and logos identify content (tiles, covers); they never colour controls.
 */
#pragma once
#include "gfx.h"
#include "icons.h"

/* ---------- colour ---------- */
typedef enum { DS_DARK, DS_LIGHT, DS_OLED } DsMode;   /* Night, Day, OLED (Night on true black) */

typedef struct DsColors {
    Color bg, surface, surface2, surface3;
    Color separator, stroke;
    Color text, text2, text3;     /* text3: meta only */
    Color accent, on_accent, accent_soft;
    Color success, warning, danger;
    Color scrim, shadow;
    Color focus;
} DsColors;

void ds_set_mode(DsMode m);
DsMode ds_mode(void);
const DsColors *ds(void);

/* ---------- type (Inter) ---------- */
typedef enum {
    TS_LARGE_TITLE,  /* 34 bold      - screen titles */
    TS_TITLE,        /* 24 bold      - game titles in heroes and sheets, sheet titles */
    TS_TITLE2,       /* 20 semibold  - section titles, empty-state titles */
    TS_HEADLINE,     /* 17 semibold  - button labels, tabs, fact values */
    TS_BODY,         /* 17 regular   - row labels */
    TS_CALLOUT,      /* 15 regular   - descriptions */
    TS_SUBHEAD,      /* 15 semibold  - small labels, section headers, toasts */
    TS_FOOTNOTE,     /* 13 regular   - meta, hints */
    TS_CAPTION,      /* 12 semibold  - badges */
    TS_COUNT
} TextStyle;

int   ds_size(TextStyle s);
float ds_text(TextStyle s, const char *str, float x, float y, Color c, Align al);
float ds_text_fit(TextStyle s, const char *str, float x, float y, float max_w, Color c, Align al);
float ds_text_w(TextStyle s, const char *str);
float ds_line_h(TextStyle s);
float ds_wrap(TextStyle s, const char *str, float x, float y, float max_w, Color c, Align al);
/* Paragraph with **emphasis** spans in `strong`. Alpha-0 colours measure only. Returns height. */
float ds_rich(TextStyle s, const char *str, float x, float y, float max_w, Color normal, Color strong);

/* ---------- metrics ---------- */
enum { SP_1 = 4, SP_2 = 8, SP_3 = 12, SP_4 = 16, SP_5 = 20, SP_6 = 24, SP_8 = 32, SP_10 = 40 };
enum { R_SM = 10, R_MD = 14, R_LG = 18, R_XL = 26 };
#define DS_MARGIN 40.0f
#define DS_ROW_H 52.0f
#define DS_BTN_L 48.0f
#define DS_BTN_M 40.0f
#define DS_BTN_S 32.0f

/* ---------- system logos (assets/logos/<id>.png, white on transparent) ---------- */
/* Draws the logo fitted inside the box, tinted. Returns false if the logo is missing. */
bool  ds_logo(const char *system_id, float x, float y, float w, float h, Color tint, Align al);
void  ds_logos_free(void);

/* ---------- components ---------- */
typedef enum { DS_DEFAULT, DS_FOCUSED, DS_DISABLED } DsState;
typedef enum { DSB_PRIMARY, DSB_SECONDARY, DSB_DESTRUCTIVE, DSB_GHOST } DsButton;

void  ds_focus_ring(float x, float y, float w, float h, float r);
float ds_button(float x, float y, float w, float h, DsButton kind, DsState st, const char *label, IconFn icon, Button glyph);
void  ds_icon_button(float cx, float cy, float d, IconFn icon, DsState st);
float ds_chip(float x, float y, const char *label, bool selected, DsState st);
void  ds_toggle(float x, float y, bool on, DsState st);              /* 50 x 30 */
void  ds_badge(float x, float y, const char *text, Color bg, Color fg); /* centre */
/* Footer hints, right-to-left. Two-button hints ("L R") pass b2. */
void  ds_hint(float *x_right, float y, Button b, Button b2, const char *label);
/* Top tabs with L / R shoulder glyphs at the ends. */
void  ds_tabs(float x, float y, const char *const *labels, int n, int sel, bool focused);
void  ds_status(float right, float y);                            /* clock + battery */

void  ds_card(float x, float y, float w, float h, float r);
void  ds_section_header(float x, float y, const char *label);

typedef enum { ROW_CHEVRON, ROW_VALUE, ROW_TOGGLE, ROW_NONE } RowAccessory;
typedef struct DsRow {
    IconFn icon;
    const char *label;
    const char *value;
    RowAccessory acc;
    bool on;
    bool danger;
    bool disabled;
} DsRow;
float ds_group(float x, float y, float w, const DsRow *rows, int n, int focused);

void  ds_fact(float x, float y, float w, const char *label, const char *value, IconFn icon, Align al);
void  ds_info_strip(float x, float y, float w, float h, IconFn icon, const char *text, Color tint);

/* Placeholder cover: system gradient + monochrome logo (+ title when not shown beside it). */
void  ds_cover(const char *system_id, const char *title, float x, float y, float w, float h, float r);
/* System tile: card with a system-colour glow and the monochrome logo. focus 0..1. */
void  ds_tile(const char *system_id, const char *name, int count, float x, float y, float w, float h, float focus);

void  ds_sheet(float x, float y, float w, float h);
void  ds_scrim(float amount);
void  ds_page_dots(float cx, float y, int n, int cur);

void  ds_toast(float cx, float y, IconFn icon, Color tint, const char *text);
void  ds_empty(float cx, float y, float w, IconFn icon, const char *title, const char *line,
               const char *action, Button glyph);
void  ds_progress_dots(float cx, float y, int n, int active);
