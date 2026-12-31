# EmuStation architecture

EmuStation is a libretro frontend for the PlayStation Vita. You pick a system, pick a game and play,
with save states, display options and themes. The design borrows from EMU4Vita (pick a system,
then a game), RetroArch (libretro cores, quick menu) and Android/Linux handheld frontends (a
carousel home screen and a "continue playing" shelf).

## 1. Process model: one frontend plus one runner per core

```
app0:eboot.bin                 frontend: carousel, game lists, settings
app0:gpsp_libretro.self        runner + gpSP linked in statically
app0:gambatte_libretro.self    runner + Gambatte
app0:<core>_libretro.self      one per core
```

**Why not one binary?** Homebrew on the Vita cannot `dlopen`, and every libretro core exports the
same `retro_*` symbols, so two cores can't be linked into one executable. RetroArch for Vita and
EMU4Vita solve this the same way.

**The hand-off** (`src/common/launch.c`):

1. Before it exits, the frontend writes `session.ini` (the focused system and game), then calls
   `sceAppMgrLoadExec("app0:<core>_libretro.self", ["--system", id, "--rom", path, ("--fresh")])`.
2. The runner plays the game. On exit it flushes the battery save, writes the auto state, adds
   play time to `library.ini`, then calls `sceAppMgrLoadExec("app0:eboot.bin", ["--return"])`.
3. The frontend reads `session.ini` and comes back with the same game focused.

Each process gets the whole memory budget to itself, and a crashing core can't corrupt the
frontend's state.

On desktop the same flow uses `execv`, and a single `emustation_runner` loads
`cores/<core>_libretro.dylib` with `dlopen`.

## 2. Source layout

| Path | Role | Shared by |
|---|---|---|
| `src/common/` | ini store, paths, **system registry**, **settings table**, ROM library, launch hand-off | both |
| `src/platform/` | `platform.h` + Vita (`sceCtrl`/`sceTouch`/`scePower`) and desktop (SDL keyboard/pad) | both |
| `../astro/` | **Astro**, the shared Vita design system: drawing, input and touch, motion, components | frontend |
| `../media-common/` | shared with Mixtape and Cutscene; only its folder browser is linked, for the ROM folder picker (`screen_picker.c`) | frontend |
| `src/frontend/` | Library / Systems / Favorites / Settings, game lists, sheets, box art and system covers (`covers.c`) | frontend |
| `src/shared/` | option lists built from data (`menu.c`) and settings applied to Astro (`prefs.c`) | both |
| `src/runner/` | libretro host: core loading/env, video, audio, input, states, quick menu | runner |
| `cores/cores.cmake` | fetches and builds each core with `make platform=vita` | Vita build |
| `tools/` | test core, headless screenshot script, LiveArea image generator | dev |

### Data-driven by design
- **Systems** are rows in `src/common/systems.c`: id, name, extensions, colours, aspect, and an
  ordered list of cores. To add a console, add one row here and one `CORE_<id>` line in
  `cores/cores.cmake`.
- **Settings** are rows in `src/common/settings.c`. The settings screen, the per-system override
  sheet and the in-game quick menu are all generated from that table. A row marked `per_system`
  can be overridden per console (stored as `system.<id>.<key>`). A row marked `runner` also shows
  up in the quick menu.
- **Themes**: the menus use Astro's three modes (Dusk, Daylight, Ink) with EmuStation's palette,
  `assets/theme.md` (Astro's colours plus the Moonlight gold accent). A palette is colour only;
  check it with `astro_theme check assets/theme.md`.

## 3. Rendering

Both processes draw with **Astro** (`../astro`, see its `docs/DESIGN.md`) on **SDL2's renderer**,
which uses GXM on the Vita (`vdpm install sdl2`). Astro owns the window, input and touch; the
runner reads the physical buttons from `as_in()->buttons` each frame and draws the game picture
with plain SDL calls before Astro draws on top.

- Shapes are untextured `SDL_RenderGeometry` triangles, batched into one draw call; images and
  text use `SDL_RenderCopy` (see §8 for why). Image corners are baked into the pixels.
- Text is SDL_ttf (Figtree, OFL), rendered once per string and cached.
- Box art decodes on a worker thread (`as_rgba_load`, downscaled to 512 px or less). At most two
  images are uploaded per frame, so scrolling never waits on the memory card. Games without art
  get their system's cover: its colours and logo, generated once per system.

Motion is Astro's springs, so every animation can be interrupted and works at any frame rate.
Settings → Interface → Motion turns it off.

### Game video (`src/runner/video.c`)
- Core frames go into one streaming texture sized to `max_width × max_height`. 0RGB1555 is
  converted to RGB565, because SDL's GXM backend has no 1555 format.
- **Aspect**: Core provided, 4:3, Square pixels, Stretch. **Scaling**: Fit or Integer.
- **Sharp bilinear** (the default): scale up by an integer factor with nearest-neighbour into a
  render target, then scale down with bilinear. Pixels stay crisp with no shimmer, and no shader
  compiler is needed (so no `libshacccg.suprx` requirement).
- Rotation (`SET_ROTATION`) is handled for vertical WonderSwan games.

## 4. Timing and audio

- The Vita screen runs at 60 Hz with vsync. When the core's fps is within 2% of the display rate
  (NES 60.10, GB 59.73, SNES 60.10), the runner is **vsync-locked**: one `retro_run` per frame.
- Audio goes through a linear resampler to 48 kHz with **dynamic rate control**. The ratio is
  nudged by up to ±0.5% to keep the ring buffer about 25% full (about 43 ms). That absorbs the
  fps mismatch with no crackles and no audible pitch change.
- Other cases (PAL at 50 Hz, 120 Hz desktop monitors) fall back to time-based pacing.
- Fast-forward runs 2, 3, 4 or 8 frames per vsync and drops audio. You start it by
  double-tapping the right side of the touchscreen. On PS TV, which has no touchscreen, the quick
  menu has rows for fast-forward and rewind instead. Only the double tap makes Cross stop it; otherwise Cross stays the game's.

### Rewind (`src/runner/rewind.c`)
- Every 2, 4 or 8 frames (2 when saving is quick and going back can show a picture at every display
  refresh, 8 when saving takes over 5 ms; at least 4 while fast-forwarding) the core's thread
  serializes into memory, and a low-priority thread on CPU core 1 or 2 stores what changed since the
  snapshot before (the core's thread does it if that one hasn't got to run by the next snapshot):
  for each 64-byte block that differs, a mask and the old words. The patches fill a ring of 32 MB
  (16 or 8 when memory is short) that forgets the oldest.
- A snapshot is normally taken only in a frame with time to spare before the next refresh, so a
  heavy game rewinds in coarser steps instead of stuttering. When none has fitted for 8 to 15
  frames (by how much time the average frame leaves), one is forced, which costs about 1.4 ms
  (gpSP) and is hidden by the two finished pictures SDL keeps queued. If the display runs out of
  pictures after a forced one, or the game is over its time anyway, they are forced up to 120
  frames apart. States that take over 4 ms are never forced.
- A core that needs over 8 ms to save, or has states over 4 MB, gets no rewind, and a toast says
  why. Nothing is saved while Rewind history or Double-tap shortcuts is off.
- Going back runs at the Rewind speed (1x to 8x real speed, 2x by default; read when a rewind
  starts), silent, on the main thread with the emulation thread paused: apply patches, load the
  state, run one frame for its picture. A step applies as many patches as the elapsed time asks for
  and loads only the last state, so a slow core or a high speed skips snapshots and never rewinds
  slower than asked. At 1x there are about 30 pictures a second where snapshots are 2 frames apart
  and 15 where they are 4 apart. The `rewind: went back` line in `log.txt` has the times.
- Stock gpSP throws away all its translated code on every load, which took longer than the frame
  itself. `cores/patches/gpsp/0003` keeps it: ROM code can't change, and RAM code is flushed only if
  the state holds different code there.
- States of 82 KB (Gambatte), 416 KB (gpSP), 549 KB (Snes9x 2005), 663 KB (PicoDrive), 807 KB (Snes9x
  2010) and 1012 KB (Genesis Plus GX). In 32 MB that is about 6 to 13
  minutes of a GBA game at 4 frames apart and 18 (the most the index holds at 2) for Game Boy. `log.txt` has a `rewind:` line with the real numbers every 10 s.
- Like any save state, going back also takes back in-game saves on cores that keep them in the state.

## 5. Saves

| What | Where | When |
|---|---|---|
| Battery save | `saves/<sys>/<rom>.srm` | Loaded after `load_game`. Flushed on exit, and every N seconds if its hash changed |
| Save states | `states/<sys>/<rom>.st0`–`.st9` + `.stN.png` thumbnail | From the quick menu |
| Auto state | `states/<sys>/<rom>.auto` (+ `.png`) | Written on exit, restored on launch (both can be turned off per system) |

Every write goes to `file.tmp` first and is then renamed, so a crash or a pulled card never leaves
a half-written save.

## 6. Input

| Vita | RetroPad (default) | With "Swap A/B" |
|---|---|---|
| Cross / Circle / Square / Triangle | B / A / Y / X | A / X / B / Y |
| L / R, Select / Start, D-pad, left stick (optional D-pad) | same | same |
| PS TV DualShock L2 / R2 / L3 / R3 | L2 / R2 / L3 / R3 | same |

- **Quick menu**: Select+Start (default), L+R+Start, L+R+Select, or only a tap in the top-right
  corner (Settings → Controls → Quick menu shortcut). The corner tap always works, and L3+R3
  always works on PS TV. Once the combo fires, its keys are held back from the game until you
  release them. Start and Select are also held back for 80 ms after they go down, so pressing one
  a frame before the rest of the combo doesn't pause the game too; without the combo the game gets
  the press 80 ms late (a shorter tap is replayed). L and R are never delayed.
  No PS button: locking it from the shell (as Emu4Vita does) froze EmuStation on a PCH-2000 on
  3.65 right after the press arrived, and the only way out was a reboot. A saved "ps" from that
  test build falls back to Select+Start.
- **Double taps** (Settings → Fast-forward & rewind → Double-tap shortcuts): the left 40% of the touchscreen
  rewinds, the right 40% fast-forwards. Cross stops it and that press is kept from the game; so does
  the same double tap again, or a tap on the label. Resting or sliding fingers don't count, and
  taps in the top-right corner stay the quick menu's.
- **Rear touchpad**: not used, so fingers resting on the back do nothing. Astro still reads it
  (`as_in()->rear`), but EmuStation ignores it.
- The frontend honours the system's Cross/Circle confirm setting (Japanese units), and you can
  override it.

## 7. Memory (Vita)

| | Setting | Basis |
|---|---|---|
| `param.sfo` | `ATTRIBUTE2=12` → 365 MiB MAIN | VitaSDK `vita-mksfoex`; read at install time |
| Frontend newlib heap | 96 MiB | UI only: box-art cache (32 × ≤1 MiB), text cache |
| Runner newlib heap | 224 MiB | ROMs loaded into RAM, plus gpSP/PicoDrive translation caches |
| Runner main stack | 2 MiB | |

These are starting points and haven't been tested on hardware yet. Check with
`sceKernelGetFreeMemorySize` once a build runs on a Vita.

## 8. Verification status

| Claim | Status |
|---|---|
| Frontend (home, games, settings, sheets) compiles and renders | **Verified on desktop** (macOS, SDL2) with headless screenshots via `tools/shot.sh` |
| Runner loads a libretro core, video, sharp bilinear, quick menu, save state + thumbnail, battery save | **Verified on desktop** against `tools/testcore` |
| Vita build: `eboot.bin` + FCEUmm, Nestopia, Snes9x 2005, Snes9x 2010, Gambatte, gpSP, VBA Next, Genesis Plus GX, PicoDrive runners → `EmuStation.vpk` | **Builds** with VitaSDK 2026.08 (GCC 15.2). Every executable is a valid SELF; SFO has `EMUS00001` and `ATTRIBUTE2=12`; LiveArea images are indexed PNGs of the right sizes |
| Frontend boots on Vita (emulated) | **Verified in Vita3K 0.2.1**: home screen renders at 59–61 FPS, fonts, cover art and ROM scanning work, missing cores are hidden |
| Menu → game → menu on Vita (emulated) | **Verified in Vita3K** with `tools/make_test_rom.py` on Gambatte. Covers: LoadExec hand-off with arguments, 60 FPS emulation, input, quick menu, save state, battery save, auto state on exit, return to the same game, Resume restoring the auto state |
| In-game audio on Vita | **Untested** (not checked in Vita3K) |
| gpSP dynarec memory (`getVMBlock` → `sceKernelAllocMemBlockForVM`) | **Untested.** Might need an unsafe eboot on hardware |
| Performance at 444 MHz, memory numbers | **Untested on hardware** |

### Lessons from the first Vita link (now handled by the build)
- **Cores built with `platform=vita` leave out libretro-common** (file streams, VFS, PNG, inflate),
  because RetroArch normally supplies it. `cores/cores.cmake` fetches libretro-common and builds
  the needed subset as `retro_common`.
- **Emulation thread** (`src/runner/emu_thread.c`): the core runs on CPU core 1 while the main
  thread (core 0) uploads the newest frame, draws Astro and presents. One frame is due per vsync;
  a slow core runs due frames back to back instead of waiting an extra vsync. Frames go through
  two CPU buffers (`video.c`), and no SDL call happens on the emulation thread. Everything else
  that touches the core (menu, states, reset, options, battery saves, exit, video size changes)
  calls `emu_thread_pause()` first. Desktop captures (`EMUSTATION_SHOT`) run the core inline.
- **Speed defaults** (`k_speed_defaults` in `core.c`): Snes9x 2010 threaded PPU on and Super FX
  cycle accuracy off; PicoDrive "good" renderer and 32 kHz sound. Only options you change are saved.
- **Core build flags**: every core is compiled through `tools/vita-cc/arm-vita-eabi-gcc|g++`
  (first on PATH during core builds), which appends `EMUSTATION_CORE_FLAGS` (`-O3`, Cortex-A9,
  NEON, hard float) after the core's own flags. Core sources live in
  `~/.cache/emustation-cores/<hash>` when the build folder's path has a space, because PicoDrive's
  Makefile can't handle one.
- **PicoDrive's struct offsets**: its ARM assembly reads `pico/pico_int_offs.h`, which
  `tools/mkoffsets.sh` generates by compiling probes and reading them back with plain `readelf`.
  macOS has none, so `tools/vita-cc/readelf` stands in with `arm-vita-eabi-readelf`. Without it
  every offset is 0 and games crash in `BackFill` (`pico/draw_arm.S`). `tools/isolate_core.sh`
  fails the build if `OFS_EST_HighCol` comes out 0. It deletes the header and the core's objects so
  the next build regenerates and recompiles them; PicoDrive's Makefile doesn't rebuild the
  assembly when only the header changes.
- **Cores' internal names clash** with each other and with the frontend (Genesis Plus GX has its
  own `audio_init` and `state_save`). `tools/isolate_core.sh` merges each core into one object
  and hides everything except `retro_*`, so this kind of clash can't happen.
- **newlib on the Vita lacks `posix_memalign`**, and dynarec cores expect `getVMBlock()`. Both
  are provided in `src/runner/vita_compat.c`.
- **Controller port 1 (PS TV pads) is only read when a DS3/DS4 is paired.** Reading the empty
  port on a handheld can return garbage button bits.
- **vita-elf-create needs about 3.4 KiB free after the code segment.** The data segment starts
  at the next 64 KiB boundary, so builds failed at random as code grew ("segment 1 overlaps").
  The build defines the SDK linker script's `__sce_headroom` symbol (8 KiB) to fix this for good.

### Lessons from running in Vita3K
- **Textured `SDL_RenderGeometry` draws nothing on the Vita backend**, while plain
  `SDL_RenderCopy` works. Shapes still use untextured geometry. Cover art gets its rounded corners
  baked into its alpha when it's decoded (`art.c`) and is drawn with a plain copy.
- **`SDL_RenderReadPixels` returns garbage on the Vita backend.** Save-state thumbnails are built
  on the CPU from a copy of the core's last frame (`video_snapshot`).
- **Vita3K's texture cache doesn't notice in-place writes to the streaming game texture**, so the
  game picture freezes while the game keeps running. Turn off *Settings → GPU → Texture cache* in
  Vita3K to see game video. Real hardware reads texture memory directly.
- Testing tips: after a LoadExec, click Vita3K's game window to give it keyboard focus. Hold
  keys for at least one frame. On this Mac, Vita3K's mouse-to-touch mapping is offset by the
  window's title area.

## 9. Roadmap

1. **Hardware test**: LoadExec round trip, audio, gpSP dynarec (`getVMBlock`), memory numbers, frame pacing on a real 60 Hz panel.
2. Zipped ROMs: extract into memory with miniz when the core doesn't need a full path.
3. A per-game override layer (`games/<sys>/<rom>.ini`) on top of the per-system one.
4. Turbo buttons, button remapping UI.
5. Bezels/overlays for GB/GBA/GG (an image under the game frame, chosen per system).
6. Shaders through `SDL_GXM` custom shaders or vitaGL (needs `libshacccg.suprx` on the user's console).
7. A scraper companion: a desktop script that fetches libretro-thumbnails into `media/`.
8. Search (Vita IME) and a "Recently added" collection.
