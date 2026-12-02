/* menu.h - option lists built from data: the Settings tab, the system sheet and the game sheet's
 * rows. A Menu is a flat list of items; headers split it into Astro groups (one card each).
 *
 * Buttons and touch give the same actions: up / down move, confirm or right on a cycler steps it
 * forward, left steps it back, confirm activates, back closes. Tapping a row selects it and does
 * what confirm would. */
#pragma once
#include "astro/astro.h"

#define MENU_MAX 40

typedef struct MenuItem {
    char label[64];
    char value[64];
    int id;
    AsIcon icon;
    bool cycler;     /* value changes with left / right */
    bool toggle;     /* on / off switch */
    bool on;
    bool chevron;    /* opens something */
    bool danger;
    bool disabled;
    bool header;     /* section title, not selectable */
} MenuItem;

typedef enum { MENU_NONE, MENU_ACTIVATE, MENU_LEFT, MENU_RIGHT, MENU_CLOSE } MenuAction;

typedef struct Menu {
    char title[80];
    char subtitle[120];
    MenuItem items[MENU_MAX];
    int count, sel;
    float scroll;    /* px, target for the scroll region */
    int shown;       /* sel + 1 last scrolled into view (0 = not yet) */
    bool active;     /* has focus */
} Menu;

void      menu_reset(Menu *m, const char *title, const char *subtitle);  /* keeps sel and scroll */
MenuItem *menu_add(Menu *m, int id, const char *label, const char *value);
MenuItem *menu_add_header(Menu *m, const char *label);
const MenuItem *menu_current(const Menu *m);

AsRowSpec menu_spec(const MenuItem *it);   /* the Astro row for an item */
/* Buttons. Writes the current item's id. */
MenuAction menu_input(Menu *m, int *id);
/* Draws the rows in r (scrolling, clipped) and returns what touch did this frame. */
MenuAction menu_rows(Menu *m, AsId id, AsRect r, int *item_id);
/* Height the rows need, for sizing sheets. */
float menu_rows_h(const Menu *m);
