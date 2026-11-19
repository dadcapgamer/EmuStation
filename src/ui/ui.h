/* ui.h - input navigation, toasts, hints and list menus shared by the frontend and the runner.
 * All drawing goes through the design system (ds.h). */
#pragma once
#include "gfx.h"
#include "ds.h"
#include "theme.h"
#include "icons.h"
#include "../common/systems.h"

/* ---- navigation with key repeat ---- */
typedef struct Nav {
    uint32_t pressed;     /* pressed this frame, including auto-repeats for directions/L/R */
    uint32_t held;
    Button ok, back;      /* resolved from the confirm-button setting */
    float repeat_t[BTN_COUNT];
    bool front_tapped;
    int tap_x, tap_y;
} Nav;
void nav_update(Nav *n, const InputState *in, float dt);
static inline bool nav_hit(const Nav *n, Button b) { return (n->pressed & BIT(b)) != 0; }
void nav_resolve_confirm(Nav *n);
bool ui_motion(void);   /* Settings > Interface > Motion */

/* ---- footer hints (right-aligned) ---- */
typedef struct Hint { Button b, b2; const char *label; } Hint;
void ui_hints(const Hint *hints, int count);
void ui_hints_enable(bool on);   /* off while a sheet covers the page */

/* ---- toasts ---- */
typedef enum { TOAST_INFO, TOAST_SUCCESS, TOAST_ERROR } ToastKind;
void ui_toast(const char *msg);
void ui_toast_kind(const char *msg, ToastKind kind);
void ui_toast_draw(float dt);

/* ---- list menus (sheets and the runner's quick menu) ---- */
#define MENU_MAX 32
typedef struct MenuItem {
    char label[64];
    char value[64];
    int id;
    IconFn icon;
    bool cycler;     /* value changes with left/right */
    bool toggle;     /* draw a toggle (value "On"/"Off") */
    bool on;
    bool chevron;    /* opens something */
    bool danger;
    bool disabled;
    bool header;     /* section label, not selectable */
} MenuItem;

typedef enum { MENU_NONE, MENU_ACTIVATE, MENU_LEFT, MENU_RIGHT, MENU_CLOSE } MenuAction;

typedef struct Menu {
    char title[80];
    char subtitle[120];
    MenuItem items[MENU_MAX];
    int count, sel;
    float scroll, open;  /* animated */
    bool active;
} Menu;

void menu_reset(Menu *m, const char *title, const char *subtitle);
MenuItem *menu_add(Menu *m, int id, const char *label, const char *value);
MenuItem *menu_find(Menu *m, int id);
MenuAction menu_update(Menu *m, const Nav *n, int *id_out);
/* Centred sheet over the current screen (scrim + title + grouped rows). */
void menu_draw_sheet(Menu *m, float dt);
/* Rows only, inside a given box (used by the quick menu and the settings tab). */
void menu_draw_rows(Menu *m, float x, float y, float w, float h, float dt);
