#include "icons.h"
#include "../common/util.h"

#include <math.h>
#include <string.h>

typedef enum { FORM_PORTRAIT, FORM_LANDSCAPE, FORM_PAD_ROUND, FORM_PAD_FLAT, FORM_PAD_BOOMERANG, FORM_JOYSTICK } Form;

static Form form_for(const char *id) {
    if (!strcmp(id, "gb") || !strcmp(id, "gbc") || !strcmp(id, "ngp")) return FORM_PORTRAIT;
    if (!strcmp(id, "gba") || !strcmp(id, "gg") || !strcmp(id, "ws")) return FORM_LANDSCAPE;
    if (!strcmp(id, "snes") || !strcmp(id, "pce")) return FORM_PAD_ROUND;
    if (!strcmp(id, "md")) return FORM_PAD_BOOMERANG;
    if (!strcmp(id, "a26")) return FORM_JOYSTICK;
    return FORM_PAD_FLAT; /* nes, sms */
}

static void dpad(float cx, float cy, float s, Color c) {
    float a = s * 0.34f, t = s * 0.12f;
    gfx_rrect(cx - a, cy - t, a * 2, t * 2, t * 0.4f, c);
    gfx_rrect(cx - t, cy - a, t * 2, a * 2, t * 0.4f, c);
}

void icon_system(const SystemInfo *sys, float cx, float cy, float s, Color body, Color detail) {
    switch (form_for(sys->id)) {
    case FORM_PORTRAIT: {
        float w = s * 0.62f, h = s * 0.96f, x = cx - w / 2, y = cy - h / 2;
        gfx_rrect(x, y, w, h, s * 0.08f, body);
        gfx_rrect(x + w - s * 0.16f, y + h - s * 0.2f, s * 0.16f, s * 0.2f, s * 0.12f, body); /* GB corner */
        gfx_rrect(x + w * 0.14f, y + h * 0.08f, w * 0.72f, h * 0.40f, s * 0.03f, detail);
        dpad(x + w * 0.30f, y + h * 0.70f, s * 0.26f, detail);
        gfx_circle(x + w * 0.66f, y + h * 0.73f, s * 0.05f, detail);
        gfx_circle(x + w * 0.80f, y + h * 0.66f, s * 0.05f, detail);
        break;
    }
    case FORM_LANDSCAPE: {
        float w = s * 1.0f, h = s * 0.58f, x = cx - w / 2, y = cy - h / 2;
        gfx_rrect(x, y, w, h, h * 0.42f, body);
        gfx_rrect(cx - w * 0.21f, y + h * 0.16f, w * 0.42f, h * 0.68f, s * 0.03f, detail);
        dpad(x + w * 0.15f, cy, s * 0.20f, detail);
        gfx_circle(x + w * 0.83f, cy - h * 0.10f, s * 0.042f, detail);
        gfx_circle(x + w * 0.91f, cy + h * 0.06f, s * 0.042f, detail);
        break;
    }
    case FORM_PAD_ROUND: case FORM_PAD_FLAT: {
        bool round = form_for(sys->id) == FORM_PAD_ROUND;
        float w = s * 1.0f, h = s * (round ? 0.50f : 0.44f), x = cx - w / 2, y = cy - h / 2;
        gfx_rrect(x, y, w, h, round ? h / 2 : s * 0.06f, body);
        dpad(x + w * 0.22f, cy, s * 0.24f, detail);
        if (round) { /* four face buttons in a diamond */
            float bx = x + w * 0.78f, r = s * 0.045f, d = s * 0.075f;
            gfx_circle(bx, cy - d, r, detail); gfx_circle(bx, cy + d, r, detail);
            gfx_circle(bx - d, cy, r, detail); gfx_circle(bx + d, cy, r, detail);
        } else {
            gfx_circle(x + w * 0.70f, cy + h * 0.08f, s * 0.06f, detail);
            gfx_circle(x + w * 0.84f, cy + h * 0.08f, s * 0.06f, detail);
            gfx_rrect(cx - s * 0.13f, cy + h * 0.06f, s * 0.1f, s * 0.04f, s * 0.02f, detail);
            gfx_rrect(cx + s * 0.02f, cy + h * 0.06f, s * 0.1f, s * 0.04f, s * 0.02f, detail);
        }
        break;
    }
    case FORM_PAD_BOOMERANG: {
        float w = s * 1.0f, h = s * 0.46f, x = cx - w / 2, y = cy - h * 0.62f;
        gfx_rrect(x, y, w, h, h * 0.45f, body);
        gfx_rrect(cx - w * 0.22f, y + h * 0.6f, w * 0.44f, h * 0.55f, h * 0.3f, body); /* lower grip */
        dpad(x + w * 0.22f, y + h * 0.5f, s * 0.22f, detail);
        for (int i = 0; i < 3; i++)
            gfx_circle(x + w * (0.64f + 0.11f * i), y + h * (0.62f - 0.08f * i), s * 0.045f, detail);
        break;
    }
    case FORM_JOYSTICK: {
        float w = s * 0.7f, h = s * 0.38f;
        gfx_rrect(cx - w / 2, cy + s * 0.08f, w, h, s * 0.06f, body);
        gfx_rrect(cx - s * 0.04f, cy - s * 0.32f, s * 0.08f, s * 0.44f, s * 0.04f, body);
        gfx_circle(cx, cy - s * 0.36f, s * 0.11f, body);
        gfx_circle(cx + w * 0.32f, cy + s * 0.16f, s * 0.05f, detail);
        break;
    }
    }
}

void icon_star(float cx, float cy, float s, Color c) {
    float r = s * 0.5f, px[10], py[10];
    for (int i = 0; i < 10; i++) {
        float a = -(float)M_PI / 2 + i * (float)M_PI / 5;
        float rr = (i & 1) ? r * 0.45f : r;
        px[i] = cx + cosf(a) * rr;
        py[i] = cy + sinf(a) * rr;
    }
    for (int i = 0; i < 10; i++) gfx_triangle(cx, cy, px[i], py[i], px[(i + 1) % 10], py[(i + 1) % 10], c);
}

void icon_heart(float cx, float cy, float s, Color c) {
    float r = s * 0.25f;
    gfx_circle(cx - r * 0.95f, cy - r * 0.55f, r, c);
    gfx_circle(cx + r * 0.95f, cy - r * 0.55f, r, c);
    gfx_triangle(cx - r * 1.9f, cy - r * 0.35f, cx + r * 1.9f, cy - r * 0.35f, cx, cy + s * 0.42f, c);
}

void icon_clock(float cx, float cy, float s, Color c) {
    float r = s * 0.45f, t = MAX(1.5f, s * 0.1f);
    gfx_ring(cx, cy, r, t, c);
    gfx_line(cx, cy, cx, cy - r * 0.55f, t, c);
    gfx_line(cx, cy, cx + r * 0.42f, cy + r * 0.2f, t, c);
}

void icon_calendar(float cx, float cy, float s, Color c) {
    float w = s * 0.86f, h = s * 0.8f, x = cx - w / 2, y = cy - h / 2 + s * 0.04f, t = MAX(1.5f, s * 0.1f);
    gfx_rrect_stroke(x, y, w, h, s * 0.14f, t, c);
    gfx_rect(x, y + h * 0.28f, w, t, c);
    gfx_rrect(x + w * 0.24f, y - s * 0.1f, t, s * 0.22f, t / 2, c);
    gfx_rrect(x + w * 0.76f - t, y - s * 0.1f, t, s * 0.22f, t / 2, c);
}

void icon_grid(float cx, float cy, float s, Color c) {
    float g = s * 0.1f, q = (s * 0.84f - g) / 2, x = cx - s * 0.42f, y = cy - s * 0.42f;
    for (int i = 0; i < 4; i++) gfx_rrect(x + (i % 2) * (q + g), y + (i / 2) * (q + g), q, q, q * 0.28f, c);
}

void icon_bookmark(float cx, float cy, float s, Color c) {
    float w = s * 0.6f, h = s * 0.84f, x = cx - w / 2, y = cy - h / 2, n = y + h * 0.72f;
    gfx_rrect(x, y, w, h * 0.74f, s * 0.08f, c);
    gfx_triangle(x, n - 1, cx, n - 1, x, y + h, c);        /* left tail */
    gfx_triangle(cx, n - 1, x + w, n - 1, x + w, y + h, c); /* right tail */
}

void icon_dots(float cx, float cy, float s, Color c) {
    float r = s * 0.1f;
    for (int i = -1; i <= 1; i++) gfx_circle(cx + i * s * 0.3f, cy, r, c);
}

void icon_chevron(float cx, float cy, float s, Color c, int dir) {
    float k = s * 0.28f, t = MAX(1.8f, s * 0.13f);
    if (dir == 0) { gfx_line(cx - k * 0.5f, cy - k, cx + k * 0.5f, cy, t, c); gfx_line(cx + k * 0.5f, cy, cx - k * 0.5f, cy + k, t, c); }
    else if (dir == 1) { gfx_line(cx + k * 0.5f, cy - k, cx - k * 0.5f, cy, t, c); gfx_line(cx - k * 0.5f, cy, cx + k * 0.5f, cy + k, t, c); }
    else { gfx_line(cx - k, cy - k * 0.5f, cx, cy + k * 0.5f, t, c); gfx_line(cx, cy + k * 0.5f, cx + k, cy - k * 0.5f, t, c); }
}

void icon_play(float cx, float cy, float s, Color c) {
    float k = s * 0.4f;
    gfx_triangle(cx - k * 0.7f, cy - k, cx - k * 0.7f, cy + k, cx + k, cy, c);
}

void icon_gear(float cx, float cy, float s, Color c) {
    float r = s * 0.3f;
    for (int i = 0; i < 8; i++) {
        float a = i * (float)M_PI / 4;
        gfx_line(cx + cosf(a) * r * 0.6f, cy + sinf(a) * r * 0.6f, cx + cosf(a) * r * 1.5f, cy + sinf(a) * r * 1.5f, s * 0.16f, c);
    }
    gfx_ring(cx, cy, r, s * 0.14f, c);
}

static float stroke_w(float s) { return MAX(1.6f, s * 0.11f); }

void icon_search(float cx, float cy, float s, Color c) {
    float r = s * 0.32f, t = stroke_w(s);
    gfx_ring(cx - s * 0.08f, cy - s * 0.08f, r, t, c);
    gfx_line(cx + s * 0.16f, cy + s * 0.16f, cx + s * 0.42f, cy + s * 0.42f, t * 1.2f, c);
}

void icon_info(float cx, float cy, float s, Color c) {
    float t = stroke_w(s);
    gfx_ring(cx, cy, s * 0.46f, t, c);
    gfx_circle(cx, cy - s * 0.2f, t * 0.75f, c);
    gfx_rrect(cx - t / 2, cy - s * 0.06f, t, s * 0.3f, t / 2, c);
}

void icon_sparkle(float cx, float cy, float s, Color c) {
    /* four-point star, outlined like the reference's insight label */
    float r = s * 0.5f, k = s * 0.13f, t = stroke_w(s) * 0.9f;
    float px[8] = { cx, cx + k, cx + r, cx + k, cx, cx - k, cx - r, cx - k };
    float py[8] = { cy - r, cy - k, cy, cy + k, cy + r, cy + k, cy, cy - k };
    for (int i = 0; i < 8; i++) gfx_line(px[i], py[i], px[(i + 1) % 8], py[(i + 1) % 8], t, c);
}

void icon_volume(float cx, float cy, float s, Color c) {
    float t = stroke_w(s);
    float x = cx - s * 0.42f;
    gfx_rrect(x, cy - s * 0.14f, s * 0.2f, s * 0.28f, 1.5f, c);
    gfx_triangle(x + s * 0.16f, cy - s * 0.14f, x + s * 0.42f, cy - s * 0.38f, x + s * 0.42f, cy + s * 0.38f, c);
    gfx_triangle(x + s * 0.16f, cy - s * 0.14f, x + s * 0.42f, cy + s * 0.38f, x + s * 0.16f, cy + s * 0.14f, c);
    /* sound waves */
    for (int i = 0; i < 2; i++) {
        float rr = s * (0.16f + 0.14f * i), ox = cx + s * 0.06f;
        for (int k = -2; k < 2; k++) {
            float a0 = k * 0.35f, a1 = (k + 1) * 0.35f;
            gfx_line(ox + cosf(a0) * rr, cy + sinf(a0) * rr, ox + cosf(a1) * rr, cy + sinf(a1) * rr, t * 0.9f, c);
        }
    }
}

void icon_moon(float cx, float cy, float s, Color c) {
    float R = s * 0.46f, bx = cx + R * 0.48f, by = cy - R * 0.3f, r2 = R * 0.82f;
    float px0 = 0, py0 = 0, qx0 = 0, qy0 = 0;
    const int N = 30;
    for (int i = 0; i <= N; i++) {
        float a = (float)M_PI * (0.08f + 1.84f * i / N) + 0.55f;
        float px = cx + cosf(a) * R, py = cy + sinf(a) * R;
        float dx = px - bx, dy = py - by, d = sqrtf(dx * dx + dy * dy);
        float qx = px, qy = py;
        if (d > r2) { qx = bx + dx / d * r2; qy = by + dy / d * r2; }
        if (i) { gfx_triangle(px0, py0, px, py, qx, qy, c); gfx_triangle(px0, py0, qx, qy, qx0, qy0, c); }
        px0 = px; py0 = py; qx0 = qx; qy0 = qy;
    }
}

void icon_gamepad(float cx, float cy, float s, Color c) {
    float w = s * 0.96f, h = s * 0.56f, t = stroke_w(s);
    gfx_rrect_stroke(cx - w / 2, cy - h / 2, w, h, h / 2, t, c);
    float dx = cx - w * 0.24f, k = s * 0.12f;
    gfx_line(dx - k, cy, dx + k, cy, t, c);
    gfx_line(dx, cy - k, dx, cy + k, t, c);
    gfx_circle(cx + w * 0.18f, cy + s * 0.04f, t * 0.8f, c);
    gfx_circle(cx + w * 0.30f, cy - s * 0.06f, t * 0.8f, c);
}

void icon_trophy(float cx, float cy, float s, Color c) {
    float t = stroke_w(s);
    float w = s * 0.5f, top = cy - s * 0.4f;
    gfx_rrect_stroke(cx - w / 2, top, w, s * 0.46f, s * 0.2f, t, c);
    gfx_rect(cx - w / 2, top, w, t, c);
    gfx_rrect(cx - t / 2, top + s * 0.44f, t, s * 0.16f, t / 2, c);
    gfx_rrect(cx - s * 0.2f, cy + s * 0.32f, s * 0.4f, t * 1.2f, t / 2, c);
    gfx_ring(cx - w / 2 - s * 0.05f, top + s * 0.14f, s * 0.1f, t * 0.9f, c);
    gfx_ring(cx + w / 2 + s * 0.05f, top + s * 0.14f, s * 0.1f, t * 0.9f, c);
}

void icon_display(float cx, float cy, float s, Color c) {
    float t = stroke_w(s), w = s * 0.9f, h = s * 0.58f;
    gfx_rrect_stroke(cx - w / 2, cy - h / 2 - s * 0.06f, w, h, s * 0.08f, t, c);
    gfx_rrect(cx - s * 0.18f, cy + h / 2 + s * 0.06f, s * 0.36f, t, t / 2, c);
}

void icon_trash(float cx, float cy, float s, Color c) {
    float t = stroke_w(s), w = s * 0.56f, h = s * 0.6f;
    gfx_rrect_stroke(cx - w / 2, cy - h / 2 + s * 0.12f, w, h, s * 0.08f, t, c);
    gfx_rect(cx - s * 0.38f, cy - s * 0.26f, s * 0.76f, t, c);
    gfx_rrect(cx - s * 0.1f, cy - s * 0.38f, s * 0.2f, t, t / 2, c);
}

void icon_star_o(float cx, float cy, float s, Color c) {
    float r = s * 0.5f, t = stroke_w(s), px[10], py[10];
    for (int i = 0; i < 10; i++) {
        float a = -(float)M_PI / 2 + i * (float)M_PI / 5, rr = (i & 1) ? r * 0.45f : r;
        px[i] = cx + cosf(a) * rr; py[i] = cy + sinf(a) * rr;
    }
    for (int i = 0; i < 10; i++) gfx_line(px[i], py[i], px[(i + 1) % 10], py[(i + 1) % 10], t, c);
}

void icon_heart_o(float cx, float cy, float s, Color c) {
    float t = stroke_w(s), r = s * 0.22f;
    float lx = cx - r * 0.95f, rx = cx + r * 0.95f, ty = cy - r * 0.5f;
    const int N = 10;
    for (int i = 0; i < N; i++) { /* two arcs over the top */
        float a0 = (float)M_PI * (0.85f + 1.15f * i / N), a1 = (float)M_PI * (0.85f + 1.15f * (i + 1) / N);
        gfx_line(lx + cosf(a0) * r, ty + sinf(a0) * r, lx + cosf(a1) * r, ty + sinf(a1) * r, t, c);
        float b0 = (float)M_PI * (1.0f + 1.15f * i / N) + 0.0f, b1 = (float)M_PI * (1.0f + 1.15f * (i + 1) / N);
        gfx_line(rx + cosf(b0) * r, ty + sinf(b0) * r, rx + cosf(b1) * r, ty + sinf(b1) * r, t, c);
    }
    gfx_line(lx - r * 0.98f, ty + r * 0.2f, cx, cy + s * 0.42f, t, c);
    gfx_line(rx + r * 0.98f, ty + r * 0.2f, cx, cy + s * 0.42f, t, c);
}

void icon_ff(float cx, float cy, float s, Color c) {
    float k = s * 0.32f, t = stroke_w(s);
    for (int i = 0; i < 2; i++) {
        float x0 = cx - k * 1.1f + i * k * 1.1f;
        gfx_line(x0, cy - k, x0 + k, cy, t, c); gfx_line(x0 + k, cy, x0, cy + k, t, c); gfx_line(x0, cy - k, x0, cy + k, t, c);
    }
}

void icon_gauge(float cx, float cy, float s, Color c) {
    float r = s * 0.44f, t = stroke_w(s);
    const int N = 12;
    for (int i = 0; i < N; i++) {
        float a0 = (float)M_PI * (1.0f + (float)i / N), a1 = (float)M_PI * (1.0f + (float)(i + 1) / N);
        gfx_line(cx + cosf(a0) * r, cy + s * 0.12f + sinf(a0) * r, cx + cosf(a1) * r, cy + s * 0.12f + sinf(a1) * r, t, c);
    }
    gfx_line(cx, cy + s * 0.12f, cx + r * 0.55f, cy + s * 0.12f - r * 0.55f, t, c);
    gfx_circle(cx, cy + s * 0.12f, t, c);
}

void icon_check(float cx, float cy, float s, Color c) {
    float t = stroke_w(s) * 1.2f;
    gfx_line(cx - s * 0.36f, cy, cx - s * 0.1f, cy + s * 0.26f, t, c);
    gfx_line(cx - s * 0.1f, cy + s * 0.26f, cx + s * 0.38f, cy - s * 0.28f, t, c);
}

void icon_warning(float cx, float cy, float s, Color c) {
    float t = stroke_w(s), h = s * 0.84f, w = s * 0.96f;
    float ty = cy - h * 0.55f, by = cy + h * 0.45f;
    gfx_line(cx, ty, cx + w / 2, by, t, c); gfx_line(cx + w / 2, by, cx - w / 2, by, t, c); gfx_line(cx - w / 2, by, cx, ty, t, c);
    gfx_rrect(cx - t / 2, cy - s * 0.14f, t, s * 0.26f, t / 2, c);
    gfx_circle(cx, cy + s * 0.24f, t * 0.7f, c);
}

void icon_folder(float cx, float cy, float s, Color c) {
    float t = stroke_w(s), w = s * 0.9f, h = s * 0.64f, x = cx - w / 2, y = cy - h / 2 + s * 0.04f;
    gfx_rrect_stroke(x, y, w, h, s * 0.08f, t, c);
    gfx_rrect(x, y - s * 0.1f, w * 0.4f, s * 0.14f, s * 0.05f, c);
}

void icon_restart(float cx, float cy, float s, Color c) {
    float r = s * 0.38f, t = stroke_w(s);
    const int N = 14;
    for (int i = 0; i < N; i++) {
        float a0 = (float)M_PI * (-0.35f + 1.7f * i / N), a1 = (float)M_PI * (-0.35f + 1.7f * (i + 1) / N);
        gfx_line(cx + cosf(a0) * r, cy + sinf(a0) * r, cx + cosf(a1) * r, cy + sinf(a1) * r, t, c);
    }
    float ax = cx + cosf((float)M_PI * -0.35f) * r, ay = cy + sinf((float)M_PI * -0.35f) * r;
    gfx_triangle(ax - s * 0.14f, ay - s * 0.02f, ax + s * 0.12f, ay - s * 0.06f, ax, ay + s * 0.16f, c);
}
