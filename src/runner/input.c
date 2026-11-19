/* input.c - Vita buttons -> RetroPad, plus runner hotkeys (quick menu, fast-forward).
 *
 *   Cross=B  Circle=A  Square=Y  Triangle=X  (Nintendo positions: B bottom, A right)
 *   "Swap A/B": Cross=A  Square=B, for players who want A under the thumb.  */
#include "runner.h"
#include "../common/settings.h"
#include "../common/util.h"

static uint16_t g_mask;

void input_poll_cb(void) {
    Runner *r = &g_run;
    if (r->menu_open) { g_mask = 0; return; }
    const char *sid = r->sys->id;
    uint32_t h = r->in.held & ~r->suppress;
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
    if (settings_get("input.analog_dpad", sid)) {
        const int dz = 14000;
        if (r->in.lx < -dz) m |= 1u << RETRO_DEVICE_ID_JOYPAD_LEFT;
        if (r->in.lx > dz) m |= 1u << RETRO_DEVICE_ID_JOYPAD_RIGHT;
        if (r->in.ly < -dz) m |= 1u << RETRO_DEVICE_ID_JOYPAD_UP;
        if (r->in.ly > dz) m |= 1u << RETRO_DEVICE_ID_JOYPAD_DOWN;
    }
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
        if (index == RETRO_DEVICE_INDEX_ANALOG_LEFT) return id == RETRO_DEVICE_ID_ANALOG_X ? r->in.lx : r->in.ly;
        if (index == RETRO_DEVICE_INDEX_ANALOG_RIGHT) return id == RETRO_DEVICE_ID_ANALOG_X ? r->in.rx : r->in.ry;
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
    case 2: open = r->in.front_tapped && r->in.front.x > SCREEN_W - 120 && r->in.front.y < 100; break;
    }
    /* PS TV with a DualShock: L3+R3 always works, since there is no touch screen. */
    if ((h & BIT(BTN_L3)) && (h & BIT(BTN_R3)) && (p & (BIT(BTN_L3) | BIT(BTN_R3)))) open = true;
    int rear = settings_get("input.rear_touch", NULL);
    r->ff_hold = rear == 1 && r->in.rear.down;
    static bool rear_was;
    if (rear == 2 && r->in.rear.down && !rear_was) open = true;
    rear_was = r->in.rear.down;
    if (open) r->suppress = h; /* do not leak the combo into the game */
    return open;
}
