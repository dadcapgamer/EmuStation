#!/bin/sh
# Renders EmuStation's specimens (every menu screen and the quick menu) into design/specimens.
# Needs the desktop build (build/) with its demo data; runs headless.
cd "$(dirname "$0")/.." || exit 1
out="$PWD/design/specimens"
mkdir -p "$out"
b="$PWD/build"
export EMUSTATION_DATA="${EMUSTATION_DATA:-$b/demo}" EMUSTATION_ASSETS="$b" EMUSTATION_ALL_CORES=1
# the start-over dialog needs a resume point to start over from
mkdir -p "$EMUSTATION_DATA/states/gba" && [ -f "$EMUSTATION_DATA/states/gba/Anguna (World).auto" ] ||
  printf 'demo' > "$EMUSTATION_DATA/states/gba/Anguna (World).auto"
for s in "01_library:" "02_systems:R" "03_favorites:R,R" "04_settings:R,R,R" "05_games:R,ok" \
         "06_game_sheet:tri" "07_system_sheet:R,tri" "08_start_over:tri,d,d,d,d,ok"; do
  rm -f "$EMUSTATION_DATA/session.ini"
  tools/shot.sh "$out/${s%%:*}.png" "${s#*:}"
done
rm -f "$EMUSTATION_DATA/session.ini"
rom="$(ls "$EMUSTATION_DATA"/roms/gb/*EmuStation* 2>/dev/null | head -1)"
if [ -n "$rom" ] && [ -f "$b/cores/gambatte_libretro.dylib" ]; then
  for s in "09_quick_menu:2" "10_quick_menu_display:12"; do
    (cd "$b" && EMUSTATION_CORES="$b/cores" EMUSTATION_SHOT="$out/${s%%:*}.png" EMUSTATION_SHOT_MENU="${s#*:}" EMUSTATION_SHOT_FRAME=200 \
      ./emustation_runner --core gambatte --system gb --rom "$rom" >/dev/null 2>&1)
  done
else
  echo "skipped the quick menu: needs build/cores/gambatte_libretro.dylib and a roms/gb/*EmuStation* test ROM"
fi
ls "$out"
