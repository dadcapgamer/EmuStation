#include "splash.h"
#include "astro/astro.h"

#include <SDL.h>
#include <stdlib.h>

/* Layout: the EmuStation mark (assets/logos/emustation.svg, from the Vita Apps Figma) 64 in the accent colour, "EmuStation" (Title) 16 below, status (Meta) 8 below that,
 * spinner 32 below, the group centred a little above the middle like the launch card. */
void splash_draw(const char *status) {
    const AsTheme *t = as_theme();
    as_gfx_begin_frame();
    as_backdrop();
    float cx = AS_SCREEN_W * 0.5f, y = AS_U(20);
    as_icon_svg("assets/logos/emustation.svg", cx, y + AS_U(4), AS_U(8), t->accent_text);
    y += AS_U(8) + AS_U(2);
    as_txt(AS_T_TITLE, "EmuStation", cx, y, t->text, AS_AL_CENTER);
    y += as_txt_h(AS_T_TITLE) + AS_U(1);
    if (status && *status) as_txt(AS_T_META, status, cx, y, t->text3, AS_AL_CENTER);
    y += as_txt_h(AS_T_META) + AS_U(4);
    as_spinner(cx, y, AS_U(4), t->text2);
    as_gfx_end_frame();
#ifndef __vita__
    if (getenv("EMUSTATION_SHOT_SPLASH")) { as_screenshot(getenv("EMUSTATION_SHOT_SPLASH")); exit(0); }   /* design review */
#endif
    SDL_RenderPresent(as_gfx_renderer());
}
