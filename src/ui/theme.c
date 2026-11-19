/* theme.c - the three looks of the Crescent design system, exposed to settings as themes.
 *
 *   Night (default)  neutral charcoal, moonlight gold
 *   Day              light grey with white cards, forest green
 *   OLED             Night on true black
 *
 * Colour values live in ds.c. theme() also returns a legacy Theme view derived from the active
 * ds() roles, so older call sites stay consistent with the design system. */
#include "theme.h"
#include "ds.h"
#include "../common/settings.h"
#include "../common/util.h"

#include <string.h>

static const char *const k_names[] = { "Night", "Day", "OLED" };
static const DsMode k_modes[] = { DS_DARK, DS_LIGHT, DS_OLED };
static Theme g_cur;

static void sync_legacy(const char *name) {
    const DsColors *c = ds();
    memset(&g_cur, 0, sizeof(g_cur));
    str_copy(g_cur.name, sizeof(g_cur.name), name);
    g_cur.bg_top = c->bg;          g_cur.bg_bottom = c->bg;
    g_cur.surface = c->surface;    g_cur.surface_hi = c->surface3;
    g_cur.stroke = c->separator;
    g_cur.text = c->text;          g_cur.text_dim = c->text2;   g_cur.text_faint = c->text3;
    g_cur.accent = c->accent;      g_cur.on_accent = c->on_accent;
    g_cur.shadow = c->shadow;
    g_cur.glyph_bg = c->surface2;  g_cur.glyph_fg = c->text;
    g_cur.light = ds_mode() == DS_LIGHT;
}

void theme_init(void) {
    settings_set_theme_names(k_names, (int)ARRAY_LEN(k_names));
    theme_apply(settings_theme_name());
}

void theme_apply(const char *name) {
    int idx = 0;
    /* the frontend (Felt) calls them Dusk / Daylight / Ink */
    static const char *const felt_names[] = { "Dusk", "Daylight", "Ink" };
    for (size_t i = 0; i < ARRAY_LEN(k_names); i++)
        if (name && (!str_cmp_ci(k_names[i], name) || !str_cmp_ci(felt_names[i], name))) idx = (int)i;
    ds_set_mode(k_modes[idx]);
    sync_legacy(k_names[idx]);
}

void theme_shutdown(void) {}
const Theme *theme(void) { return &g_cur; }
int theme_count(void) { return (int)ARRAY_LEN(k_names); }
const char *theme_name(int i) { return k_names[i]; }
