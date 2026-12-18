# Third-party notices: EmuStation

EmuStation's own code is MIT licensed (see `LICENSE`). The emulation itself comes from libretro
cores written by others, under their own licences.

## How the cores are combined

Each core is linked into its own runner executable (`<core>_libretro.self` in the VPK), together
with EmuStation's runner code, Astro and libretro-common. So:

- A runner built with a **GPL** core is, as a whole, distributed under the GPL v2. EmuStation's
  MIT code is GPL-compatible. The complete source for every runner is this repository, Astro, and
  the core at the commit listed below.
- The **non-commercial** cores (Snes9x 2005, Snes9x 2010, Genesis Plus GX, PicoDrive) each sit in
  their own runner and are never linked with GPL code. Their terms forbid selling them or bundling
  them with anything sold. EmuStation is free, and builds of it must stay free.
- The menu app (`eboot.bin`) contains no core code.

Each core's licence text ships in the VPK as `licenses/<core>.txt`.

## Cores in the default build

| Core | Systems | Licence | Source (pinned commit) |
|---|---|---|---|
| FCEUmm | NES | GPL v2 | [libretro-fceumm](https://github.com/libretro/libretro-fceumm) `fb919fb` |
| Nestopia UE | NES | GPL v2 | [nestopia](https://github.com/libretro/nestopia) `d613c2c` |
| Snes9x 2005 | SNES | Snes9x licence (non-commercial) | [snes9x2005](https://github.com/libretro/snes9x2005) `a79dfe9` |
| Snes9x 2010 | SNES | Snes9x licence (non-commercial) | [snes9x2010](https://github.com/libretro/snes9x2010) `82904a9` |
| Supafaust | SNES | GPL v2 | [supafaust](https://github.com/Rinnegatamante/supafaust) `565a5a3` |
| Gambatte | Game Boy, Game Boy Color | GPL v2 | [gambatte-libretro](https://github.com/libretro/gambatte-libretro) `b14881d` |
| gpSP | Game Boy Advance | GPL v2 | [gpsp](https://github.com/libretro/gpsp) `5819380`, with EmuStation's patches (below) |
| VBA Next | Game Boy Advance | GPL v2 | [vba-next](https://github.com/libretro/vba-next) `3368846` |
| Genesis Plus GX | Mega Drive, Master System, Game Gear | Genesis Plus GX licence (non-commercial) | [Genesis-Plus-GX](https://github.com/libretro/Genesis-Plus-GX) `51348f6` |
| PicoDrive | Mega Drive, Master System | PicoDrive licence (non-commercial) | [picodrive](https://github.com/libretro/picodrive) `1890c29` |

The full commit hashes are in `cores/cores.cmake`.

gpSP is modified: EmuStation applies the patches in `cores/patches/gpsp/` (in name order, by
`tools/apply_core_patches.sh`) before building it. They change how its recompiler handles games that
rewrite their own code in RAM, and stay under gpSP's licence (GPL v2). Optional cores (Beetle PCE Fast, RACE, Beetle
WonderSwan, Stella 2014) aren't in the default build; if you add them, their licences ship the
same way.

## Other components

| Component | Where | Licence |
|---|---|---|
| libretro-common | fetched at build time, commit `ae22deb` | MIT |
| `libretro.h` | `third_party/libretro/` | MIT |
| stb_image, stb_image_write, by Sean Barrett | `third_party/stb/` | Public domain or MIT, your choice |
| Astro, with its fonts, icons and libraries | `../astro` | MIT; see Astro's `THIRD_PARTY_NOTICES.md` |
| media-common's folder browser (frontend only) | `../media-common` | MIT |
| System logos: Monochrome Gaming Logos, by HVR88 | `assets/logos/` | **No licence stated**; see below |

## System logos

The logos come from [Monochrome Gaming Logos](https://github.com/HVR88/Monochrome-Gaming-Logos).
That collection doesn't state a licence, and its author notes that many of the images are
trademarks of their owners. They are used here only to identify each system, with no affiliation
with or endorsement by the rights holders. Before a public release, get the author's permission
or replace them (see `assets/logos/CREDITS.md`).

EmuStation includes no games and no BIOS files.
