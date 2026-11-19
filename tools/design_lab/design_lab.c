/* design_lab - renders the Crescent design system specimen pages to PNG, Night and Day.
 *
 *   ./build/design_lab out_dir          ->  out_dir/{dark,light}_<n>_<name>.png
 *   ./build/design_lab out_dir motion   ->  frames for the focus-motion GIF
 *
 * Uses the real renderer (src/ui/gfx.c + ds.c), so what you see is what the Vita draws. */
#include "../../src/common/paths.h"
#include "../../src/common/systems.h"
#include "../../src/common/util.h"
#include "../../src/platform/platform.h"
#include "../../src/ui/ds.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

static const DsColors *C;
static void bg(void) { C = ds(); gfx_rect(0, 0, SCREEN_W, SCREEN_H, C->bg); }

static void spec_title(const char *t, const char *sub) {
    ds_text(TS_LARGE_TITLE, t, DS_MARGIN, 22, C->text, AL_LEFT);
    ds_text(TS_FOOTNOTE, sub, SCREEN_W - DS_MARGIN, 38, C->text3, AL_RIGHT);
}

static void cap(float x, float y, const char *t) { ds_text(TS_FOOTNOTE, t, x, y, C->text3, AL_LEFT); }

static const char *k_tabs[] = { "Library", "Systems", "Favorites", "Settings" };

static void top_bar(int tab) {
    ds_tabs(DS_MARGIN, 26, k_tabs, 4, tab, false);
    ds_status(SCREEN_W - DS_MARGIN, 30);
}

/* ------------------------------------------------------------- 1. type + colour */
static void page_type(void) {
    bg();
    spec_title("Type & colour", ds_mode() == DS_DARK ? "Night · moonlight gold" : "Day · forest green");
    float x = DS_MARGIN, y = 84, w = 520, mx = x + w - 22;
    ds_card(x, y, w, 420, R_LG);
    struct { TextStyle s; const char *sample, *meta; } rows[] = {
        { TS_LARGE_TITLE, "Library", "Large title · 34 Bold" },
        { TS_TITLE, "Super Boss Gaiden", "Title · 24 Bold" },
        { TS_TITLE2, "Recently played", "Title 2 · 20 Semibold" },
        { TS_HEADLINE, "Resume", "Headline · 17 Semibold" },
        { TS_BODY, "Save state on exit", "Body · 17 Regular" },
        { TS_CALLOUT, "Writes a resume point when you leave.", "Callout · 15 Regular" },
        { TS_SUBHEAD, "Display", "Subhead · 15 Semibold" },
        { TS_FOOTNOTE, "Game Boy · 2 h 14 min · Yesterday", "Footnote · 13 Regular" },
        { TS_CAPTION, "NEW", "Caption · 12 Semibold" },
    };
    float ry = y + 18;
    for (size_t i = 0; i < ARRAY_LEN(rows); i++) {
        ds_text(rows[i].s, rows[i].sample, x + 22, ry, rows[i].s == TS_SUBHEAD ? C->text2 : C->text, AL_LEFT);
        ds_text(TS_FOOTNOTE, rows[i].meta, mx, ry + ds_line_h(rows[i].s) - ds_line_h(TS_FOOTNOTE) - 2, C->text3, AL_RIGHT);
        ry += ds_line_h(rows[i].s) + 12;
        if (i < ARRAY_LEN(rows) - 1) gfx_rect(x + 22, ry - 7, w - 44, 1, C->separator);
    }
    float sx = 588, sw = SCREEN_W - DS_MARGIN - sx;
    ds_section_header(sx - 4, 90, "Colour roles");
    struct { const char *name; Color col; } sw_[] = {
        { "bg", C->bg }, { "surface", C->surface }, { "surface 2", C->surface2 }, { "surface 3", C->surface3 },
        { "text", C->text }, { "text 2", C->text2 }, { "text 3", C->text3 }, { "accent", C->accent },
        { "success", C->success }, { "warning", C->warning }, { "danger", C->danger }, { "focus", C->focus },
    };
    float cw = (sw - 20) / 3, chh = 38;
    for (size_t i = 0; i < ARRAY_LEN(sw_); i++) {
        float px = sx + (i % 3) * (cw + 10), py = 116 + (i / 3) * (chh + 26);
        gfx_rrect(px, py, cw, chh, R_SM, sw_[i].col);
        gfx_rrect_stroke(px, py, cw, chh, R_SM, 1, C->separator);
        ds_text(TS_FOOTNOTE, sw_[i].name, px + 2, py + chh + 4, C->text2, AL_LEFT);
    }
    ds_section_header(sx - 4, 380, "System logos");
    cap(sx, 402, "Monochrome, tinted to the text colour.");
    const char *ids[] = { "nes", "snes", "gb", "gba", "md", "gg" };
    for (int i = 0; i < 6; i++) ds_logo(ids[i], sx + (i % 3) * (cw + 10), 430 + (i / 3) * 38, cw, 26, C->text, AL_CENTER);
}

/* ------------------------------------------------------------- 2. controls */
static void page_controls(void) {
    bg();
    spec_title("Controls", "Focus = ring + lift · selected = underline");
    const char *names[] = { "Primary", "Secondary", "Destructive", "Ghost" };
    const char *labels[] = { "Resume", "Options", "Start over", "Not now" };
    Button glyphs[] = { BTN_CROSS, BTN_TRIANGLE, BTN_COUNT, BTN_COUNT };
    float x0 = DS_MARGIN, y0 = 84;
    cap(x0 + 96, y0, "Default");
    cap(x0 + 256, y0, "Focused");
    cap(x0 + 416, y0, "Disabled");
    for (int k = 0; k < 4; k++) {
        float y = y0 + 24 + k * 62;
        ds_text(TS_FOOTNOTE, names[k], x0, y + 15, C->text2, AL_LEFT);
        for (int st = 0; st < 3; st++)
            ds_button(x0 + 96 + st * 160, y, 0, DS_BTN_L - 4, (DsButton)k, (DsState)st, labels[k], k == 2 ? icon_restart : NULL, glyphs[k]);
    }
    float sy = y0 + 24 + 4 * 62 + 4;
    cap(x0, sy + 12, "Sizes");
    float bx = x0 + 96;
    bx += ds_button(bx, sy, 0, DS_BTN_L, DSB_PRIMARY, DS_DEFAULT, "Large", NULL, BTN_COUNT) + 12;
    bx += ds_button(bx, sy + 4, 0, DS_BTN_M, DSB_PRIMARY, DS_DEFAULT, "Medium", NULL, BTN_COUNT) + 12;
    ds_button(bx, sy + 8, 0, DS_BTN_S, DSB_PRIMARY, DS_DEFAULT, "Small", NULL, BTN_COUNT);

    float rx = 612;
    cap(rx, y0, "Toggles");
    ds_toggle(rx, y0 + 24, true, DS_DEFAULT);
    ds_toggle(rx + 64, y0 + 24, false, DS_DEFAULT);
    ds_toggle(rx + 128, y0 + 24, true, DS_FOCUSED);
    cap(rx + 210, y0, "Badges");
    ds_badge(rx + 230, y0 + 39, "NEW", C->accent, C->on_accent);
    ds_badge(rx + 274, y0 + 39, "+27", C->surface3, C->text);

    cap(rx, y0 + 80, "Filter chips");
    float cx = rx;
    cx += ds_chip(cx, y0 + 102, "All", true, DS_DEFAULT) + 8;
    cx += ds_chip(cx, y0 + 102, "Favorites", false, DS_DEFAULT) + 8;
    ds_chip(cx, y0 + 102, "Game Boy", false, DS_FOCUSED);

    cap(rx, y0 + 162, "Icon buttons");
    ds_icon_button(rx + 20, y0 + 202, 40, icon_search, DS_DEFAULT);
    ds_icon_button(rx + 74, y0 + 202, 40, icon_heart_o, DS_DEFAULT);
    ds_icon_button(rx + 128, y0 + 202, 40, icon_gear, DS_FOCUSED);

    cap(rx, y0 + 248, "Page dots · progress");
    ds_page_dots(rx + 30, y0 + 276, 4, 1);
    ds_progress_dots(rx + 130, y0 + 275, 4, 2);

    cap(x0, 434, "Tabs (L / R to switch)");
    ds_tabs(x0, 458, k_tabs, 4, 0, false);
    float hx = SCREEN_W - DS_MARGIN;
    ds_hint(&hx, 512, BTN_CIRCLE, BTN_COUNT, "Back");
    ds_hint(&hx, 512, BTN_CROSS, BTN_COUNT, "Select");
}

/* ------------------------------------------------------------- 3. surfaces */
static void page_surfaces(void) {
    bg();
    spec_title("Surfaces", "Grouped lists · facts · covers");
    float x = DS_MARGIN, w = 440, y = 86;
    ds_section_header(x, y, "Display");
    DsRow disp[] = {
        { icon_display, "Aspect ratio", "Core provided", ROW_CHEVRON },
        { icon_grid, "Filter", "Sharp bilinear", ROW_CHEVRON },
        { icon_gauge, "Show FPS", NULL, ROW_TOGGLE, false },
    };
    y += 26;
    y += ds_group(x, y, w, disp, 3, 1) + 22;
    ds_section_header(x, y, "Play");
    DsRow play[] = {
        { icon_ff, "Fast-forward speed", "3x", ROW_CHEVRON },
        { icon_volume, "Sound", NULL, ROW_TOGGLE, true },
    };
    y += 26;
    ds_group(x, y, w, play, 2, -1);

    float rx = 516, rw = SCREEN_W - DS_MARGIN - rx;
    ds_card(rx, 86, rw, 204, R_LG);
    ds_cover("gba", NULL, rx + 20, 106, 100, 100, R_MD);
    ds_text_fit(TS_TITLE, "Anguna", rx + 136, 110, rw - 156, C->text, AL_LEFT);
    ds_text(TS_CALLOUT, "Game Boy Advance · World", rx + 136, 144, C->text2, AL_LEFT);
    ds_fact(rx + 20, 224, 120, "Played", "2 h 14 min", icon_clock, AL_LEFT);
    ds_fact(rx + 156, 224, 120, "Last played", "Yesterday", NULL, AL_LEFT);
    ds_fact(rx + rw - 140, 224, 120, "Resume point", "Saved", NULL, AL_RIGHT);

    ds_section_header(rx - 4, 314, "Recently played");
    const char *ids[] = { "gba", "gb", "nes" };
    const char *titles[] = { "Anguna", "Tobu Tobu Girl", "Micro Mages" };
    const char *meta[] = { "Today", "Yesterday", "3 d ago" };
    for (int i = 0; i < 3; i++) {
        float cx = rx + i * 138;
        ds_cover(ids[i], NULL, cx, 342, 124, 124, R_MD);
        ds_text_fit(TS_SUBHEAD, titles[i], cx, 474, 124, C->text, AL_LEFT);
        ds_text(TS_FOOTNOTE, meta[i], cx, 494, C->text3, AL_LEFT);
    }
}

/* ------------------------------------------------------------- 4. library tab */
static void draw_library(bool focus_hero) {
    bg();
    top_bar(0);
    float x = DS_MARGIN, y = 78, w = SCREEN_W - 2 * DS_MARGIN, h = 214;
    ds_card(x, y, w, h, R_LG);
    const SystemInfo *gba = system_find("gba");
    float a = ds_mode() == DS_LIGHT ? 0.20f : 0.42f;
    gfx_rrect_grad(x, y, w * 0.65f, h, R_LG, col_alpha(rgb(gba->color), a), col_alpha(rgb(gba->color), 0),
                   col_alpha(rgb(gba->color2), a * 0.8f), col_alpha(rgb(gba->color), 0));
    ds_cover("gba", NULL, x + 22, y + 22, 150, h - 44, R_MD);
    float tx = x + 198;
    ds_text(TS_TITLE, "Anguna", tx, y + 26, C->text, AL_LEFT);
    ds_text(TS_CALLOUT, "Game Boy Advance · 2 h 14 min played", tx, y + 60, C->text2, AL_LEFT);
    ds_info_strip(tx, y + 92, 290, 36, icon_bookmark, "Resume point · 2 hours ago", C->accent);
    float bx = tx;
    bx += ds_button(bx, y + h - 22 - DS_BTN_L, 0, DS_BTN_L, DSB_PRIMARY, focus_hero ? DS_FOCUSED : DS_DEFAULT, "Resume", NULL, BTN_CROSS) + 14;
    ds_button(bx, y + h - 22 - DS_BTN_L, 0, DS_BTN_L, DSB_SECONDARY, DS_DEFAULT, "Options", NULL, BTN_TRIANGLE);

    ds_text(TS_TITLE2, "Recently played", x, 314, C->text, AL_LEFT);
    const char *ids[] = { "gb", "nes", "snes", "md", "gbc", "sms" };
    const char *titles[] = { "Tobu Tobu Girl", "Micro Mages", "Super Boss Gaiden", "Xeno Crisis", "Black Castle", "Silver Valley" };
    const char *meta[] = { "Yesterday", "2 d ago", "4 d ago", "1 wk ago", "2 wk ago", "1 mo ago" };
    for (int i = 0; i < 6; i++) {
        float cx = x + i * 148;
        ds_cover(ids[i], NULL, cx, 346, 132, 102, R_MD);
        ds_text_fit(TS_SUBHEAD, titles[i], cx, 456, 132, C->text, AL_LEFT);
        ds_text(TS_FOOTNOTE, meta[i], cx, 476, C->text3, AL_LEFT);
    }
    float hx = SCREEN_W - DS_MARGIN;
    ds_hint(&hx, 516, BTN_TRIANGLE, BTN_COUNT, "Options");
    ds_hint(&hx, 516, BTN_CROSS, BTN_COUNT, "Resume");
    ds_hint(&hx, 516, BTN_L, BTN_R, "Switch tab");
}
static void page_library(void) { draw_library(true); }

/* ------------------------------------------------------------- 5. systems tab */
static const char *k_ids[] = { "nes", "snes", "gb", "gba", "md" };
static const char *k_names[] = { "NES", "Super NES", "Game Boy", "Game Boy Advance", "Mega Drive" };
static const int k_counts[] = { 7, 3, 6, 8, 2 };

static void systems_frame(float f1, float f2, const char *detail) {
    bg();
    top_bar(1);
    float tw = 186, gap = 32, x0 = DS_MARGIN + 6;
    for (int i = 0; i < 5; i++) {
        float x = x0 + i * (tw + gap);
        if (x > SCREEN_W) break;
        ds_tile(k_ids[i], k_names[i], k_counts[i], x, 112, tw, tw, i == 1 ? f1 : i == 2 ? f2 : 0);
    }
    ds_page_dots(SCREEN_W / 2, 404, 3, 0);
    ds_text(TS_CALLOUT, detail, SCREEN_W / 2, 428, C->text2, AL_CENTER);
    float hx = SCREEN_W - DS_MARGIN;
    ds_hint(&hx, 516, BTN_TRIANGLE, BTN_COUNT, "System settings");
    ds_hint(&hx, 516, BTN_CROSS, BTN_COUNT, "Open");
    ds_hint(&hx, 516, BTN_L, BTN_R, "Switch tab");
}
static void page_systems(void) { systems_frame(0, 1, "Last played Tobu Tobu Girl · Gambatte"); }

/* ------------------------------------------------------------- 6. game sheet */
static void page_sheet(void) {
    draw_library(false);
    ds_scrim(1);
    float w = 460, h = 480, x = (SCREEN_W - w) / 2, y = (SCREEN_H - h) / 2;
    ds_sheet(x, y, w, h);
    ds_cover("snes", NULL, x + 28, y + 28, 84, 84, R_MD);
    ds_text_fit(TS_TITLE, "Super Boss Gaiden", x + 130, y + 36, w - 158, C->text, AL_LEFT);
    ds_text(TS_CALLOUT, "Super Nintendo · 3 h 20 min played", x + 130, y + 70, C->text2, AL_LEFT);
    ds_info_strip(x + 28, y + 132, w - 56, 38, icon_bookmark, "Resume point · yesterday, World 3-2", C->accent);
    ds_button(x + 28, y + 186, w - 56, DS_BTN_L, DSB_PRIMARY, DS_DEFAULT, "Resume", NULL, BTN_CROSS);
    DsRow rows[] = {
        { icon_heart_o, "Add to favorites", NULL, ROW_NONE },
        { icon_gamepad, "Emulator", "Snes9x 2010", ROW_CHEVRON },
        { icon_gear, "System settings", NULL, ROW_CHEVRON },
        { icon_restart, "Start over", NULL, ROW_NONE, false, true },
    };
    ds_group(x + 28, y + 252, w - 56, rows, 4, 3);
    float hx = x + w - 28;
    ds_hint(&hx, y + h - 2 + 400, BTN_CIRCLE, BTN_COUNT, "Close"); /* offscreen: hints live in the page footer */
    hx = SCREEN_W - DS_MARGIN;
}

/* ------------------------------------------------------------- 7. feedback */
static void page_feedback(void) {
    bg();
    spec_title("Feedback", "Toasts · empty states · loading");
    float cw = 272, gap = 32, x0 = DS_MARGIN, y = 92, h = 400;
    ds_card(x0, y, cw, h, R_LG);
    ds_section_header(x0 + 16, y + 20, "Toasts");
    ds_toast(x0 + cw / 2, y + 60, icon_check, C->success, "State saved to slot 1");
    ds_toast(x0 + cw / 2, y + 116, icon_bookmark, C->accent, "Resumed where you left off");
    ds_toast(x0 + cw / 2, y + 172, icon_warning, C->danger, "Couldn't save the state");
    ds_wrap(TS_FOOTNOTE, "Top centre, 2.2 s, never blocks input. Errors that need a decision use a sheet instead.",
            x0 + 20, y + 236, cw - 40, C->text3, AL_LEFT);
    float x1 = x0 + cw + gap;
    ds_card(x1, y, cw, h, R_LG);
    ds_empty(x1 + cw / 2, y + 56, cw - 48, icon_star_o, "No favorites yet",
             "Press Square on any game to keep it here.", "Browse systems", BTN_CROSS);
    float x2 = x1 + cw + gap;
    ds_card(x2, y, cw, h, R_LG);
    ds_cover("snes", NULL, x2 + (cw - 120) / 2, y + 50, 120, 120, R_LG);
    ds_text(TS_FOOTNOTE, "Starting", x2 + cw / 2, y + 194, C->text3, AL_CENTER);
    ds_text_fit(TS_TITLE, "Super Boss Gaiden", x2 + cw / 2, y + 214, cw - 32, C->text, AL_CENTER);
    ds_progress_dots(x2 + cw / 2, y + 262, 4, 1);
    ds_text(TS_FOOTNOTE, "Loading your resume point", x2 + cw / 2, y + 288, C->text3, AL_CENTER);
}

/* ------------------------------------------------------------- 8. decisions */
static void page_decisions(void) {
    draw_library(false);
    ds_scrim(1);
    float w = 400, h = 300, gap = 40, x0 = (SCREEN_W - 2 * w - gap) / 2, y = (SCREEN_H - h) / 2;
    ds_sheet(x0, y, w, h);
    icon_warning(x0 + w / 2, y + 46, 40, C->danger);
    ds_text(TS_TITLE, "Start over?", x0 + w / 2, y + 80, C->text, AL_CENTER);
    ds_wrap(TS_CALLOUT, "Your resume point from yesterday is kept as a backup in slot 0. Your next exit saves a new one.",
            x0 + 32, y + 120, w - 64, C->text2, AL_CENTER);
    float bw = (w - 64 - 12) / 2, by = y + h - 28 - DS_BTN_L;
    ds_button(x0 + 32, by, bw, DS_BTN_L, DSB_SECONDARY, DS_FOCUSED, "Cancel", NULL, BTN_COUNT);
    ds_button(x0 + 32 + bw + 12, by, bw, DS_BTN_L, DSB_DESTRUCTIVE, DS_DEFAULT, "Start over", NULL, BTN_COUNT);
    float x1 = x0 + w + gap;
    ds_sheet(x1, y, w, h);
    icon_warning(x1 + w / 2, y + 46, 40, C->warning);
    ds_text(TS_TITLE, "This game didn't start", x1 + w / 2, y + 80, C->text, AL_CENTER);
    ds_wrap(TS_CALLOUT, "The file may be damaged, or the game needs a BIOS file in the system folder.",
            x1 + 32, y + 120, w - 64, C->text2, AL_CENTER);
    ds_text(TS_FOOTNOTE, "Emulator: Snes9x 2010", x1 + w / 2, y + 174, C->text3, AL_CENTER);
    ds_button(x1 + 32, by, bw, DS_BTN_L, DSB_SECONDARY, DS_DEFAULT, "Back", NULL, BTN_COUNT);
    ds_button(x1 + 32 + bw + 12, by, bw, DS_BTN_L, DSB_PRIMARY, DS_FOCUSED, "Try another", NULL, BTN_COUNT);
}

/* ------------------------------------------------------------- motion */
static float ease_out_back(float u) {
    u = u < 0 ? 0 : u > 1 ? 1 : u;
    const float c1 = 1.1f, c3 = c1 + 1;
    return 1 + c3 * (u - 1) * (u - 1) * (u - 1) + c1 * (u - 1) * (u - 1);
}
static float ease_out_expo(float u) { u = u < 0 ? 0 : u > 1 ? 1 : u; return u >= 1 ? 1 : 1 - powf(2, -10 * u); }

static void frame_systems_motion(float t) {
    float t0 = 0.5f, u = (t - t0) / 0.18f;
    float f_from = t < t0 ? 1 : 1 - ease_out_expo(u), f_to = t < t0 ? 0 : ease_out_back(u);
    systems_frame(f_from, f_to, t < t0 + 0.09f ? "Last played Super Boss Gaiden · Snes9x 2010"
                                               : "Last played Tobu Tobu Girl · Gambatte");
}

static void save(SDL_Renderer *r, const char *dir, const char *mode, int n, const char *name) {
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, SCREEN_W, SCREEN_H, 32, SDL_PIXELFORMAT_ABGR8888);
    SDL_RenderReadPixels(r, NULL, SDL_PIXELFORMAT_ABGR8888, s->pixels, s->pitch);
    char p[PATH_MAX_LEN];
    snprintf(p, sizeof(p), "%s/%s_%d_%s.png", dir, mode, n, name);
    stbi_write_png(p, SCREEN_W, SCREEN_H, 4, s->pixels, s->pitch);
    SDL_FreeSurface(s);
    printf("%s\n", p);
}

int main(int argc, char **argv) {
    const char *out = argc > 1 ? argv[1] : ".";
    setenv("CRESCENT_SHOT", "1", 1); /* no HiDPI: pixels map 1:1 */
    paths_init(argv[0]);
    Platform plat;
    if (!plat_init(&plat, "Crescent design lab")) return 1;
    if (!gfx_init(plat.renderer)) return 1;
    bool motion = argc > 2 && !strcmp(argv[2], "motion");
    struct { const char *name; void (*fn)(void); } pages[] = {
        { "type", page_type }, { "controls", page_controls }, { "surfaces", page_surfaces },
        { "library", page_library }, { "systems", page_systems }, { "sheet", page_sheet },
        { "feedback", page_feedback }, { "decisions", page_decisions },
    };
    for (int m = 0; m < 2; m++) {
        ds_set_mode(m == 0 ? DS_DARK : DS_LIGHT);
        if (motion) {
            for (int f = -1; f < 45; f++) { /* 1.5 s at 30 fps; frame -1 warms the caches */
                gfx_begin_frame();
                frame_systems_motion(f < 0 ? 0 : f / 30.0f);
                if (f >= 0) {
                    char name[32];
                    snprintf(name, sizeof(name), "motion_%03d", f);
                    save(plat.renderer, out, m == 0 ? "dark" : "light", 0, name);
                }
                SDL_RenderPresent(plat.renderer);
            }
            continue;
        }
        for (size_t i = 0; i < ARRAY_LEN(pages); i++) {
            for (int pass = 0; pass < 2; pass++) {
                gfx_begin_frame();
                pages[i].fn();
                if (pass) save(plat.renderer, out, m == 0 ? "dark" : "light", (int)i + 1, pages[i].name);
                SDL_RenderPresent(plat.renderer);
            }
        }
    }
    ds_logos_free();
    gfx_shutdown();
    plat_shutdown(&plat);
    return 0;
}
