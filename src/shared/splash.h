/* splash.h - the EmuStation card shown while the app switches programs: leaving a game (the runner
 * saves, then hands over) and arriving home (the frontend loads covers and the library). Both
 * processes draw the same card, so the hand-off reads as one screen instead of a black gap.
 * Draws one whole frame and presents it; call it between slow steps to move the spinner. */
#pragma once

void splash_draw(const char *status);
