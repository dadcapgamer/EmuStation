#include "prefs.h"
#include "felt/felt.h"
#include "../common/settings.h"
#include "../common/util.h"

static const char *const k_themes[] = { "Dusk", "Daylight", "Ink" };
static int g_system_cross = -1;   /* the console's own confirm button, read once */

void prefs_init(void) {
    settings_set_theme_names(k_themes, 3);
    /* themes were Night / Day / OLED before Crescent moved to Felt */
    static const char *const old[] = { "Night", "Day", "OLED" };
    const char *cur = settings_theme_name();
    for (int i = 0; i < 3; i++)
        if (!str_cmp_ci(cur, old[i])) { ini_set(settings_ini(), "ui.theme", k_themes[i]); settings_save(); }
}

void prefs_apply(void) {
    if (g_system_cross < 0) g_system_cross = fe_confirm_btn() == FE_CROSS;
    fe_theme_set((FeMode)CLAMP(settings_get("ui.theme", NULL), 0, 2), 0);   /* accent 0: Moonlight */
    int c = settings_get("ui.confirm", NULL);
    fe_set_confirm_cross(c == 0 ? g_system_cross : c == 1);
    fe_motion_enable(settings_get("ui.animations", NULL) != 0);
    fe_set_clock_24h(settings_get("ui.clock_24h", NULL) != 0);
}
