#include "ui.h"
#include "../common/settings.h"
#include "../common/util.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* ---------------- navigation ---------------- */
void nav_resolve_confirm(Nav *n) {
    int c = settings_get("ui.confirm", NULL);
    bool cross = c == 0 ? plat_system_confirm_is_cross() : c == 1;
    n->ok = cross ? BTN_CROSS : BTN_CIRCLE;
    n->back = cross ? BTN_CIRCLE : BTN_CROSS;
}

void nav_update(Nav *n, const InputState *in, float dt) {
    uint32_t held = in->held;
    if (in->ly < -20000) held |= BIT(BTN_UP);
    if (in->ly > 20000) held |= BIT(BTN_DOWN);
    if (in->lx < -20000) held |= BIT(BTN_LEFT);
    if (in->lx > 20000) held |= BIT(BTN_RIGHT);
    uint32_t pressed = held & ~n->held;
    static const Button rep[] = { BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_L, BTN_R };
    static float hold_t[BTN_COUNT];
    for (size_t i = 0; i < ARRAY_LEN(rep); i++) {
        Button b = rep[i];
        if (!(held & BIT(b))) { n->repeat_t[b] = 0; hold_t[b] = 0; continue; }
        if (pressed & BIT(b)) { n->repeat_t[b] = -0.30f; hold_t[b] = 0; continue; }
        hold_t[b] += dt;
        n->repeat_t[b] += dt;
        float interval = hold_t[b] > 1.4f ? 0.035f : 0.08f;
        if (n->repeat_t[b] >= interval) { n->repeat_t[b] -= interval; pressed |= BIT(b); }
    }
    n->pressed = pressed;
    n->held = held;
    n->front_tapped = in->front_tapped;
    n->tap_x = in->front.x;
    n->tap_y = in->front.y;
}

bool ui_motion(void) { return settings_get("ui.animations", NULL) != 0; }

/* ---------------- hints ---------------- */
static bool g_hints_on = true;
void ui_hints_enable(bool on) { g_hints_on = on; }

void ui_hints(const Hint *h, int count) {
    if (!g_hints_on) return;
    float x = SCREEN_W - DS_MARGIN;
    for (int i = count - 1; i >= 0; i--)
        ds_hint(&x, SCREEN_H - 28, h[i].b, h[i].b2, h[i].label);
}

/* ---------------- toasts ---------------- */
static char g_toast[128];
static ToastKind g_kind;
static float g_toast_t;

void ui_toast_kind(const char *msg, ToastKind kind) { str_copy(g_toast, sizeof(g_toast), msg); g_kind = kind; g_toast_t = 2.2f; }
void ui_toast(const char *msg) { ui_toast_kind(msg, TOAST_INFO); }

void ui_toast_draw(float dt) {
    if (g_toast_t <= 0) return;
    g_toast_t -= dt;
    float a = ui_motion() ? CLAMP(MIN(g_toast_t * 5, (2.2f - g_toast_t) * 7), 0, 1) : 1;
    const DsColors *c = ds();
    IconFn icon = g_kind == TOAST_SUCCESS ? icon_check : g_kind == TOAST_ERROR ? icon_warning : icon_info;
    Color tint = g_kind == TOAST_SUCCESS ? c->success : g_kind == TOAST_ERROR ? c->danger : c->accent;
    ds_toast(SCREEN_W / 2.0f, 20 - (1 - a) * 14, icon, tint, g_toast);
}

/* ---------------- menus ---------------- */
void menu_reset(Menu *m, const char *title, const char *subtitle) {
    float open = m->open;
    bool active = m->active;
    memset(m, 0, sizeof(*m));
    m->open = open;
    m->active = active;
    str_copy(m->title, sizeof(m->title), title);
    str_copy(m->subtitle, sizeof(m->subtitle), subtitle ? subtitle : "");
}

MenuItem *menu_add(Menu *m, int id, const char *label, const char *value) {
    if (m->count >= MENU_MAX) return &m->items[MENU_MAX - 1];
    MenuItem *it = &m->items[m->count++];
    memset(it, 0, sizeof(*it));
    it->id = id;
    str_copy(it->label, sizeof(it->label), label);
    str_copy(it->value, sizeof(it->value), value ? value : "");
    return it;
}

MenuItem *menu_find(Menu *m, int id) {
    for (int i = 0; i < m->count; i++) if (m->items[i].id == id) return &m->items[i];
    return NULL;
}

static bool selectable(const MenuItem *it) { return !it->header && !it->disabled; }

static void menu_move(Menu *m, int dir) {
    for (int k = 0; k < m->count; k++) {
        m->sel = (m->sel + dir + m->count) % m->count;
        if (selectable(&m->items[m->sel])) return;
    }
}

MenuAction menu_update(Menu *m, const Nav *n, int *id) {
    if (!m->active || m->count == 0) return MENU_NONE;
    if (!selectable(&m->items[m->sel])) menu_move(m, 1);
    if (nav_hit(n, BTN_UP)) menu_move(m, -1);
    if (nav_hit(n, BTN_DOWN)) menu_move(m, 1);
    MenuItem *it = &m->items[m->sel];
    *id = it->id;
    if (nav_hit(n, n->back)) return MENU_CLOSE;
    if ((it->cycler || it->toggle) && nav_hit(n, BTN_LEFT)) return MENU_LEFT;
    if ((it->cycler || it->toggle) && (nav_hit(n, BTN_RIGHT) || nav_hit(n, n->ok))) return MENU_RIGHT;
    if (nav_hit(n, n->ok)) return MENU_ACTIVATE;
    return MENU_NONE;
}

/* Rows grouped into cards between headers, scrolled to keep the selection in view. */
void menu_draw_rows(Menu *m, float x, float y, float w, float h, float dt) {
    /* layout pass: y of every item */
    float ys[MENU_MAX], acc = 0, sel_y = 0;
    for (int i = 0; i < m->count; i++) {
        if (m->items[i].header) acc += i ? 18 : 0;
        ys[i] = acc;
        acc += m->items[i].header ? 26 : DS_ROW_H;
        if (i == m->sel) sel_y = ys[i];
    }
    float target = CLAMP(sel_y - h * 0.4f, 0, MAX(0, acc - h));
    m->scroll = ui_motion() ? anim_smooth(m->scroll, target, 18, dt) : target;
    gfx_clip(x - 12, y - 6, w + 24, h + 12);
    int i = 0;
    while (i < m->count) {
        if (m->items[i].header) {
            ds_section_header(x, y + ys[i] - m->scroll, m->items[i].label);
            i++;
            continue;
        }
        int start = i;
        while (i < m->count && !m->items[i].header) i++;
        DsRow rows[MENU_MAX];
        int n = i - start, focused = -1;
        for (int k = 0; k < n; k++) {
            MenuItem *it = &m->items[start + k];
            rows[k] = (DsRow){ it->icon, it->label, *it->value ? it->value : NULL,
                               it->toggle ? ROW_TOGGLE : (it->chevron || it->cycler) ? ROW_CHEVRON : *it->value ? ROW_VALUE : ROW_NONE,
                               it->on, it->danger, it->disabled };
            if (start + k == m->sel && m->active) focused = k;
        }
        float gy = y + ys[start] - m->scroll;
        if (gy < y + h + 10 && gy + n * DS_ROW_H > y - 10) ds_group(x, gy, w, rows, n, focused);
    }
    gfx_unclip();
}

void menu_draw_sheet(Menu *m, float dt) {
    m->open = ui_motion() ? anim_smooth(m->open, m->active ? 1.0f : 0.0f, 16, dt) : (m->active ? 1 : 0);
    if (m->open < 0.01f) return;
    float o = ease_out_cubic(m->open);
    ds_scrim(o);
    float w = 480, list_h = 0;
    for (int i = 0; i < m->count; i++) list_h += m->items[i].header ? (i ? 44 : 26) : DS_ROW_H;
    float head = 28 + ds_line_h(TS_TITLE) + (*m->subtitle ? 26 : 0) + 18;
    float h = MIN(SCREEN_H - 40, head + list_h + 28);
    float x = (SCREEN_W - w) / 2, y = (SCREEN_H - h) / 2 + (1 - o) * 24;
    ds_sheet(x, y, w, h);
    const DsColors *c = ds();
    ds_text_fit(TS_TITLE, m->title, x + 28, y + 26, w - 56, c->text, AL_LEFT);
    if (*m->subtitle) ds_text_fit(TS_CALLOUT, m->subtitle, x + 28, y + 26 + ds_line_h(TS_TITLE) + 2, w - 56, c->text2, AL_LEFT);
    menu_draw_rows(m, x + 24, y + head, w - 48, h - head - 24, dt);
}
