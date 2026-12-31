/* Desktop platform: keyboard + SDL game controller, mapped onto the Vita's buttons.
 *   Arrows = D-pad, X/Z = Cross/Circle, A/S = Square/Triangle, Q/W = L/R,
 *   Backspace = Select, Enter = Start, Tab = quick menu combo, mouse = front touch. */
#ifndef __vita__
#include "platform.h"
#include "../common/util.h"

#include <SDL.h>
#include <time.h>

static SDL_GameController *g_pad;
static uint32_t g_prev;

bool plat_init(Platform *p, const char *title) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) {
        LOG("SDL_Init: %s", SDL_GetError());
        return false;
    }
    const char *scale = getenv("EMUSTATION_SCALE");
    int s = scale ? atoi(scale) : 1;
    if (s < 1) s = 1;
    p->window = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                 SCREEN_W * s, SCREEN_H * s, getenv("EMUSTATION_SHOT") ? 0 : SDL_WINDOW_ALLOW_HIGHDPI);
    if (!p->window) { LOG("window: %s", SDL_GetError()); return false; }
    p->renderer = SDL_CreateRenderer(p->window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC |
                                                    SDL_RENDERER_TARGETTEXTURE);
    if (!p->renderer) p->renderer = SDL_CreateRenderer(p->window, -1, SDL_RENDERER_SOFTWARE | SDL_RENDERER_TARGETTEXTURE);
    if (!p->renderer) { LOG("renderer: %s", SDL_GetError()); return false; }
    SDL_RenderSetLogicalSize(p->renderer, SCREEN_W, SCREEN_H);
    for (int i = 0; i < SDL_NumJoysticks(); i++)
        if (SDL_IsGameController(i)) { g_pad = SDL_GameControllerOpen(i); break; }
    return true;
}

void plat_shutdown(Platform *p) {
    if (p->renderer) SDL_DestroyRenderer(p->renderer);
    if (p->window) SDL_DestroyWindow(p->window);
    SDL_Quit();
}

void plat_poll(InputState *in) {
    bool was_down = in->front.down;
    in->quit = false;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) in->quit = true;
        if (e.type == SDL_CONTROLLERDEVICEADDED && !g_pad) g_pad = SDL_GameControllerOpen(e.cdevice.which);
    }
    const Uint8 *k = SDL_GetKeyboardState(NULL);
    uint32_t h = 0;
    if (k[SDL_SCANCODE_UP]) h |= BIT(BTN_UP);
    if (k[SDL_SCANCODE_DOWN]) h |= BIT(BTN_DOWN);
    if (k[SDL_SCANCODE_LEFT]) h |= BIT(BTN_LEFT);
    if (k[SDL_SCANCODE_RIGHT]) h |= BIT(BTN_RIGHT);
    if (k[SDL_SCANCODE_X]) h |= BIT(BTN_CROSS);
    if (k[SDL_SCANCODE_Z]) h |= BIT(BTN_CIRCLE);
    if (k[SDL_SCANCODE_A]) h |= BIT(BTN_SQUARE);
    if (k[SDL_SCANCODE_S]) h |= BIT(BTN_TRIANGLE);
    if (k[SDL_SCANCODE_Q]) h |= BIT(BTN_L);
    if (k[SDL_SCANCODE_W]) h |= BIT(BTN_R);
    if (k[SDL_SCANCODE_BACKSPACE] || k[SDL_SCANCODE_RSHIFT]) h |= BIT(BTN_SELECT);
    if (k[SDL_SCANCODE_RETURN]) h |= BIT(BTN_START);
    if (k[SDL_SCANCODE_TAB]) h |= BIT(BTN_L) | BIT(BTN_R) | BIT(BTN_SELECT) | BIT(BTN_START); /* every combo */
    if (k[SDL_SCANCODE_ESCAPE]) h |= BIT(BTN_CIRCLE);
    in->lx = in->ly = in->rx = in->ry = 0;
    if (g_pad) {
        static const struct { SDL_GameControllerButton b; Button v; } map[] = {
            { SDL_CONTROLLER_BUTTON_DPAD_UP, BTN_UP }, { SDL_CONTROLLER_BUTTON_DPAD_DOWN, BTN_DOWN },
            { SDL_CONTROLLER_BUTTON_DPAD_LEFT, BTN_LEFT }, { SDL_CONTROLLER_BUTTON_DPAD_RIGHT, BTN_RIGHT },
            { SDL_CONTROLLER_BUTTON_A, BTN_CROSS }, { SDL_CONTROLLER_BUTTON_B, BTN_CIRCLE },
            { SDL_CONTROLLER_BUTTON_X, BTN_SQUARE }, { SDL_CONTROLLER_BUTTON_Y, BTN_TRIANGLE },
            { SDL_CONTROLLER_BUTTON_LEFTSHOULDER, BTN_L }, { SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, BTN_R },
            { SDL_CONTROLLER_BUTTON_BACK, BTN_SELECT }, { SDL_CONTROLLER_BUTTON_START, BTN_START },
            { SDL_CONTROLLER_BUTTON_LEFTSTICK, BTN_L3 }, { SDL_CONTROLLER_BUTTON_RIGHTSTICK, BTN_R3 },
        };
        for (size_t i = 0; i < ARRAY_LEN(map); i++)
            if (SDL_GameControllerGetButton(g_pad, map[i].b)) h |= BIT(map[i].v);
        if (SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 16000) h |= BIT(BTN_L2);
        if (SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000) h |= BIT(BTN_R2);
        in->lx = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTX);
        in->ly = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTY);
        in->rx = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_RIGHTX);
        in->ry = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_RIGHTY);
    }
    in->pressed = h & ~g_prev;
    in->released = g_prev & ~h;
    in->held = h;
    g_prev = h;

    int mx, my;
    Uint32 mb = SDL_GetMouseState(&mx, &my);
    int ww, wh;
    SDL_Window *w = SDL_GetMouseFocus();
    if (w) { SDL_GetWindowSize(w, &ww, &wh); mx = mx * SCREEN_W / ww; my = my * SCREEN_H / wh; }
    in->front.down = (mb & SDL_BUTTON_LMASK) != 0;
    in->front.x = mx; in->front.y = my;
    in->front_tapped = in->front.down && !was_down;
}

bool plat_system_confirm_is_cross(void) { return true; }
int plat_battery(bool *charging) {
    int secs, pct;
    SDL_PowerState st = SDL_GetPowerInfo(&secs, &pct);
    if (charging) *charging = st == SDL_POWERSTATE_CHARGING || st == SDL_POWERSTATE_CHARGED;
    return pct;
}
void plat_local_time(int *h, int *m) {
    time_t t = time(NULL);
    struct tm *lt = localtime(&t);
    *h = lt->tm_hour; *m = lt->tm_min;
}
void plat_set_cpu_clock(int mhz) { (void)mhz; }
bool plat_has_touchscreen(void) { return !getenv("EMUSTATION_NO_TOUCH"); }   /* set it to see the menus as on PS TV */

uint32_t plat_refreshes(void) { return 0; }
uint64_t plat_ticks_us(void) {
    return SDL_GetPerformanceCounter() * 1000000ull / SDL_GetPerformanceFrequency();
}
#endif
