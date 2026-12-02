/* input.c - Vita buttons -> RetroPad, plus runner hotkeys (quick menu, fast-forward).
 *
 *   Cross=B  Circle=A  Square=Y  Triangle=X  (Nintendo positions: B bottom, A right)
 *   "Swap A/B": Cross=A  Square=B, for players who want A under the thumb.  */
#include "runner.h"

#include <math.h>
#include "../common/settings.h"
#include "../common/util.h"

static uint16_t g_mask;

/* Left stick as D-pad: the direction comes from the stick's angle, in eight equal 45-degree
 * slices, so "up" stays up when the thumb is a little off centre (per-axis thresholds leaked
 * left/right into up/down and made diagonals fire too early). Hysteresis on the radius keeps it
 * from flickering at the edge of the dead zone. */
static uint16_t stick_dpad(int16_t ix, int16_t iy) {
    static bool active;
    float x = ix / 32767.f, y = iy / 32767.f;
    float mag = sqrtf(x * x + y * y);
    active = mag > (active ? 0.30f : 0.40f);
    if (!active) return 0;
    /* 0 = right, then clockwise (screen y points down): right, down-right, down, ... up-right */
    int sector = (int)floorf((atan2f(y, x) + (float)M_PI / 8) / ((float)M_PI / 4)) & 7;
    static const uint16_t dirs[8] = {
        1u << RETRO_DEVICE_ID_JOYPAD_RIGHT,
        (1u << RETRO_DEVICE_ID_JOYPAD_RIGHT) | (1u << RETRO_DEVICE_ID_JOYPAD_DOWN),
        1u << RETRO_DEVICE_ID_JOYPAD_DOWN,
        (1u << RETRO_DEVICE_ID_JOYPAD_LEFT) | (1u << RETRO_DEVICE_ID_JOYPAD_DOWN),
        1u << RETRO_DEVICE_ID_JOYPAD_LEFT,
        (1u << RETRO_DEVICE_ID_JOYPAD_LEFT) | (1u << RETRO_DEVICE_ID_JOYPAD_UP),
        1u << RETRO_DEVICE_ID_JOYPAD_UP,
        (1u << RETRO_DEVICE_ID_JOYPAD_RIGHT) | (1u << RETRO_DEVICE_ID_JOYPAD_UP),
    };
    return dirs[sector];
}

void input_poll_cb(void) {
    Runner *r = &g_run;
    if (r->menu_open) { g_mask = 0; return; }
    const char *sid = r->sys->id;
    uint32_t h = r->in_core.held & ~r->suppress_core;   /* the snapshot for this core frame */
    bool swap = settings_get("input.swap_ab", sid);
    uint16_t m = 0;
#define MAP(btn, id) if (h & BIT(btn)) m |= 1u << (id)
    MAP(BTN_UP, RETRO_DEVICE_ID_JOYPAD_UP);
    MAP(BTN_DOWN, RETRO_DEVICE_ID_JOYPAD_DOWN);
    MAP(BTN_LEFT, RETRO_DEVICE_ID_JOYPAD_LEFT);
    MAP(BTN_RIGHT, RETRO_DEVICE_ID_JOYPAD_RIGHT);
    if (swap) { MAP(BTN_CROSS, RETRO_DEVICE_ID_JOYPAD_A); MAP(BTN_SQUARE, RETRO_DEVICE_ID_JOYPAD_B);
                MAP(BTN_CIRCLE, RETRO_DEVICE_ID_JOYPAD_X); MAP(BTN_TRIANGLE, RETRO_DEVICE_ID_JOYPAD_Y); }
    else      { MAP(BTN_CROSS, RETRO_DEVICE_ID_JOYPAD_B); MAP(BTN_CIRCLE, RETRO_DEVICE_ID_JOYPAD_A);
                MAP(BTN_SQUARE, RETRO_DEVICE_ID_JOYPAD_Y); MAP(BTN_TRIANGLE, RETRO_DEVICE_ID_JOYPAD_X); }
    MAP(BTN_L, RETRO_DEVICE_ID_JOYPAD_L);
    MAP(BTN_R, RETRO_DEVICE_ID_JOYPAD_R);
    MAP(BTN_L2, RETRO_DEVICE_ID_JOYPAD_L2);
    MAP(BTN_R2, RETRO_DEVICE_ID_JOYPAD_R2);
    MAP(BTN_L3, RETRO_DEVICE_ID_JOYPAD_L3);
    MAP(BTN_R3, RETRO_DEVICE_ID_JOYPAD_R3);
    MAP(BTN_SELECT, RETRO_DEVICE_ID_JOYPAD_SELECT);
    MAP(BTN_START, RETRO_DEVICE_ID_JOYPAD_START);
#undef MAP
    if (settings_get("input.analog_dpad", sid)) m |= stick_dpad(r->in_core.lx, r->in_core.ly);
    g_mask = m;
}

int16_t input_state_cb(unsigned port, unsigned device, unsigned index, unsigned id) {
    Runner *r = &g_run;
    if (port != 0 || r->menu_open) return 0;
    switch (device & RETRO_DEVICE_MASK) {
    case RETRO_DEVICE_JOYPAD:
        if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return (int16_t)g_mask;
        return id < 16 ? (g_mask >> id) & 1 : 0;
    case RETRO_DEVICE_ANALOG:
        if (index == RETRO_DEVICE_INDEX_ANALOG_LEFT) return id == RETRO_DEVICE_ID_ANALOG_X ? r->in_core.lx : r->in_core.ly;
        if (index == RETRO_DEVICE_INDEX_ANALOG_RIGHT) return id == RETRO_DEVICE_ID_ANALOG_X ? r->in_core.rx : r->in_core.ry;
        return 0;
    default:
        return 0;
    }
}

bool input_check_hotkeys(Runner *r) {
    /* release suppression once the buttons are let go */
    r->suppress &= r->in.held;
    uint32_t h = r->in.held, p = r->in.pressed;
    bool open = false;
    switch (settings_get("input.menu_combo", NULL)) {
    case 0: open = (h & BIT(BTN_SELECT)) && (h & BIT(BTN_START)) && (p & (BIT(BTN_SELECT) | BIT(BTN_START))); break;
    case 1: open = (h & BIT(BTN_L)) && (h & BIT(BTN_R)) && (h & BIT(BTN_SELECT)) && (p & (BIT(BTN_L) | BIT(BTN_R) | BIT(BTN_SELECT))); break;
    case 2: break;
    }
    /* the top-right corner always works too: none of these systems use the touch screen */
    if (r->in.front_tapped && r->in.front.x > SCREEN_W - 120 && r->in.front.y < 100) open = true;
    /* PS TV with a DualShock: L3+R3 always works, since there is no touch screen. */
    if ((h & BIT(BTN_L3)) && (h & BIT(BTN_R3)) && (p & (BIT(BTN_L3) | BIT(BTN_R3)))) open = true;
    int rear = settings_get("input.rear_touch", NULL);
    r->ff_hold = rear == 1 && r->in.rear.down;
    static bool rear_was;
    if (rear == 2 && r->in.rear.down && !rear_was) open = true;
    rear_was = r->in.rear.down;
    if (open) { r->suppress = h; LOG("quick menu: opened (held=%04x)", (unsigned)h); } /* do not leak the combo into the game */
    return open;
}
