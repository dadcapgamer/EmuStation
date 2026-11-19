#include "menu.h"
#include "../common/util.h"

#include <math.h>
#include <string.h>

#define HEADER_H FE_U(4)     /* section title row */
#define HEADER_GAP FE_U(3)   /* space above a section after the first */

void menu_reset(Menu *m, const char *title, const char *subtitle) {
    int sel = m->sel, shown = m->shown;
    float scroll = m->scroll;
    bool active = m->active;
    memset(m, 0, sizeof(*m));
    m->sel = sel; m->scroll = scroll; m->active = active; m->shown = shown;
    str_copy(m->title, sizeof(m->title), title ? title : "");
    str_copy(m->subtitle, sizeof(m->subtitle), subtitle ? subtitle : "");
}

MenuItem *menu_add(Menu *m, int id, const char *label, const char *value) {
    MenuItem *it = &m->items[m->count < MENU_MAX ? m->count++ : MENU_MAX - 1];
    memset(it, 0, sizeof(*it));
    it->id = id;
    str_copy(it->label, sizeof(it->label), label);
    str_copy(it->value, sizeof(it->value), value ? value : "");
    return it;
}

MenuItem *menu_add_header(Menu *m, const char *label) {
    MenuItem *it = menu_add(m, 0, label, NULL);
    it->header = true;
    return it;
}

const MenuItem *menu_current(const Menu *m) { return m->count ? &m->items[CLAMP(m->sel, 0, m->count - 1)] : NULL; }

static bool selectable(const MenuItem *it) { return !it->header && !it->disabled; }

static void move(Menu *m, int dir) {
    for (int k = 0; k < m->count; k++) {
        int next = m->sel + dir;
        if (next < 0 || next >= m->count) return;   /* stop at the ends, like every Felt list */
        m->sel = next;
        if (selectable(&m->items[m->sel])) return;
    }
}

static void fix_sel(Menu *m) {
    m->sel = CLAMP(m->sel, 0, MAX(0, m->count - 1));
    if (m->count && !selectable(&m->items[m->sel])) {
        int keep = m->sel;
        move(m, 1);
        if (!selectable(&m->items[m->sel])) { m->sel = keep; move(m, -1); }
    }
}

MenuAction menu_input(Menu *m, int *id) {
    if (!m->active || !m->count) return MENU_NONE;
    fix_sel(m);
    if (fe_nav(FE_UP)) move(m, -1);
    if (fe_nav(FE_DOWN)) move(m, 1);
    const MenuItem *it = &m->items[m->sel];
    *id = it->id;
    if (fe_pressed(FE_BACK)) return MENU_CLOSE;
    bool steps = it->cycler || it->toggle;
    if (steps && fe_nav(FE_LEFT)) return MENU_LEFT;
    if (steps && (fe_nav(FE_RIGHT) || fe_pressed(FE_CONFIRM))) return MENU_RIGHT;
    if (fe_pressed(FE_CONFIRM) && selectable(it)) return MENU_ACTIVATE;
    return MENU_NONE;
}

FeRowSpec menu_spec(const MenuItem *it) {
    FeRowSpec r = { it->icon, it->label, NULL, *it->value ? it->value : NULL, FE_ACC_NONE,
                    it->on, it->danger, it->disabled, false, NULL };
    if (it->toggle) r.acc = FE_ACC_TOGGLE;
    else if (it->cycler) r.acc = FE_ACC_CYCLE;
    else if (it->chevron) r.acc = FE_ACC_CHEVRON;
    else if (*it->value) r.acc = FE_ACC_VALUE;
    return r;
}

/* Layout: y of each item relative to the top of the content; returns the total height. */
static float layout(const Menu *m, float *ys) {
    float y = 0;
    int i = 0;
    while (i < m->count) {
        if (m->items[i].header) {
            if (i) y += HEADER_GAP;
            ys[i++] = y;
            y += HEADER_H;
            continue;
        }
        y += FE_HALF;   /* the group card's inner padding */
        while (i < m->count && !m->items[i].header) { ys[i++] = y; y += FE_H_ROW; }
        y += FE_HALF;
    }
    return y;
}

float menu_rows_h(const Menu *m) {
    float ys[MENU_MAX];
    return layout(m, ys);
}

MenuAction menu_rows(Menu *m, FeId id, FeRect r, int *item_id) {
    fix_sel(m);
    float ys[MENU_MAX];
    float total = layout(m, ys);
    float max = FE_MAX(0.f, total - r.h);
    /* keep the selection in view when buttons move it (40% from the top, like a reading line) */
    if (m->shown != m->sel + 1 && m->active && m->count) {
        float sy = ys[m->sel];
        if (sy < m->scroll + FE_U(2) || sy + FE_H_ROW > m->scroll + r.h - FE_U(2))
            m->scroll = FE_CLAMP(sy - r.h * 0.4f, 0.f, max);
        m->shown = m->sel + 1;
    }
    m->scroll = FE_CLAMP(m->scroll, 0.f, max);
    float pos = fe_touch_scroll(fe_idx(id, 1), r, false, &m->scroll, 1.f, max);

    MenuAction act = MENU_NONE;
    /* room for the focus lift and ring around the cards */
    fe_clip_push(fe_rect(r.x - FE_U(2), r.y - FE_U(1), r.w + FE_U(4), r.h + FE_U(2)));
    int i = 0;
    while (i < m->count) {
        float y = roundf(r.y + ys[i] - pos);
        if (m->items[i].header) {
            if (y < fe_bottom(r) && y + HEADER_H > r.y)
                fe_txt_mid(FE_T_HEADING, m->items[i].label, fe_rect(r.x, y, r.w, HEADER_H), fe_theme()->text, FE_AL_LEFT);
            i++;
            continue;
        }
        int start = i;
        FeRowSpec rows[MENU_MAX];
        while (i < m->count && !m->items[i].header) { rows[i - start] = menu_spec(&m->items[i]); i++; }
        int n = i - start;
        float gy = y - FE_HALF;
        if (gy < fe_bottom(r) + FE_U(1) && gy + fe_group_h(rows, n) > r.y - FE_U(1)) {
            FeHit hit;
            int focused = m->active && m->sel >= start && m->sel < i ? m->sel - start : -1;
            fe_group(fe_idx(id, 100 + start), r.x, gy, r.w, rows, n, focused, &hit);
            if (hit.gesture == FE_G_TAP && hit.index >= 0) {
                const MenuItem *it = &m->items[start + hit.index];
                if (selectable(it)) {
                    m->sel = start + hit.index;
                    m->active = true;
                    m->shown = m->sel + 1;   /* a tap never scrolls */
                    *item_id = it->id;
                    act = (it->cycler || it->toggle) ? MENU_RIGHT : MENU_ACTIVATE;
                }
            }
        }
    }
    fe_clip_pop();
    if (max > 0) fe_scrollbar(fe_rect(fe_right(r) + FE_U(2), r.y, FE_HALF, r.h), pos, r.h, total);
    return act;
}
