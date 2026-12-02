/* prefs.h - EmuStation's settings applied to Astro, shared by the frontend and the runner:
 * theme (Dusk / Daylight / Ink with EmuStation's palette), confirm button, motion, clock. */
#pragma once
#include <stdbool.h>

void prefs_init(void);    /* after settings_load(): registers theme names, migrates old ones */
void prefs_apply(void);   /* after as_app_init(), and whenever an Interface setting changes */
