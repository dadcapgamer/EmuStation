#include "prefs.h"
#include "astro/astro.h"
#include "../common/settings.h"
#include "../common/util.h"

static const char *const k_themes[] = { "Dusk", "Daylight", "Ink", "OLED" };
static int g_system_cross = -1;   /* the console's own confirm button, read once */

void prefs_init(void) {
    settings_set_theme_names(k_themes, AS_MODE_COUNT);
    /* themes were Night / Day / OLED before the app moved to Astro; OLED keeps its name, now
     * Astro's pure-black mode */
    static const char *const old[] = { "Night", "Day" };
    const char *cur = settings_theme_name();
    for (int i = 0; i < 2; i++)
        if (!str_cmp_ci(cur, old[i])) { ini_set(settings_ini(), "ui.theme", k_themes[i]); settings_save(); }
}

void prefs_apply(void) {
    if (g_system_cross < 0) g_system_cross = as_confirm_btn() == AS_CROSS;
    as_theme_set((AsMode)CLAMP(settings_get("ui.theme", NULL), 0, AS_MODE_COUNT - 1),
                 CLAMP(settings_get("ui.accent", NULL), 0, as_accent_count() - 1));   /* 0: Moonlight */
    int c = settings_get("ui.confirm", NULL);
    as_set_confirm_cross(c == 0 ? g_system_cross : c == 1);
    as_motion_enable(settings_get("ui.animations", NULL) != 0);
    as_set_clock_24h(settings_get("ui.clock_24h", NULL) != 0);
}
