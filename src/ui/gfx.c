#include "gfx.h"
#include "../common/paths.h"
#include "../common/util.h"

#include <SDL_ttf.h>
#include <math.h>
#include <string.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#include "stb_image.h"

static SDL_Renderer *R;

/* ---------- colour ---------- */
Color col_alpha(Color c, float a) { c.a = (uint8_t)CLAMP(c.a * a, 0, 255); return c; }
Color col_mix(Color a, Color b, float t) {
    Color c = { (uint8_t)(a.r + (b.r - a.r) * t), (uint8_t)(a.g + (b.g - a.g) * t),
                (uint8_t)(a.b + (b.b - a.b) * t), (uint8_t)(a.a + (b.a - a.a) * t) };
    return c;
}
Color col_lighten(Color c, float t) { Color w = { 255, 255, 255, c.a }; return col_mix(c, w, t); }
Color col_darken(Color c, float t) { Color k = { 0, 0, 0, c.a }; return col_mix(c, k, t); }

/* ---------- geometry buffer ---------- */
#define MAX_V 4096
#define MAX_I 12288
static SDL_Vertex V[MAX_V];
static int I[MAX_I];
static int nv, ni;

static inline SDL_Color sc(Color c) { SDL_Color s = { c.r, c.g, c.b, c.a }; return s; }

static int vtx(float x, float y, Color c, float u, float v) {
    if (nv >= MAX_V) return nv - 1;
    V[nv].position.x = x; V[nv].position.y = y;
    V[nv].color = sc(c);
    V[nv].tex_coord.x = u; V[nv].tex_coord.y = v;
    return nv++;
}
static void tri(int a, int b, int c) {
    if (ni + 3 > MAX_I) return;
    I[ni++] = a; I[ni++] = b; I[ni++] = c;
}
static void flush(SDL_Texture *t) {
    if (ni) SDL_RenderGeometry(R, t, V, nv, I, ni);
    nv = ni = 0;
}

static int corner_segments(float r) { return CLAMP((int)(r * 0.6f), 2, 14); }

/* Emits the outline points of a rounded rect (clockwise, starting top-left arc). */
static int rrect_points(float x, float y, float w, float h, float r, float *px, float *py, int max) {
    r = MIN(r, MIN(w, h) * 0.5f);
    if (r < 0.5f) {
        px[0] = x; py[0] = y; px[1] = x + w; py[1] = y; px[2] = x + w; py[2] = y + h; px[3] = x; py[3] = y + h;
        return 4;
    }
    int seg = corner_segments(r), n = 0;
    const float cx[4] = { x + r, x + w - r, x + w - r, x + r };
    const float cy[4] = { y + r, y + r, y + h - r, y + h - r };
    for (int c = 0; c < 4; c++) {
        float a0 = (float)M_PI * (1.0f + 0.5f * c);
        for (int i = 0; i <= seg && n < max; i++) {
            float a = a0 + (float)M_PI * 0.5f * i / seg;
            px[n] = cx[c] + cosf(a) * r;
            py[n] = cy[c] + sinf(a) * r;
            n++;
        }
    }
    return n;
}

static Color bilerp(Color tl, Color tr, Color bl, Color br, float u, float v) {
    return col_mix(col_mix(tl, tr, u), col_mix(bl, br, u), v);
}

void gfx_rrect_grad(float x, float y, float w, float h, float r, Color tl, Color tr, Color bl, Color br) {
    if (w <= 0 || h <= 0) return;
    float px[64], py[64];
    int n = rrect_points(x, y, w, h, r, px, py, 64);
    int c = vtx(x + w * 0.5f, y + h * 0.5f, bilerp(tl, tr, bl, br, 0.5f, 0.5f), 0, 0);
    int first = nv;
    for (int i = 0; i < n; i++)
        vtx(px[i], py[i], bilerp(tl, tr, bl, br, (px[i] - x) / w, (py[i] - y) / h), 0, 0);
    for (int i = 0; i < n; i++) tri(c, first + i, first + (i + 1) % n);
    flush(NULL);
}

void gfx_rrect(float x, float y, float w, float h, float r, Color c) { gfx_rrect_grad(x, y, w, h, r, c, c, c, c); }

void gfx_rect(float x, float y, float w, float h, Color c) {
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(R, c.r, c.g, c.b, c.a);
    SDL_FRect fr = { x, y, w, h };
    SDL_RenderFillRectF(R, &fr);
}

void gfx_clear(Color c) {
    SDL_SetRenderDrawColor(R, c.r, c.g, c.b, 255);
    SDL_RenderClear(R);
}

/* A band between two concentric rounded rects with independent colours: used for strokes and
 * for soft shadows (inner opaque, outer transparent). */
static void rrect_band(float x, float y, float w, float h, float r, float grow_in, float grow_out,
                       Color cin, Color cout) {
    float ax[64], ay[64], bx[64], by[64];
    int n = rrect_points(x - grow_in, y - grow_in, w + 2 * grow_in, h + 2 * grow_in, r + grow_in, ax, ay, 64);
    int m = rrect_points(x - grow_out, y - grow_out, w + 2 * grow_out, h + 2 * grow_out, r + grow_out, bx, by, 64);
    if (n != m) { /* radius clamp changed segment count; fall back to scaled copy */
        m = n;
        float cxm = x + w * 0.5f, cym = y + h * 0.5f;
        float sx = (w * 0.5f + grow_out) / MAX(w * 0.5f + grow_in, 0.01f);
        float sy = (h * 0.5f + grow_out) / MAX(h * 0.5f + grow_in, 0.01f);
        for (int i = 0; i < n; i++) { bx[i] = cxm + (ax[i] - cxm) * sx; by[i] = cym + (ay[i] - cym) * sy; }
    }
    int a0 = nv;
    for (int i = 0; i < n; i++) vtx(ax[i], ay[i], cin, 0, 0);
    int b0 = nv;
    for (int i = 0; i < n; i++) vtx(bx[i], by[i], cout, 0, 0);
    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n;
        tri(a0 + i, b0 + i, b0 + j);
        tri(a0 + i, b0 + j, a0 + j);
    }
    flush(NULL);
}

void gfx_rrect_stroke(float x, float y, float w, float h, float r, float t, Color c) {
    rrect_band(x, y, w, h, r, -t, 0, c, c);
}

void gfx_shadow(float x, float y, float w, float h, float r, float blur, Color c) {
    gfx_rrect(x, y, w, h, r, c);
    rrect_band(x, y, w, h, r, 0, blur, c, col_alpha(c, 0));
}

void gfx_circle(float cx, float cy, float r, Color c) { gfx_rrect(cx - r, cy - r, 2 * r, 2 * r, r, c); }
void gfx_ring(float cx, float cy, float r, float t, Color c) { gfx_rrect_stroke(cx - r, cy - r, 2 * r, 2 * r, r, t, c); }

void gfx_line(float x0, float y0, float x1, float y1, float t, Color c) {
    float dx = x1 - x0, dy = y1 - y0, l = sqrtf(dx * dx + dy * dy);
    if (l < 0.001f) return;
    float nx = -dy / l * t * 0.5f, ny = dx / l * t * 0.5f;
    int a = vtx(x0 + nx, y0 + ny, c, 0, 0), b = vtx(x1 + nx, y1 + ny, c, 0, 0);
    int d = vtx(x1 - nx, y1 - ny, c, 0, 0), e = vtx(x0 - nx, y0 - ny, c, 0, 0);
    tri(a, b, d); tri(a, d, e);
    flush(NULL);
}

void gfx_triangle(float x0, float y0, float x1, float y1, float x2, float y2, Color c) {
    tri(vtx(x0, y0, c, 0, 0), vtx(x1, y1, c, 0, 0), vtx(x2, y2, c, 0, 0));
    flush(NULL);
}

/* ---------- text ---------- */
#define FONT_SIZES 48
static TTF_Font *g_fonts[FW_COUNT][FONT_SIZES + 1];
static char g_font_path[FW_COUNT][PATH_MAX_LEN];

typedef struct TextEntry {
    uint32_t hash;
    SDL_Texture *tex;
    int w, h;
    uint32_t used;
} TextEntry;
#define TEXT_CACHE 384
static TextEntry g_text[TEXT_CACHE];
static uint32_t g_frame;

static TTF_Font *font(int size, FontWeight w) {
    size = CLAMP(size, 6, FONT_SIZES);
    if (!g_fonts[w][size]) {
        g_fonts[w][size] = TTF_OpenFont(g_font_path[w], size);
        if (!g_fonts[w][size]) LOG("font %s: %s", g_font_path[w], TTF_GetError());
        else TTF_SetFontHinting(g_fonts[w][size], TTF_HINTING_LIGHT);
    }
    return g_fonts[w][size];
}

static TextEntry *text_entry(const char *s, int size, FontWeight w) {
    if (!s || !*s) return NULL;
    uint32_t h = fnv1a(s, strlen(s)) ^ ((uint32_t)size * 2654435761u) ^ ((uint32_t)w << 29);
    int oldest = 0;
    for (int i = 0; i < TEXT_CACHE; i++) {
        if (g_text[i].tex && g_text[i].hash == h) { g_text[i].used = g_frame; return &g_text[i]; }
        if (!g_text[i].tex) { oldest = i; break; }
        if (g_text[i].used < g_text[oldest].used) oldest = i;
    }
    TTF_Font *f = font(size, w);
    if (!f) return NULL;
    SDL_Color white = { 255, 255, 255, 255 };
    /* Inter's contextual alternates turn "9x 2" into "9× 2" (Snes9x 2010), and HarfBuzz looks
     * through zero-width characters. Rendering the text in two runs, split before an 'x' that
     * follows a digit, removes the context. */
    const char *split = NULL;
    for (const char *p = s; *p; p++)
        if (*p >= '0' && *p <= '9' && (p[1] == 'x' || p[1] == 'X')) { split = p + 1; break; }
    SDL_Surface *surf = NULL;
    if (split) {
        char head[512];
        int n = (int)MIN((size_t)(split - s), sizeof(head) - 1);
        memcpy(head, s, n);
        head[n] = 0;
        SDL_Surface *a = TTF_RenderUTF8_Blended(f, head, white);
        SDL_Surface *b = TTF_RenderUTF8_Blended(f, split, white);
        if (a && b) {
            surf = SDL_CreateRGBSurfaceWithFormat(0, a->w + b->w, MAX(a->h, b->h), 32, SDL_PIXELFORMAT_ARGB8888);
            SDL_SetSurfaceBlendMode(a, SDL_BLENDMODE_NONE);
            SDL_SetSurfaceBlendMode(b, SDL_BLENDMODE_NONE);
            SDL_Rect ra = { 0, 0, a->w, a->h }, rb = { a->w, 0, b->w, b->h };
            SDL_BlitSurface(a, NULL, surf, &ra);
            SDL_BlitSurface(b, NULL, surf, &rb);
        }
        if (a) SDL_FreeSurface(a);
        if (b) SDL_FreeSurface(b);
    }
    if (!surf) surf = TTF_RenderUTF8_Blended(f, s, white);
    if (!surf) return NULL;
    TextEntry *e = &g_text[oldest];
    if (e->tex) SDL_DestroyTexture(e->tex);
    e->tex = SDL_CreateTextureFromSurface(R, surf);
    SDL_SetTextureBlendMode(e->tex, SDL_BLENDMODE_BLEND);
    e->w = surf->w; e->h = surf->h; e->hash = h; e->used = g_frame;
    SDL_FreeSurface(surf);
    return e;
}

float gfx_text_width(const char *s, int size, FontWeight w) {
    if (!s || !*s) return 0;
    int tw = 0;
    TTF_Font *f = font(size, w);
    if (f) TTF_SizeUTF8(f, s, &tw, NULL); /* ZWNJ inserted at render time has no width */
    return (float)tw;
}

int gfx_line_height(int size, FontWeight w) {
    TTF_Font *f = font(size, w);
    return f ? TTF_FontHeight(f) : size;
}

float gfx_text(const char *s, float x, float y, int size, FontWeight w, Color c, Align al) {
    TextEntry *e = text_entry(s, size, w);
    if (!e) return 0;
    if (al == AL_CENTER) x -= e->w * 0.5f;
    else if (al == AL_RIGHT) x -= e->w;
    SDL_SetTextureColorMod(e->tex, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(e->tex, c.a);
    SDL_FRect dst = { roundf(x), roundf(y), (float)e->w, (float)e->h };
    SDL_RenderCopyF(R, e->tex, NULL, &dst);
    return (float)e->w;
}

float gfx_text_fit(const char *s, float x, float y, float max_w, int size, FontWeight w, Color c, Align al) {
    if (gfx_text_width(s, size, w) <= max_w) return gfx_text(s, x, y, size, w, c, al);
    char buf[256];
    str_copy(buf, sizeof(buf), s);
    int len = (int)strlen(buf);
    while (len > 0) {
        len--;
        while (len > 0 && (buf[len] & 0xC0) == 0x80) len--; /* stay on UTF-8 boundaries */
        buf[len] = 0;
        char t[260];
        snprintf(t, sizeof(t), "%s…", str_trim(buf));
        if (gfx_text_width(t, size, w) <= max_w) return gfx_text(t, x, y, size, w, c, al);
    }
    return 0;
}

float gfx_text_wrap(const char *s, float x, float y, float max_w, int size, FontWeight w, Color c, float gap) {
    char line[256] = "", word[128];
    float yy = y, lh = gfx_line_height(size, w) + gap;
    const char *p = s;
    while (*p) {
        int n = 0;
        while (*p == ' ') p++;
        while (*p && *p != ' ' && n < (int)sizeof(word) - 1) word[n++] = *p++;
        word[n] = 0;
        if (!n) break;
        char test[400];
        snprintf(test, sizeof(test), "%s%s%s", line, *line ? " " : "", word);
        if (*line && gfx_text_width(test, size, w) > max_w) {
            gfx_text(line, x, yy, size, w, c, AL_LEFT);
            yy += lh;
            str_copy(line, sizeof(line), word);
        } else str_copy(line, sizeof(line), test);
    }
    if (*line) { gfx_text(line, x, yy, size, w, c, AL_LEFT); yy += lh; }
    return yy - y;
}

/* ---------- textures ---------- */
SDL_Texture *gfx_texture_from_rgba(const uint8_t *px, int w, int h) {
    SDL_Texture *t = SDL_CreateTexture(R, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w, h);
    if (!t) return NULL;
    SDL_UpdateTexture(t, NULL, px, w * 4);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
    return t;
}

SDL_Texture *gfx_load_image(const char *path, int *w, int *h) {
    int iw, ih, comp;
    uint8_t *px = stbi_load(path, &iw, &ih, &comp, 4);
    if (!px) return NULL;
    SDL_Texture *t = gfx_texture_from_rgba(px, iw, ih);
    stbi_image_free(px);
    if (w) *w = iw;
    if (h) *h = ih;
    return t;
}

void gfx_image(SDL_Texture *t, float x, float y, float w, float h, float alpha) {
    if (!t) return;
    SDL_SetTextureAlphaMod(t, (uint8_t)CLAMP(alpha * 255, 0, 255));
    SDL_SetTextureColorMod(t, 255, 255, 255);
    SDL_FRect d = { x, y, w, h };
    SDL_RenderCopyF(R, t, NULL, &d);
}

void gfx_image_rounded(SDL_Texture *t, float x, float y, float w, float h, float r, float alpha) {
    /* Plain copy: textured SDL_RenderGeometry does not draw on the Vita's GXM backend, so rounded
     * corners are baked into cover art when it is decoded (art.c). r is kept for callers. */
    (void)r;
    gfx_image(t, x, y, w, h, alpha);
}

void gfx_fit(int iw, int ih, float bx, float by, float bw, float bh, float *x, float *y, float *w, float *h) {
    float s = MIN(bw / iw, bh / ih);
    *w = iw * s; *h = ih * s;
    *x = bx + (bw - *w) * 0.5f;
    *y = by + (bh - *h) * 0.5f;
}

void gfx_clip(float x, float y, float w, float h) {
    SDL_Rect r = { (int)x, (int)y, (int)w, (int)h };
    SDL_RenderSetClipRect(R, &r);
}
void gfx_unclip(void) { SDL_RenderSetClipRect(R, NULL); }

/* ---------- button glyphs ---------- */
static bool g_glyph_mono;
void gfx_glyph_mono(bool on) { g_glyph_mono = on; }
void gfx_button_glyph(Button b, float cx, float cy, float s, Color bg, Color fg) {
    static const uint32_t face[] = { [BTN_CROSS] = 0x8FB4FF, [BTN_CIRCLE] = 0xFF8A8A,
                                     [BTN_SQUARE] = 0xF2A0E6, [BTN_TRIANGLE] = 0x5FD6B0 };
    float r = s * 0.5f;
    switch (b) {
    case BTN_CROSS: case BTN_CIRCLE: case BTN_SQUARE: case BTN_TRIANGLE: {
        gfx_circle(cx, cy, r, bg);
        Color c = g_glyph_mono ? fg : rgb(face[b]);
        float k = r * 0.42f, t = MAX(1.6f, s * 0.11f);
        if (b == BTN_CROSS) {
            gfx_line(cx - k, cy - k, cx + k, cy + k, t, c);
            gfx_line(cx - k, cy + k, cx + k, cy - k, t, c);
        } else if (b == BTN_CIRCLE) {
            gfx_ring(cx, cy, k * 1.05f, t, c);
        } else if (b == BTN_SQUARE) {
            gfx_rrect_stroke(cx - k * 0.9f, cy - k * 0.9f, k * 1.8f, k * 1.8f, 1, t, c);
        } else {
            float h = k * 1.9f, half = h / 1.732f;
            float y0 = cy - h * 0.55f, y1 = cy + h * 0.45f;
            gfx_line(cx, y0, cx + half, y1, t, c);
            gfx_line(cx + half, y1, cx - half, y1, t, c);
            gfx_line(cx - half, y1, cx, y0, t, c);
        }
        break;
    }
    case BTN_UP: case BTN_DOWN: case BTN_LEFT: case BTN_RIGHT: {
        gfx_circle(cx, cy, r, bg);
        float k = r * 0.5f;
        float a = b == BTN_UP ? -M_PI / 2 : b == BTN_DOWN ? M_PI / 2 : b == BTN_LEFT ? M_PI : 0;
        float ca = cosf(a), sa = sinf(a);
        gfx_triangle(cx + ca * k, cy + sa * k,
                     cx - ca * k * 0.6f - sa * k * 0.8f, cy - sa * k * 0.6f + ca * k * 0.8f,
                     cx - ca * k * 0.6f + sa * k * 0.8f, cy - sa * k * 0.6f - ca * k * 0.8f, fg);
        break;
    }
    default: {
        const char *lbl = b == BTN_L ? "L" : b == BTN_R ? "R" : b == BTN_START ? "START" :
                          b == BTN_SELECT ? "SELECT" : b == BTN_L2 ? "L2" : b == BTN_R2 ? "R2" : "?";
        int fs = (int)(s * (strlen(lbl) > 2 ? 0.42f : 0.55f));
        float tw = gfx_text_width(lbl, fs, FW_BOLD);
        float w = MAX(s, tw + s * 0.7f);
        gfx_rrect(cx - w * 0.5f, cy - r, w, s, r, bg);
        gfx_text(lbl, cx, cy - gfx_line_height(fs, FW_BOLD) * 0.5f, fs, FW_BOLD, fg, AL_CENTER);
        break;
    }
    }
}

/* ---------- animation ---------- */
float anim_smooth(float cur, float target, float speed, float dt) {
    float k = 1.0f - expf(-speed * dt);
    float v = cur + (target - cur) * k;
    return fabsf(v - target) < 0.001f ? target : v;
}
float ease_out_cubic(float t) { t = CLAMP(t, 0, 1); float u = 1 - t; return 1 - u * u * u; }
float ease_in_out(float t) { t = CLAMP(t, 0, 1); return t < 0.5f ? 4 * t * t * t : 1 - powf(-2 * t + 2, 3) / 2; }

/* ---------- lifecycle ---------- */
bool gfx_init(SDL_Renderer *r) {
    R = r;
    if (TTF_Init() != 0) { LOG("TTF_Init: %s", TTF_GetError()); return false; }
    paths_asset(g_font_path[FW_REGULAR], PATH_MAX_LEN, "fonts/Inter-400.ttf");
    paths_asset(g_font_path[FW_SEMIBOLD], PATH_MAX_LEN, "fonts/Inter-600.ttf");
    paths_asset(g_font_path[FW_BOLD], PATH_MAX_LEN, "fonts/Inter-700.ttf");
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND);
    return font(16, FW_REGULAR) != NULL;
}

void gfx_shutdown(void) {
    for (int i = 0; i < TEXT_CACHE; i++) if (g_text[i].tex) SDL_DestroyTexture(g_text[i].tex);
    memset(g_text, 0, sizeof(g_text));
    for (int w = 0; w < FW_COUNT; w++)
        for (int s = 0; s <= FONT_SIZES; s++)
            if (g_fonts[w][s]) { TTF_CloseFont(g_fonts[w][s]); g_fonts[w][s] = NULL; }
    TTF_Quit();
}

void gfx_begin_frame(void) { g_frame++; }
SDL_Renderer *gfx_renderer(void) { return R; }
