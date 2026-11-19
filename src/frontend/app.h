/* app.h - frontend state shared by the screens.
 *
 *   Home (tabs, L/R):  Library | Systems | Favorites | Settings
 *   Games:             one system's game list, opened from Systems
 *   Sheets:            game options, system settings, start-over confirm */
#pragma once
#include "../common/library.h"
#include "../common/systems.h"
#include "../platform/platform.h"
#include "../ui/ui.h"

#define CRESCENT_VERSION "0.2.0"
#define SYS_FAVORITES (-2)
#define SYS_IS_COLLECTION(s) ((s) <= SYS_FAVORITES)
#define MAX_SYSTEMS 40
#define MAX_RECENT 8

typedef enum { SCR_HOME, SCR_GAMES } ScreenId;
typedef enum { TAB_LIBRARY, TAB_SYSTEMS, TAB_FAVORITES, TAB_SETTINGS, TAB_COUNT } Tab;
typedef enum { SHEET_NONE, SHEET_GAME, SHEET_SYSTEM, SHEET_CONFIRM } SheetKind;

typedef struct App {
    Platform plat;
    InputState in;
    Nav nav;
    float dt, time;
    bool quit;

    ScreenId screen;
    int tab;
    float fade, slide;

    /* library */
    Game recent[MAX_RECENT];
    int recent_count;
    int lib_zone;          /* 0 hero, 1 shelf */
    int shelf_sel;
    float shelf_anim;

    /* systems */
    int systems[MAX_SYSTEMS];
    int sys_count, sys_sel;
    float sys_anim, sys_scroll;

    /* game list (Favorites tab and the Games screen) */
    int cur_sys;
    GameList games;
    int game_sel;
    float game_scroll, game_sel_y;
    char jump_letter[4];
    float jump_t;

    /* sheets */
    SheetKind sheet_kind;
    Menu sheet;
    Game sheet_game;
    int sheet_system;
    int confirm_sel;       /* 0 Cancel, 1 Start over */

    /* settings tab */
    Menu settings;
} App;

/* main.c */
void app_goto(App *a, ScreenId s, int direction);
void app_launch(App *a, const Game *g, bool resume);
void app_save_session(App *a);
bool app_has_auto_state(const Game *g);
int64_t app_auto_state_time(const Game *g);
void app_cover(const Game *g, float x, float y, float w, float h, float r, bool with_title);

/* screen_home.c: tab shell, Library, Systems */
void home_enter(App *a);
void home_update(App *a);
void home_draw(App *a);

/* screen_games.c: game list body, Games screen, sheets */
void games_enter(App *a, int sys);
void games_update(App *a);
void games_draw(App *a);
void games_body_update(App *a);
void games_body_draw(App *a, float top, bool show_back);
void sheet_open_game(App *a, const Game *g);
void sheet_open_system(App *a, int sys);
bool sheets_update(App *a);     /* true when a sheet consumed input */
void sheets_draw(App *a);

/* screen_settings.c */
void settings_enter(App *a);
void settings_update(App *a);
void settings_draw(App *a, float top);
