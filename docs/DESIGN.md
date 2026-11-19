# Crescent design language (v3, "Moonlight")

Status: **being replaced by Felt.** The menus (Library, Systems, Favorites, Settings, game lists
and sheets) now use Felt (`../felt/docs/DESIGN.md`) with Crescent's palette, `assets/theme.md`.
Moonlight remains only in the runner's quick menu and error screen (`src/ui/ds.h` / `ds.c`) until
they move over; this document describes that look. The specimens in
`design/specimens/` and the motion capture in `design/motion/` come from `build/design_lab`:

```bash
cmake --build build --target design_lab && CRESCENT_ASSETS=assets ./build/design_lab design/specimens
CRESCENT_ASSETS=assets ./build/design_lab /tmp/frames motion    # then ffmpeg -> design/motion/*.gif
```

History: v1 copied iOS patterns, v2 explored a retro pixel look, and v3 keeps v2's usability
fixes with a clean, modern console look. Both critiques are in `.impeccable/critique/`.

## Principles
1. **Focus is the brightest thing on screen.** Focused things get a 3 px ring in the text colour
   and a small lift. "Selected" (the current tab, an active filter) is an accent underline,
   never a solid fill.
2. **Shoulders and face buttons first.** L/R switch tabs, and their glyphs sit at both ends of
   the tab row. ✕ acts, ○ goes back, △ opens options, □ favourites. Every screen shows its hints.
3. **One navigation system per screen.** Tabs choose the area (Library, Systems, Favorites,
   Settings); inside an area there's one structure: a hero plus a shelf, a tile row, a list, or
   grouped lists.
4. **Content brings the colour.** System colours and logos identify content (tiles, covers);
   they never colour controls.
5. **Progress is sacred.** Start over asks first, focuses Cancel, and keeps the old resume
   point in slot 0.
6. **Every state is designed:** empty, loading (launch card), saved (toast), failed (error sheet
   that names the problem and the way out).

## Themes (Settings → Interface → Theme)
| Role | Night (default) | Day | OLED |
|---|---|---|---|
| bg / surface | `#111114` / `#1C1C21` | `#F2F2F5` / `#FFFFFF` | `#000000` / `#141418` |
| surface 2 / 3 | `#29292F` / `#36363E` | `#E6E6EB` / `#D6D6DE` | `#222228` / `#32323A` |
| text / 2 / 3 | `#F5F5F7` / `#AEAEB8` / `#9494A0` | `#111114` / `#55555E` / `#63636C` | as Night |
| accent | `#FFC94A` moonlight gold | `#1D6B4F` forest green | as Night |
| success / warning / danger | `#4ADE80` / `#FFB020` / `#FF6B6B` | `#3F6E12` / `#8A5100` / `#B42318` | as Night |

Measured contrast: tertiary text ≥ 5.0:1 on cards; primary-button labels are 12.1:1 (Night) and
6.4:1 (Day); every status colour is ≥ 6:1 on cards.

## Type (Inter)
Large title 34 Bold · Title 24 Bold · Title 2 20 Semibold (tabs, section titles) · Headline 17
Semibold (buttons, fact values) · Body 17 · Callout 15 · Subhead 15 Semibold (section headers,
toasts) · Footnote 13 (meta, hints) · Caption 12 Semibold (badges).

## Metrics
Spacing on a 4 pt grid, with a 40 px screen margin. Radii: 10 (swatches, row highlights), 14 (covers,
inner boxes), 18 (cards, tiles), 26 (sheets); buttons, chips, toggles and toasts are pills.
List rows are 52 px; buttons 48 / 40 / 32; toggles 50 × 30. Cards are flat (Day adds a hairline);
shadows are only for sheets, toasts, primary buttons and focused tiles.

## System logos
Monochrome logos from [HVR88/Monochrome-Gaming-Logos](https://github.com/HVR88/Monochrome-Gaming-Logos)
in `assets/logos/<system id>.png` (white on transparent, tinted at draw time with `ds_logo`).
They appear on system tiles, placeholder covers, the system game-list header and the quick menu.
Credits are in `assets/logos/CREDITS.md` and Settings → About. The logos are trademarks of their
owners and are used for identification only.

## Components (`ds_*`)
Button (primary, secondary, destructive, ghost), icon button, filter chip, toggle, badge, tabs, status,
card, section header, grouped list, fact, info strip, cover, tile, sheet, scrim, page dots,
toast, empty state, progress dots, logo. On top of these, `ui.c` provides hints and list menus
(sheets, the Settings tab, the quick menu).

## Motion
Exponential ease-outs, all switched off by Settings → Interface → Motion.
- The focused tile grows 8 px and lifts 6 px with one small overshoot (180 ms). The ring snaps.
- Switching tabs slides content 24 px toward the shoulder pressed.
- Sheets rise 24 px and fade in, and toasts drop from the top.

## Known gaps
- Menu frame rate: Vita3K showed 50 FPS on the Library tab. Measure on hardware, and if needed
  cache static layers (cards, shadows) into a render target.
- Box art isn't bundled. Placeholder covers carry the system logo until the user adds art.
