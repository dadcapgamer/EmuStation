#include "ds.h"
#include "../common/paths.h"
#include "../common/settings.h"
#include "../common/systems.h"
#include "../common/util.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* ------------------------------------------------------------------ colour roles */
/* Night: neutral charcoal, moonlight-gold accent. */
static const DsColors k_night = {
    .bg = {17, 17, 20, 255},          .surface = {28, 28, 33, 255},
    .surface2 = {41, 41, 47, 255},    .surface3 = {54, 54, 62, 255},
    .separator = {255, 255, 255, 18}, .stroke = {255, 255, 255, 30},
    .text = {245, 245, 247, 255},     .text2 = {174, 174, 184, 255}, .text3 = {148, 148, 160, 255},
    .accent = {255, 201, 74, 255},    .on_accent = {23, 19, 10, 255}, .accent_soft = {255, 201, 74, 36},
    .success = {74, 222, 128, 255},   .warning = {255, 176, 32, 255}, .danger = {255, 107, 107, 255},
    .scrim = {0, 0, 0, 160},          .shadow = {0, 0, 0, 0},
    .focus = {245, 245, 247, 255},
};

/* Day: neutral light grey, white cards, forest-green accent. */
static const DsColors k_day = {
    .bg = {242, 242, 245, 255},       .surface = {255, 255, 255, 255},
    .surface2 = {230, 230, 235, 255}, .surface3 = {214, 214, 222, 255},
    .separator = {17, 17, 20, 20},    .stroke = {17, 17, 20, 34},
    .text = {17, 17, 20, 255},        .text2 = {85, 85, 94, 255},    .text3 = {99, 99, 108, 255},
    .accent = {29, 107, 79, 255},     .on_accent = {255, 255, 255, 255}, .accent_soft = {29, 107, 79, 28},
    .success = {63, 110, 18, 255},    .warning = {138, 81, 0, 255},  .danger = {180, 35, 24, 255},
    .scrim = {20, 20, 30, 90},        .shadow = {20, 24, 40, 34},
    .focus = {17, 17, 20, 255},
};

/* OLED: Night on true black for the Vita 1000's OLED panel. */
static const DsColors k_oled = {
    .bg = {0, 0, 0, 255},             .surface = {20, 20, 24, 255},
    .surface2 = {34, 34, 40, 255},    .surface3 = {50, 50, 58, 255},
    .separator = {255, 255, 255, 18}, .stroke = {255, 255, 255, 30},
    .text = {245, 245, 247, 255},     .text2 = {174, 174, 184, 255}, .text3 = {148, 148, 160, 255},
    .accent = {255, 201, 74, 255},    .on_accent = {23, 19, 10, 255}, .accent_soft = {255, 201, 74, 36},
    .success = {74, 222, 128, 255},   .warning = {255, 176, 32, 255}, .danger = {255, 107, 107, 255},
    .scrim = {0, 0, 0, 190},          .shadow = {0, 0, 0, 0},
    .focus = {245, 245, 247, 255},
};

static DsMode g_mode = DS_DARK;
void ds_set_mode(DsMode m) { g_mode = m; }
DsMode ds_mode(void) { return g_mode; }
const DsColors *ds(void) { return g_mode == DS_LIGHT ? &k_day : g_mode == DS_OLED ? &k_oled : &k_night; }
static bool dark(void) { return g_mode != DS_LIGHT; }

/* ------------------------------------------------------------------ type */
static const struct { int size; FontWeight w; } k_type[TS_COUNT] = {
    [TS_LARGE_TITLE] = { 34, FW_BOLD },  [TS_TITLE] = { 24, FW_BOLD },
    [TS_TITLE2] = { 20, FW_SEMIBOLD },   [TS_HEADLINE] = { 17, FW_SEMIBOLD },
    [TS_BODY] = { 17, FW_REGULAR },      [TS_CALLOUT] = { 15, FW_REGULAR },
    [TS_SUBHEAD] = { 15, FW_SEMIBOLD },  [TS_FOOTNOTE] = { 13, FW_REGULAR },
    [TS_CAPTION] = { 12, FW_SEMIBOLD },
};

int ds_size(TextStyle s) { return k_type[s].size; }
float ds_text(TextStyle s, const char *str, float x, float y, Color c, Align al) {
    return gfx_text(str, x, y, k_type[s].size, k_type[s].w, c, al);
}
float ds_text_fit(TextStyle s, const char *str, float x, float y, float max_w, Color c, Align al) {
    return gfx_text_fit(str, x, y, max_w, k_type[s].size, k_type[s].w, c, al);
}
float ds_text_w(TextStyle s, const char *str) { return gfx_text_width(str, k_type[s].size, k_type[s].w); }
float ds_line_h(TextStyle s) { return (float)gfx_line_height(k_type[s].size, k_type[s].w); }

float ds_rich(TextStyle s, const char *str, float x, float y, float max_w, Color normal, Color strong) {
    float lh = ds_line_h(s) + 4, cx = x, cy = y, space = ds_text_w(s, "a b") - ds_text_w(s, "ab");
    bool bold = false;
    const char *p = str;
    while (*p) {
        if (p[0] == '*' && p[1] == '*') { bold = !bold; p += 2; continue; }
        if (*p == ' ') { cx += space; p++; continue; }
        char word[96];
        int n = 0;
        while (*p && *p != ' ' && !(p[0] == '*' && p[1] == '*') && n < 95) word[n++] = *p++;
        word[n] = 0;
        float w = ds_text_w(s, word);
        if (cx + w > x + max_w && cx > x) { cx = x; cy += lh; }
        if (normal.a || strong.a) ds_text(s, word, cx, cy, bold ? strong : normal, AL_LEFT);
        cx += w;
    }
    return cy + lh - y;
}

float ds_wrap(TextStyle s, const char *str, float x, float y, float max_w, Color c, Align al) {
    char line[256] = "", word[96];
    float lh = ds_line_h(s) + 4, yy = y;
    const char *p = str;
    while (1) {
        int n = 0;
        while (*p == ' ') p++;
        while (*p && *p != ' ' && n < 95) word[n++] = *p++;
        word[n] = 0;
        char test[360];
        snprintf(test, sizeof(test), "%s%s%s", line, *line ? " " : "", word);
        if ((!n || ds_text_w(s, test) > max_w) && *line) {
            if (c.a) ds_text(s, line, al == AL_CENTER ? x + max_w / 2 : x, yy, c, al);
            yy += lh;
            str_copy(line, sizeof(line), word);
        } else str_copy(line, sizeof(line), test);
        if (!n) break;
    }
    if (*line) { if (c.a) ds_text(s, line, al == AL_CENTER ? x + max_w / 2 : x, yy, c, al); yy += lh; }
    return yy - y;
}

/* ------------------------------------------------------------------ logos */
typedef struct { char id[16]; SDL_Texture *tex; int w, h; bool tried; } Logo;
static Logo g_logos[32];

static Logo *logo_get(const char *id) {
    Logo *free_slot = NULL;
    for (size_t i = 0; i < ARRAY_LEN(g_logos); i++) {
        if (g_logos[i].tried && !strcmp(g_logos[i].id, id)) return &g_logos[i];
        if (!g_logos[i].tried && !free_slot) free_slot = &g_logos[i];
    }
    if (!free_slot) return NULL;
    str_copy(free_slot->id, sizeof(free_slot->id), id);
    free_slot->tried = true;
    char rel[64], p[PATH_MAX_LEN];
    snprintf(rel, sizeof(rel), "logos/%s.png", id);
    paths_asset(p, sizeof(p), rel);
    free_slot->tex = gfx_load_image(p, &free_slot->w, &free_slot->h);
    return free_slot;
}

bool ds_logo(const char *system_id, float x, float y, float w, float h, Color tint, Align al) {
    Logo *l = logo_get(system_id);
    if (!l || !l->tex) return false;
    float fx, fy, fw, fh;
    gfx_fit(l->w, l->h, x, y, w, h, &fx, &fy, &fw, &fh);
    if (al == AL_LEFT) fx = x;
    else if (al == AL_RIGHT) fx = x + w - fw;
    SDL_SetTextureColorMod(l->tex, tint.r, tint.g, tint.b);
    SDL_SetTextureAlphaMod(l->tex, tint.a);
    SDL_FRect d = { roundf(fx), roundf(fy), roundf(fw), roundf(fh) };
    SDL_RenderCopyF(gfx_renderer(), l->tex, NULL, &d);
    return true;
}

void ds_logos_free(void) {
    for (size_t i = 0; i < ARRAY_LEN(g_logos); i++) if (g_logos[i].tex) SDL_DestroyTexture(g_logos[i].tex);
    memset(g_logos, 0, sizeof(g_logos));
}

/* ------------------------------------------------------------------ helpers */
static Color dim(Color c, DsState st) { return st == DS_DISABLED ? col_alpha(c, 0.4f) : c; }

static void elevate(float x, float y, float w, float h, float r, float amount) {
    const DsColors *c = ds();
    if (c->shadow.a && amount > 0) gfx_shadow(x + 4, y + 6 * amount, w - 8, h - 4, r, 16 * amount, col_alpha(c->shadow, amount));
}

void ds_focus_ring(float x, float y, float w, float h, float r) {
    gfx_rrect_stroke(x - 5, y - 5, w + 10, h + 10, r + 5, 3, ds()->focus);
}

/* ------------------------------------------------------------------ controls */
float ds_button(float x, float y, float w, float h, DsButton kind, DsState st, const char *label, IconFn icon, Button glyph) {
    const DsColors *c = ds();
    TextStyle ts = h >= DS_BTN_M ? TS_HEADLINE : TS_SUBHEAD;
    float pad = h * 0.52f, gsz = h * 0.46f, gap = h * 0.2f;
    float content = (label ? ds_text_w(ts, label) : 0) + ((icon || glyph != BTN_COUNT) ? gsz + (label ? gap : 0) : 0);
    if (w <= 0) w = content + pad * 2;
    Color bg, fg;
    switch (kind) {
    case DSB_PRIMARY:     bg = c->accent; fg = c->on_accent; break;
    case DSB_DESTRUCTIVE: bg = c->danger; fg = dark() ? rgb(0x1A0E0E) : rgb(0xFFFFFF); break;
    case DSB_GHOST:       bg = rgba(0, 0); fg = c->text; break;
    default:              bg = c->surface2; fg = c->text; break;
    }
    float r = h / 2;
    if (bg.a) {
        elevate(x, y, w, h, r, kind == DSB_PRIMARY && st != DS_DISABLED ? 0.7f : 0);
        gfx_rrect(x, y, w, h, r, dim(bg, st));
    }
    float cx = x + (w - content) / 2, cy = y + h / 2;
    if (glyph != BTN_COUNT) {
        gfx_glyph_mono(true);
        gfx_button_glyph(glyph, cx + gsz / 2, cy, gsz, dim(col_alpha(fg, 0.16f), st), dim(fg, st));
        gfx_glyph_mono(false);
        cx += gsz + gap;
    } else if (icon) {
        icon(cx + gsz / 2, cy, gsz * 0.9f, dim(fg, st));
        cx += gsz + gap;
    }
    if (label) ds_text(ts, label, cx, cy - ds_line_h(ts) / 2, dim(fg, st), AL_LEFT);
    if (st == DS_FOCUSED) ds_focus_ring(x, y, w, h, r);
    return w;
}

void ds_icon_button(float cx, float cy, float d, IconFn icon, DsState st) {
    const DsColors *c = ds();
    gfx_circle(cx, cy, d / 2, dim(c->surface2, st));
    if (icon) icon(cx, cy, d * 0.46f, dim(c->text2, st));
    if (st == DS_FOCUSED) ds_focus_ring(cx - d / 2, cy - d / 2, d, d, d / 2);
}

float ds_chip(float x, float y, const char *label, bool selected, DsState st) {
    const DsColors *c = ds();
    float h = 36, pad = 16;
    float w = ds_text_w(TS_SUBHEAD, label) + pad * 2;
    gfx_rrect(x, y, w, h, h / 2, dim(c->surface2, st));
    ds_text(TS_SUBHEAD, label, x + pad, y + (h - ds_line_h(TS_SUBHEAD)) / 2 - (selected ? 1 : 0),
            dim(selected ? c->text : c->text2, st), AL_LEFT);
    if (selected) gfx_rrect(x + pad, y + h - 7, w - pad * 2, 3, 1.5f, c->accent);
    if (st == DS_FOCUSED) ds_focus_ring(x, y, w, h, h / 2);
    return w;
}

void ds_toggle(float x, float y, bool on, DsState st) {
    const DsColors *c = ds();
    float w = 50, h = 30, k = h - 6;
    gfx_rrect(x, y, w, h, h / 2, dim(on ? c->accent : c->surface3, st));
    float kx = on ? x + w - 3 - k : x + 3;
    if (!dark()) gfx_shadow(kx + 1, y + 4, k - 2, k - 2, k / 2, 3, rgba(0, 40));
    gfx_circle(kx + k / 2, y + h / 2, k / 2, dim(on && dark() ? c->on_accent : rgb(0xFFFFFF), st));
    if (st == DS_FOCUSED) ds_focus_ring(x, y, w, h, h / 2);
}

void ds_badge(float x, float y, const char *text, Color bg, Color fg) {
    float w = MAX(24, ds_text_w(TS_CAPTION, text) + 14), h = 22;
    gfx_rrect(x - w / 2, y - h / 2, w, h, h / 2, bg);
    ds_text(TS_CAPTION, text, x, y - ds_line_h(TS_CAPTION) / 2, fg, AL_CENTER);
}

static float glyph_w(Button b) {
    bool wide = b == BTN_START || b == BTN_SELECT;
    return wide ? gfx_text_width(b == BTN_START ? "START" : "SELECT", 9, FW_BOLD) + 16 : 22;
}

void ds_hint(float *xr, float y, Button b, Button b2, const char *label) {
    const DsColors *c = ds();
    float tw = label && *label ? ds_text(TS_FOOTNOTE, label, *xr, y - ds_line_h(TS_FOOTNOTE) / 2, c->text2, AL_RIGHT) : 0;
    float x = *xr - tw - (tw ? 8 : 0);
    bool day = !dark();
    Color gbg = day ? c->text : c->surface2, gfg = day ? c->surface : c->text;
    gfx_glyph_mono(day); /* PlayStation colours wash out on light backgrounds */
    if (b2 != BTN_COUNT) { float w = glyph_w(b2); gfx_button_glyph(b2, x - w / 2, y, 22, gbg, gfg); x -= w + 4; }
    float w = glyph_w(b);
    gfx_button_glyph(b, x - w / 2, y, 22, gbg, gfg);
    gfx_glyph_mono(false);
    *xr = x - w - 22;
}

void ds_tabs(float x, float y, const char *const *labels, int n, int sel, bool focused) {
    const DsColors *c = ds();
    Color dbg = dark() ? c->surface2 : c->text, dfg = dark() ? c->text2 : c->surface;
    float cx = x, lh = ds_line_h(TS_TITLE2);
    gfx_button_glyph(BTN_L, cx + 11, y + lh / 2, 22, dbg, dfg);
    cx += 22 + 16;
    for (int i = 0; i < n; i++) {
        bool on = i == sel;
        float w = ds_text(TS_TITLE2, labels[i], cx, y, on ? c->text : c->text3, AL_LEFT);
        if (on) {
            gfx_rrect(cx, y + lh + 4, w, 3, 1.5f, c->accent);
            if (focused) ds_focus_ring(cx - 8, y - 4, w + 16, lh + 14, 10);
        }
        cx += w + 24;
    }
    gfx_button_glyph(BTN_R, cx - 24 + 16 + 11, y + lh / 2, 22, dbg, dfg);
}

void ds_status(float right, float y) {
    const DsColors *c = ds();
    int h, m;
    plat_local_time(&h, &m);
    char clock[16];
    if (settings_get("ui.clock_24h", NULL)) snprintf(clock, sizeof(clock), "%02d:%02d", h, m);
    else snprintf(clock, sizeof(clock), "%d:%02d %s", (h + 11) % 12 + 1, m, h < 12 ? "AM" : "PM");
    bool chg = false;
    int pct = plat_battery(&chg);
    float x = right;
    if (pct >= 0) {
        float bw = 26, bh = 13;
        x -= bw + 3;
        gfx_rrect_stroke(x, y + 2, bw, bh, 3.5f, 1.5f, c->text2);
        gfx_rrect(x + bw + 0.5f, y + 6, 2.5f, 5, 1, c->text2);
        Color fill = pct <= 15 && !chg ? c->danger : chg ? c->success : c->text2;
        gfx_rrect(x + 2.5f, y + 4.5f, (bw - 5) * CLAMP(pct, 0, 100) / 100.0f, bh - 5, 2, fill);
        x -= 10;
    }
    ds_text(TS_SUBHEAD, clock, x, y, c->text2, AL_RIGHT);
}

/* ------------------------------------------------------------------ surfaces */
void ds_card(float x, float y, float w, float h, float r) {
    /* Cards sit on the page: no shadow; Day adds a hairline. Shadows are for floating layers. */
    gfx_rrect(x, y, w, h, r, ds()->surface);
    if (!dark()) gfx_rrect_stroke(x, y, w, h, r, 1, ds()->stroke);
}

void ds_section_header(float x, float y, const char *label) {
    ds_text(TS_SUBHEAD, label, x + 4, y, ds()->text2, AL_LEFT);
}

float ds_group(float x, float y, float w, const DsRow *rows, int n, int focused) {
    const DsColors *c = ds();
    float h = n * DS_ROW_H;
    ds_card(x, y, w, h, R_LG);
    for (int i = 0; i < n; i++) {
        const DsRow *r = &rows[i];
        float ry = y + i * DS_ROW_H, mid = ry + DS_ROW_H / 2;
        bool f = i == focused;
        if (f) gfx_rrect(x + 5, ry + 4, w - 10, DS_ROW_H - 8, R_SM, c->surface3);
        Color tc = r->disabled ? c->text3 : r->danger ? c->danger : c->text;
        float lx = x + 18;
        if (r->icon) { r->icon(lx + 10, mid, 20, r->danger ? c->danger : f ? c->text : c->text2); lx += 34; }
        ds_text(TS_BODY, r->label, lx, mid - ds_line_h(TS_BODY) / 2, tc, AL_LEFT);
        float rx = x + w - 18;
        switch (r->acc) {
        case ROW_TOGGLE: ds_toggle(rx - 50, mid - 15, r->on, r->disabled ? DS_DISABLED : DS_DEFAULT); break;
        case ROW_CHEVRON:
            icon_chevron(rx - 5, mid, 16, c->text3, 0);
            if (r->value) ds_text_fit(TS_CALLOUT, r->value, rx - 18, mid - ds_line_h(TS_CALLOUT) / 2, w * 0.45f, c->text2, AL_RIGHT);
            break;
        case ROW_VALUE:
            if (r->value) ds_text_fit(TS_CALLOUT, r->value, rx, mid - ds_line_h(TS_CALLOUT) / 2, w * 0.5f, f ? c->text : c->text2, AL_RIGHT);
            break;
        default: break;
        }
        if (i < n - 1 && i != focused && i + 1 != focused) gfx_rect(lx, ry + DS_ROW_H - 0.5f, x + w - lx - 18, 1, c->separator);
    }
    return h;
}

void ds_fact(float x, float y, float w, const char *label, const char *value, IconFn icon, Align al) {
    const DsColors *c = ds();
    float ax = al == AL_RIGHT ? x + w : x;
    ds_text(TS_FOOTNOTE, label, ax, y, c->text3, al);
    float vx = ax;
    if (icon && al == AL_LEFT) { icon(vx + 8, y + 30, 16, c->text2); vx += 22; }
    ds_text(TS_HEADLINE, value, vx, y + 20, c->text, al);
}

void ds_info_strip(float x, float y, float w, float h, IconFn icon, const char *text, Color tint) {
    gfx_rrect(x, y, w, h, h / 2, col_mix(ds()->surface, tint, dark() ? 0.16f : 0.12f));
    float tw = ds_text_w(TS_SUBHEAD, text) + (icon ? 26 : 0);
    float tx = x + (w - tw) / 2;
    if (icon) { icon(tx + 9, y + h / 2, 17, tint); tx += 26; }
    ds_text(TS_SUBHEAD, text, tx, y + (h - ds_line_h(TS_SUBHEAD)) / 2, tint, AL_LEFT);
}

void ds_cover(const char *system_id, const char *title, float x, float y, float w, float h, float r) {
    const SystemInfo *s = system_find(system_id);
    Color a = rgb(s->color), b = rgb(s->color2);
    gfx_rrect_grad(x, y, w, h, r, col_lighten(a, 0.08f), a, b, col_darken(b, 0.35f));
    bool titled = title && w >= 90;
    float lh = titled ? h * 0.62f : h;
    if (!ds_logo(system_id, x + w * 0.14f, y + lh * 0.28f, w * 0.72f, lh * 0.44f, rgba(0xFFFFFF, 235), AL_CENTER))
        icon_system(s, x + w / 2, y + lh / 2, MIN(w, h) * 0.46f, rgba(0xFFFFFF, 225), b);
    if (titled) gfx_text_fit(title, x + w / 2, y + h - 12 - gfx_line_height(13, FW_BOLD), w - 16, 13, FW_BOLD, rgb(0xFFFFFF), AL_CENTER);
}

void ds_tile(const char *system_id, const char *name, int count, float x, float y, float w, float h, float focus) {
    const DsColors *c = ds();
    const SystemInfo *s = system_find(system_id);
    float grow = focus * 8;
    x -= grow / 2; w += grow; y -= focus * 6;
    float art = w * 0.82f;
    Color sc = rgb(s->color);
    if (focus > 0.01f) {
        if (c->shadow.a) gfx_shadow(x + 8, y + 14, w - 16, art - 8, R_LG, 22 * focus, col_alpha(c->shadow, focus * 1.4f));
        else gfx_shadow(x + 12, y + art - 30, w - 24, 30, 15, 30 * focus, col_alpha(sc, 0.22f * focus));
    }
    gfx_rrect(x, y, w, art, R_LG, c->surface);
    if (!dark()) gfx_rrect_stroke(x, y, w, art, R_LG, 1, c->stroke);
    /* system-colour glow rising from the bottom edge */
    float g = (dark() ? 0.30f : 0.20f) + focus * (dark() ? 0.30f : 0.18f);
    gfx_rrect_grad(x, y + art * 0.35f, w, art * 0.65f, R_LG, col_alpha(sc, 0), col_alpha(sc, 0), col_alpha(sc, g), col_alpha(rgb(s->color2), g));
    Color logo = dark() ? c->text : col_mix(c->text, sc, 0.0f);
    if (!ds_logo(system_id, x + w * 0.14f, y + art * 0.26f, w * 0.72f, art * 0.42f, logo, AL_CENTER))
        icon_system(s, x + w / 2, y + art / 2, art * 0.42f, logo, c->surface);
    ds_text_fit(TS_HEADLINE, name, x + w / 2, y + art + 14, w, focus > 0.5f ? c->text : c->text2, AL_CENTER);
    char n[24];
    snprintf(n, sizeof(n), "%d game%s", count, count == 1 ? "" : "s");
    ds_text(TS_FOOTNOTE, n, x + w / 2, y + art + 38, c->text3, AL_CENTER);
    if (focus > 0.5f) ds_focus_ring(x, y, w, art, R_LG);
    (void)h;
}

void ds_sheet(float x, float y, float w, float h) {
    gfx_shadow(x + 10, y + 18, w - 20, h - 10, R_XL, 36, dark() ? rgba(0, 190) : col_alpha(ds()->shadow, 2.2f));
    gfx_rrect(x, y, w, h, R_XL, ds()->surface);
}

void ds_scrim(float amount) { gfx_rect(0, 0, SCREEN_W, SCREEN_H, col_alpha(ds()->scrim, amount)); }

void ds_page_dots(float cx, float y, int n, int cur) {
    const DsColors *c = ds();
    float total = (n - 1) * 12 + 16, x = cx - total / 2;
    for (int i = 0; i < n; i++) {
        float w = i == cur ? 16 : 6;
        gfx_rrect(x, y, w, 6, 3, i == cur ? c->text : c->text3);
        x += w + 6;
    }
}

/* ------------------------------------------------------------------ feedback */
void ds_toast(float cx, float y, IconFn icon, Color tint, const char *text) {
    const DsColors *c = ds();
    float w = ds_text_w(TS_SUBHEAD, text) + 32 + (icon ? 26 : 0), h = 40, x = cx - w / 2;
    gfx_shadow(x + 6, y + 10, w - 12, h - 6, h / 2, 18, dark() ? rgba(0, 160) : col_alpha(c->shadow, 1.6f));
    gfx_rrect(x, y, w, h, h / 2, dark() ? c->surface3 : c->text);
    Color fg = dark() ? c->text : c->surface;
    float tx = x + 16;
    if (icon) { icon(tx + 9, y + h / 2, 18, dark() ? tint : col_lighten(tint, 0.6f)); tx += 26; }
    ds_text(TS_SUBHEAD, text, tx, y + (h - ds_line_h(TS_SUBHEAD)) / 2, fg, AL_LEFT);
}

void ds_empty(float cx, float y, float w, IconFn icon, const char *title, const char *line,
              const char *action, Button glyph) {
    const DsColors *c = ds();
    if (icon) icon(cx, y + 26, 52, c->text3);
    ds_text(TS_TITLE2, title, cx, y + 66, c->text, AL_CENTER);
    float lh = ds_wrap(TS_CALLOUT, line, cx - w / 2, y + 98, w, c->text2, AL_CENTER);
    if (action) {
        float bw = ds_text_w(TS_HEADLINE, action) + 44 + (glyph != BTN_COUNT ? 30 : 0);
        ds_button(cx - bw / 2, y + 114 + lh, bw, DS_BTN_M, DSB_SECONDARY, DS_FOCUSED, action, NULL, glyph);
    }
}

void ds_progress_dots(float cx, float y, int n, int active) {
    const DsColors *c = ds();
    float x = cx - (n * 14 - 6) / 2.0f;
    for (int i = 0; i < n; i++) gfx_circle(x + i * 14 + 4, y + 4, 4, i == active ? c->accent : col_alpha(c->text3, 0.5f));
}
