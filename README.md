# Crescent

A modern retro-emulation frontend for the PlayStation Vita. Pick a system, pick a game, play. It
has save states with thumbnails, resume-where-you-left-off, sharp pixel scaling, per-system
settings and three themes (Dusk, Daylight, Ink). Everything on screen, the menus and the in-game quick
menu, is built on Felt (`../felt`), the shared design system for these Vita apps.

Systems in the default build: NES, SNES, Game Boy, Game Boy Color, Game Boy Advance, Master
System, Game Gear and Mega Drive / Genesis. PC Engine, Neo Geo Pocket Color, WonderSwan and Atari
2600 are in the registry; add their cores with `-DCRESCENT_CORES=...`. All run on libretro cores.

> Status: early. The VPK builds, and in Vita3K the full loop works: pick a game, play, save
> states, exit back to the menu, resume. Not yet tested on real hardware. See `docs/ARCHITECTURE.md` §8.

## For players

1. Install `Crescent.vpk` with VitaShell.
2. Copy your games to `ux0:data/Crescent/roms/<system>/`, for example `roms/gba/`, `roms/snes/`,
   `roms/gb/`. Crescent also scans `ux0:roms/<system>/`.
3. Optional box art: `ux0:data/Crescent/media/<system>/<rom name>.png`. File names from
   libretro-thumbnails work.
4. BIOS files, where a core needs one (such as `gba_bios.bin` for accurate GBA), go in
   `ux0:data/Crescent/system/`.

Folder names: `nes snes gb gbc gba sms gg md pce ngp ws a26`

| In menus | |
|---|---|
| L / R | Switch tab (Library, Systems, Favorites, Settings); jump by letter inside a game list |
| ✕ / ○ | Confirm / back (follows your console's region setting) |
| □ | Favourite a game |
| △ | Game options (resume, favourite, emulator, start over) or system settings |

| In game | |
|---|---|
| Select + Start | Quick menu: save or load state, display, core options, reset, exit |
| Rear touchpad (hold) | Fast-forward |

Crescent doesn't include any games or BIOS files. Use your own legally obtained copies.

## For developers

### Desktop build (UI iteration and runner testing)
```bash
brew install sdl2 sdl2_ttf cmake pkg-config
cmake -S . -B build -DCRESCENT_DESKTOP=ON && cmake --build build -j
CRESCENT_DATA=build/demo CRESCENT_ALL_CORES=1 ./build/crescent
```
`CRESCENT_ALL_CORES=1` shows every system even without desktop core builds. To run games on
desktop, put `<core>_libretro.dylib` files in a folder and point `CRESCENT_CORES` at it.
Keys (Felt's): arrows, X = ✕, Z = ○, A = □, S = △, Q/W = L/R, Enter = Start, Backspace = Select
(hold Backspace + Enter for the quick menu), left mouse = front touch, right mouse = rear touch.

`tools/specimens.sh` re-renders every screen and the quick menu into `design/specimens`. To
capture one screen:
```bash
tools/shot.sh /tmp/home.png "r,r,ok,d"
```

Both builds need Felt checked out beside Crescent (`../felt`; override with `-DFELT_DIR=...`).

### Vita build
```bash
export VITASDK=$HOME/vitasdk PATH=$HOME/vitasdk/bin:$PATH
vdpm install sdl2 sdl2_ttf freetype libpng zlib bzip2 harfbuzz
cmake -S . -B build-vita -DCMAKE_BUILD_TYPE=Release -DCRESCENT_CORES="fceumm;snes9x2010;gambatte;gpsp;genesis_plus_gx"
cmake --build build-vita -j
```
This produces `build-vita/Crescent.vpk`, containing `eboot.bin` plus `cores/<core>.self` for each
selected core. The first build clones each core and libretro-common, so it takes a few minutes.

No games handy? `tools/make_test_rom.py out.gb` writes a small Game Boy test ROM (scrolling
pattern, D-pad and A/B input, battery save) that you can drop into `roms/gb/`.

Quick check in Vita3K (installs and boots). Turn off Vita3K's texture cache to see game video:
```bash
/Applications/Vita3K.app/Contents/MacOS/Vita3K build-vita/Crescent.vpk
```

How it works: see `docs/ARCHITECTURE.md`.

## Credits and licences
- Cores: FCEUmm, Nestopia UE, Snes9x 2005/2010, Gambatte, gpSP, mGBA, Genesis Plus GX, PicoDrive,
  Beetle PCE Fast, RACE, Beetle WonderSwan, Stella 2014. Each keeps its own licence. Snes9x and
  Genesis Plus GX carry non-commercial terms, so check them before you distribute builds.
- `libretro.h` (MIT), stb_image / stb_image_write (public domain). Through Felt: Figtree
  (SIL OFL 1.1) and Mage Icons (Apache 2.0).
- System logos: [Monochrome Gaming Logos](https://github.com/HVR88/Monochrome-Gaming-Logos) by HVR88.
  The logos are trademarks of their owners and are used for identification only.
- Inspired by EMU4Vita, EMU4Vita++, RetroArch and handheld frontends on Android and Linux.
