/* platform.h - the only API that differs between the Vita and desktop builds.
 * Rendering goes through SDL2 on both (GXM backend on Vita), so this layer covers input,
 * system info and power. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define SCREEN_W 960
#define SCREEN_H 544

typedef enum {
    BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT,
    BTN_CROSS, BTN_CIRCLE, BTN_SQUARE, BTN_TRIANGLE,
    BTN_L, BTN_R, BTN_SELECT, BTN_START,
    BTN_L2, BTN_R2, BTN_L3, BTN_R3,     /* PlayStation TV with a DualShock */
    BTN_COUNT
} Button;

#define BIT(b) (1u << (b))

typedef struct Touch { bool down; int x, y; } Touch;

typedef struct InputState {
    uint32_t held, pressed, released;
    int16_t lx, ly, rx, ry;      /* -32768..32767 */
    Touch front;                 /* in screen pixels; the rear touchpad is not used */
    bool front_tapped;           /* finger went down this frame */
    bool quit;
} InputState;

typedef struct SDL_Window SDL_Window;
typedef struct SDL_Renderer SDL_Renderer;

typedef struct Platform {
    SDL_Window *window;
    SDL_Renderer *renderer;
} Platform;

bool plat_init(Platform *p, const char *title);
void plat_shutdown(Platform *p);
void plat_poll(InputState *in);

/* True when the system confirm button is Cross (Western Vitas). Japanese units use Circle. */
bool plat_system_confirm_is_cross(void);
int  plat_battery(bool *charging);         /* percent, -1 if unknown */
void plat_local_time(int *hour, int *minute);
void plat_set_cpu_clock(int mhz);
uint64_t plat_ticks_us(void);
uint32_t plat_refreshes(void);     /* display refreshes so far; 0 where that isn't known (desktop) */
bool plat_has_touchscreen(void);   /* false on PS TV */
