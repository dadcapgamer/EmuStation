# EmuStation

A modern retro-emulation frontend for the PlayStation Vita. Pick a system, pick a game, play. It
has save states with thumbnails, resume-where-you-left-off, sharp pixel scaling, per-system
settings, themes and accent colours. Everything on screen, the menus and the in-game quick menu, is
built on Astro, the shared design system for these Vita apps.

Systems in the default build: NES, SNES, Game Boy, Game Boy Color, Game Boy Advance, Master
System, Game Gear and Mega Drive / Genesis. PC Engine, Neo Geo Pocket Color, WonderSwan and Atari
2600 are in the registry; add their cores with `-DEMUSTATION_CORES=...`. All run on libretro cores.

> **Public beta (0.9.5).** Menus and games run on a PS Vita 2000 (PCH-2000) on firmware 3.65
> with HENkaku Ensō, including the ROM folder setting. It hasn't been tried yet on the original
> Vita (PCH-1000), on PS TV or on other firmware. If you try it, please report back, even if
> everything works; `TESTING.md` lists what to check.

## Screenshots

| | |
|---|---|
| ![Library](docs/screenshots/library.png) | ![Systems](docs/screenshots/systems.png) |
| ![Game list](docs/screenshots/game-list.png) | ![Game options](docs/screenshots/game-options.png) |

Desktop renders of the Vita interface at its native 960×544, with homebrew test games. Console
artwork shows until you add your own box art.

## For players

1. Download `EmuStation.vpk` from the release and install it with VitaShell.
2. Open EmuStation once. Installing doesn't create any folders; the first launch sets up
   `ux0:data/EmuStation/` with an empty folder in `roms/` for every system it can play (see the
   folder names below), plus `media/`, `system/`, `saves/` and `states/`. If you delete a folder,
   it comes back the next time EmuStation starts.
3. Copy your games to `ux0:data/EmuStation/roms/<system>/`, for example `roms/gba/`, `roms/snes/`,
   `roms/gb/`. EmuStation also scans `ux0:roms/<system>/`. Game names come from the file names,
   in any language: Chinese, Japanese, Korean, Cyrillic, Greek and accented Latin all display.
4. Optional box art: `ux0:data/EmuStation/media/<system>/<rom name>.png`. File names from
   libretro-thumbnails work.
5. BIOS files, where a core needs one (such as `gba_bios.bin` for accurate GBA), go in
   `ux0:data/EmuStation/system/`.

Games somewhere else? In Settings → Library → ROM folder, choose any folder on any memory card
(`ux0:`, `uma0:`, `imc0:` and so on). It should hold the same per-system folders as `roms/`
(`gba/`, `snes/` ...). EmuStation scans it right away; box art, saves, states and BIOS files stay in
`ux0:data/EmuStation/`. Reset to default goes back to `ux0:data/EmuStation/roms/`. If the chosen
folder is missing when EmuStation starts (card swapped, folder deleted), EmuStation uses the default
folder and says so, and it keeps your choice for when the folder comes back.

EmuStation used to be called Crescent (title ID `CRSC00001`). EmuStation has its own title ID
(`EMUS00001`). The first time it runs, it moves `ux0:data/Crescent` to `ux0:data/EmuStation` in
place, so your games, saves, states and settings come with it. After that, you can delete the old
Crescent bubble.

The LiveArea art and the splash mark (`assets/logos/emustation.svg`) come from the Vita Apps Figma
file, exported as 8-bit indexed PNGs.

Folder names (created for you in `roms/` on first launch): `nes snes gb gbc gba sms gg md`. Builds
with the optional cores add `pce ngp ws a26`.

| In menus | |
|---|---|
| L / R | Switch tab (Library, Systems, Favorites, Settings); jump by letter inside a game list |
| ✕ / ○ | Confirm / back (follows your console's region setting) |
| □ | Favourite a game |
| △ | Game options (resume, favourite, emulator, start over) or system settings |
| Start | Settings (press again to go back) |

| In game | |
|---|---|
| Select + Start | Quick menu: save or load state, display, core options, reset, exit. Change the shortcut in Settings → Controls (L + R + Start, L + R + Select, or a tap in the top-right corner, which always works) |
| Double-tap the left of the touchscreen | Rewind; ✕ stops it and you play on from there. Choose the speed (1x to 8x) in the quick menu or Settings → Fast-forward & rewind |
| Double-tap the right of the touchscreen | Fast-forward; ✕ stops it. Choose the speed (2x to 8x) in the same places. Turn both off with Double-tap shortcuts in Settings → Fast-forward & rewind. PS TV has no touchscreen, so both are in its quick menu |

EmuStation doesn't include any games or BIOS files. Use your own legally obtained copies.

### Reporting a problem

Open an issue with:
- your model (PCH-1000, PCH-2000 or PS TV) and firmware;
- the system, the game, and the emulator (shown under △ → Emulator);
- what you did and what happened;
- the log, `ux0:data/EmuStation/log.txt` (VitaShell's FTP server is the quickest way to copy it).

Games that run slowly are worth reporting too: say which emulator, and whether another one for the
same system does better.

## For developers

### Desktop build (UI iteration and runner testing)
```bash
brew install sdl2 sdl2_ttf cmake pkg-config
cmake -S . -B build -DEMUSTATION_DESKTOP=ON && cmake --build build -j
EMUSTATION_DATA=build/demo EMUSTATION_ALL_CORES=1 ./build/emustation
```
`EMUSTATION_ALL_CORES=1` shows every system even without desktop core builds. To run games on
desktop, put `<core>_libretro.dylib` files in a folder and point `EMUSTATION_CORES` at it.
Keys (Astro's): arrows, X = ✕, Z = ○, A = □, S = △, Q/W = L/R, Enter = Start, Backspace = Select
(hold Backspace + Enter for the quick menu), left mouse = touch.

`tools/specimens.sh` re-renders every screen and the quick menu into `design/specimens`. To
capture one screen:
```bash
tools/shot.sh /tmp/home.png "r,r,ok,d"
```

Both builds need [Astro](https://github.com/dadcapgamer/astro) and
[media-common](https://github.com/dadcapgamer/media-common) (its folder browser is the ROM folder
picker) checked out beside EmuStation (`../astro`, `../media-common`; override with
`-DASTRO_DIR=...`, `-DMEDIA_COMMON_DIR=...`):

```bash
git clone https://github.com/dadcapgamer/EmuStation.git
git clone https://github.com/dadcapgamer/astro.git
git clone https://github.com/dadcapgamer/media-common.git
cd EmuStation
```

The version lives in one place: `APP_VERSION` in `CMakeLists.txt`.

### Vita build
```bash
export VITASDK=$HOME/vitasdk PATH=$HOME/vitasdk/bin:$PATH
vdpm install sdl2 sdl2_ttf freetype libpng zlib bzip2 harfbuzz
cmake -S . -B build-vita -DCMAKE_BUILD_TYPE=Release -DEMUSTATION_CORES="fceumm;nestopia;snes9x2005;snes9x2010;supafaust;gambatte;gpsp;vba_next;genesis_plus_gx;picodrive"
cmake --build build-vita -j
```
This produces `build-vita/EmuStation.vpk`, containing `eboot.bin`, a `<core>_libretro.self` runner
for each selected core and each core's licence in `licenses/`. The first build clones each core and
libretro-common, so it takes a few minutes. The default cores are pinned to tested commits in
`cores/cores.cmake`, so a release can be rebuilt exactly.

No games handy? `tools/make_test_rom.py out.gb` writes a small Game Boy test ROM (scrolling
pattern, D-pad and A/B input, battery save) that you can drop into `roms/gb/`.

Quick check in Vita3K (installs and boots). Turn off Vita3K's texture cache to see game video:
```bash
/Applications/Vita3K.app/Contents/MacOS/Vita3K build-vita/EmuStation.vpk
```

How it works: see `docs/ARCHITECTURE.md`.

## Licences and credits
- EmuStation's own code is MIT licensed; see `LICENSE`.
- The emulation cores keep their own licences: GPL v2 for FCEUmm, Nestopia UE, Supafaust, Gambatte,
  gpSP and VBA Next; non-commercial terms for Snes9x 2005/2010, Genesis Plus GX and PicoDrive. That
  means EmuStation builds must stay free. `THIRD_PARTY_NOTICES.md` explains how they combine and
  where each core's source is.
- `libretro.h` and libretro-common (MIT), media-common (MIT), stb_image / stb_image_write (public domain). Through Astro:
  Figtree (SIL OFL 1.1) and Mage Icons (Apache 2.0).
- System logos: [Monochrome Gaming Logos](https://github.com/HVR88/Monochrome-Gaming-Logos) by HVR88.
  The logos are trademarks of their owners and are used for identification only.
- Inspired by EMU4Vita, EMU4Vita++, RetroArch and handheld frontends on Android and Linux.
