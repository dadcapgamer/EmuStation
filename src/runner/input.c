/* input.c - Vita buttons -> RetroPad, plus runner hotkeys (quick menu, fast-forward).
 *
 *   Cross=B  Circle=A  Square=Y  Triangle=X  (Nintendo positions: B bottom, A right)
 *   "Swap A/B": Cross=A  Square=B, for players who want A under the thumb.  */
#include "runner.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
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

/* Two quick taps close together on the left or right 40% of the screen. The second one counts as it
 * lands. A tap in the top-right corner is the quick menu's (input_check_hotkeys), never half of a
 * double tap. A finger that rests, slides or stays down (a thumb on the glass beside the stick) isn't
 * a tap, and the middle of the screen does nothing, so it's always clear which side was meant. */
#define DT_TAP_US 250000    /* longest touch that is a tap */
#define DT_GAP_US 300000    /* longest wait between the two */
#define DT_MOVE   AS_TOUCH_SLOP * 2
#define DT_APART  AS_U(14)
static struct { bool down, first; int side; int x, y; uint64_t at, up_at; } g_dt;

static bool in_menu_corner(int x, int y) { return x > SCREEN_W - 120 && y < 100; }
void input_double_tap_reset(void) { memset(&g_dt, 0, sizeof(g_dt)); }

int input_double_tap(Runner *r) {
    if (!settings_get("input.double_tap", NULL)) return 0;
    const Touch *t = &r->in.front;
    uint64_t now = plat_ticks_us();
    if (r->in.front_tapped) {
        int side = in_menu_corner(t->x, t->y) ? 0 : t->x < SCREEN_W * 2 / 5 ? -1 : t->x >= SCREEN_W * 3 / 5 ? 1 : 0;
        bool second = side && g_dt.first && g_dt.side == side && now - g_dt.up_at < DT_GAP_US &&
                      abs(t->x - g_dt.x) < DT_APART && abs(t->y - g_dt.y) < DT_APART;
        input_double_tap_reset();
        if (second) return side;
        g_dt.down = side != 0;
        g_dt.side = side; g_dt.x = t->x; g_dt.y = t->y; g_dt.at = now;
    } else if (g_dt.down && t->down) {
        if (abs(t->x - g_dt.x) > DT_MOVE || abs(t->y - g_dt.y) > DT_MOVE) g_dt.down = false;
    } else if (g_dt.down) {
        g_dt.down = false;
        g_dt.first = now - g_dt.at < DT_TAP_US;
        g_dt.up_at = now;
    }
    return 0;
}

/* The buttons of each "Quick menu shortcut" choice (settings.c's menu_ids). "touch" uses none. */
static uint32_t combo_mask(const char *id) {
    if (!strcmp(id, "select_start")) return BIT(BTN_SELECT) | BIT(BTN_START);
    if (!strcmp(id, "l_r_start"))    return BIT(BTN_L) | BIT(BTN_R) | BIT(BTN_START);
    if (!strcmp(id, "l_r_select"))   return BIT(BTN_L) | BIT(BTN_R) | BIT(BTN_SELECT);
    return 0;
}

/* Start and Select in the combo are held back from the game for a moment after they go down, so
 * pressing them a frame or two before the rest of the combo doesn't pause the game underneath the
 * quick menu. If the combo doesn't follow, the game gets the press HOLD_US late. L and R are never
 * held back: games use them for play, and lag there would be felt. */
#define HOLD_US 80000
#define TAP_US  50000

bool input_check_hotkeys(Runner *r) {
    /* release suppression once the buttons are let go */
    r->suppress &= r->in.held;
    uint32_t h = r->in.held, p = r->in.pressed;
    uint32_t combo = combo_mask(settings_get_id("input.menu_combo", NULL));
    bool open = combo && (h & combo) == combo && (p & combo);

    static uint64_t down_at[BTN_COUNT], tap_until[BTN_COUNT];
    uint64_t now = plat_ticks_us();
    uint32_t hold = 0, tap = 0, gate = combo & (BIT(BTN_START) | BIT(BTN_SELECT));
    for (int b = 0; b < BTN_COUNT; b++) {
        if (!(gate & BIT(b))) { tap_until[b] = 0; continue; }
        if (p & BIT(b)) { down_at[b] = now; tap_until[b] = 0; }
        if ((h & BIT(b)) && now - down_at[b] < HOLD_US) hold |= BIT(b);
        /* a tap shorter than the hold: the game never saw it, so play it back now, for long
         * enough that a core polling once per frame catches it */
        if ((r->in.released & BIT(b)) && now - down_at[b] < HOLD_US) tap_until[b] = now + TAP_US;
        if (now < tap_until[b]) tap |= BIT(b);
    }
    r->hold_back = hold;
    r->tap = tap;
    /* the top-right corner always works too: none of these systems use the touch screen */
    if (r->in.front_tapped && in_menu_corner(r->in.front.x, r->in.front.y)) open = true;
    /* PS TV with a DualShock: L3+R3 always works, since there is no touch screen. */
    if ((h & BIT(BTN_L3)) && (h & BIT(BTN_R3)) && (p & (BIT(BTN_L3) | BIT(BTN_R3)))) open = true;
    if (open) { r->suppress = h; r->hold_back = 0; r->tap = 0; memset(tap_until, 0, sizeof(tap_until)); LOG("quick menu: opened (held=%04x)", (unsigned)h); } /* do not leak the combo into the game */
    return open;
}
