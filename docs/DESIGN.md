# EmuStation design

EmuStation is drawn entirely with **Astro** (`../astro`), the shared design system for these Vita
apps. Astro's rules apply everywhere (`../astro/docs/DESIGN.md`): the 8 px grid, the screen frame,
focus that rises into the light, selected ≠ focused, the PlayStation button grammar, and every
screen fully usable by buttons and by touch. This file covers only what is EmuStation's own.

Specimens of every screen are in `design/specimens/`; re-render them with `tools/specimens.sh`.

## Palette
`assets/theme.md`: Astro's colours with one change, the **Moonlight** gold accent first (dark
`#F0CB7A` on `#2B1E04`, light `#845D00` on white). Themes are Astro's three modes: Dusk (default),
Daylight and Ink. Check the palette after any change with `astro_theme check assets/theme.md`.

## Screens
- **Library**: the last game played as a hero (art 176, title, play time, resume point, Resume /
  Options), then a shelf of recently played covers.
- **Systems**: a carousel of system tiles carrying the system's colour and logo, page dots, and a
  line naming the focused system and its emulator.
- **Favorites / a system's games**: a list of games (title over a detail line, a heart for
  favourites) beside a detail card with the cover, play time, resume point and Play.
- **Settings**: grouped option lists built from the settings table, with a card explaining the
  focused option.
- **Sheets**: the game sheet (Resume / Play, favourite, emulator, system settings, Start over),
  the system sheet (per-system overrides), and the Start over confirmation, which defaults to
  Cancel.
- **Quick menu** (in game): a panel from the left over the paused game, with a card showing the
  focused save slot's thumbnail on the right. Tap outside the panel to resume.

## Content
- **Covers**: box art keeps its shape (fitted, resting on the bottom edge). A game without art gets
  its system's cover: the system's two colours lit from the top-left, with its logo in white.
- **System logos** are monochrome (HVR88), tinted with the text colour on tiles and headers.
- System colours identify content (covers, tiles, the ambient light); they never colour controls.
