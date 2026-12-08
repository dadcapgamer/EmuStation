/* app.h - frontend state shared by the screens. Drawn with Astro (../astro).
 *
 *   Home (tabs, L/R):  Library | Systems | Favorites | Settings
 *   Games:             one system's game list, opened from Systems
 *   Sheets:            game options, system settings, start-over confirm
 *
 * Astro is immediate mode: each screen reads input and draws in one pass, and touch results come
 * back from the components it draws. While a sheet is open the screen beneath still draws but
 * takes no button input (`a->live` is false), and the sheet blocks touches to it. */
#pragma once
#include "astro/astro.h"
#include "../common/library.h"
#include "../common/systems.h"
#include "covers.h"
#include "../shared/menu.h"
#include "../shared/prefs.h"

#ifndef EMUSTATION_VERSION
#define EMUSTATION_VERSION "dev"   /* set by CMakeLists.txt (APP_VERSION) */
#endif
#define SYS_FAVORITES (-2)
#define MAX_SYSTEMS 40
#define MAX_RECENT 8

#define TH (as_theme())

typedef enum { SCR_HOME, SCR_GAMES, SCR_PICKER } ScreenId;
typedef enum { TAB_LIBRARY, TAB_SYSTEMS, TAB_FAVORITES, TAB_SETTINGS, TAB_COUNT } Tab;
typedef enum { SHEET_NONE, SHEET_GAME, SHEET_SYSTEM, SHEET_CONFIRM, SHEET_STATES } SheetKind;

/* A save state of the game in the game sheet: slot 1-9, or 0 (the backup Start over keeps). */
typedef struct SlotInfo { int slot; int64_t time; AsImage *thumb; bool tried; } SlotInfo;

typedef struct App {
    bool quit;
    bool live;             /* the screen takes button input (no sheet on top) */
    ScreenId screen;
    int tab;
    int tab_before_settings;   /* where Start returns to from the Settings tab */

    /* library */
    Game recent[MAX_RECENT];
    int recent_count;
    int lib_zone;          /* 0 hero buttons, 1 shelf */
    int lib_btn;           /* 0 Resume / Play, 1 Options */
    AsList shelf;          /* recent[1..] */

    /* systems */
    int systems[MAX_SYSTEMS];
    int sys_count;
    AsList sys;

    /* game list (Favorites tab and the Games screen) */
    int cur_sys;
    GameList games;
    AsList list;
    char jump_letter[8];   /* UTF-8: a letter, '#', or a CJK character */
    float jump_t;

    /* sheets */
    SheetKind sheet_kind;
    Menu sheet;            /* game sheet rows (after the button) or system sheet */
    int sheet_focus;       /* game sheet: 0 the button, 1.. rows */
    Game sheet_game;
    int sheet_system;
    AsDialog confirm;
    SlotInfo states[10];   /* the sheet game's save states, newest slot numbers first, backup last */
    int states_n;
    AsList states_list;

    Menu settings;
} App;

/* main.c */
void app_goto(App *a, ScreenId s);
void app_launch(App *a, const Game *g, bool resume);
void app_launch_slot(App *a, const Game *g, bool resume, int slot);   /* slot >= 0: start from that save state */
void app_save_session(App *a);
bool app_has_auto_state(const Game *g);
int64_t app_auto_state_time(const Game *g);
bool app_resumes(const Game *g);        /* has an auto state and resume-on-launch is on */
void app_hints(App *a, const AsHint *h, int n);   /* hint bar, only for the top layer */

/* screen_home.c: tab shell, Library, Systems */
void home_enter(App *a);
void home_frame(App *a);
void home_switch_tab(App *a, int tab);

/* screen_games.c: game list body, Games screen, sheets */
void games_enter(App *a, int sys);
void games_frame(App *a);
void games_body(App *a, AsRect body, bool in_tabs);
void sheet_open_game(App *a, const Game *g);
void sheet_open_system(App *a, int sys);
void sheets_input(App *a);              /* buttons, before the screen draws */
void sheets_draw(App *a);               /* draw + touch, after the screen */

/* screen_settings.c */
void settings_enter(App *a);
void settings_body(App *a, AsRect body);
void settings_focus(App *a, int item_id);

/* screen_picker.c: choose the ROM folder (Settings > ROM folder) */
void picker_enter(App *a);
void picker_frame(App *a);
