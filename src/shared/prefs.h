/* prefs.h - Crescent's settings applied to Felt, shared by the frontend and the runner:
 * theme (Dusk / Daylight / Ink with Crescent's palette), confirm button, motion, clock. */
#pragma once
#include <stdbool.h>

void prefs_init(void);    /* after settings_load(): registers theme names, migrates old ones */
void prefs_apply(void);   /* after fe_app_init(), and whenever an Interface setting changes */
