#!/bin/sh
# Renders Crescent's specimens (every menu screen and the quick menu) into design/specimens.
# Needs the desktop build (build/) with its demo data; runs headless.
cd "$(dirname "$0")/.." || exit 1
out="$PWD/design/specimens"
mkdir -p "$out"
b="$PWD/build"
export CRESCENT_DATA="${CRESCENT_DATA:-$b/demo}" CRESCENT_ASSETS="$b" CRESCENT_ALL_CORES=1
# the start-over dialog needs a resume point to start over from
mkdir -p "$CRESCENT_DATA/states/gba" && [ -f "$CRESCENT_DATA/states/gba/Anguna (World).auto" ] ||
  printf 'demo' > "$CRESCENT_DATA/states/gba/Anguna (World).auto"
for s in "01_library:" "02_systems:R" "03_favorites:R,R" "04_settings:R,R,R" "05_games:R,ok" \
         "06_game_sheet:tri" "07_system_sheet:R,tri" "08_start_over:tri,d,d,d,d,ok"; do
  rm -f "$CRESCENT_DATA/session.ini"
  tools/shot.sh "$out/${s%%:*}.png" "${s#*:}"
done
rm -f "$CRESCENT_DATA/session.ini"
rom="$(ls "$CRESCENT_DATA"/roms/gb/*Crescent* 2>/dev/null | head -1)"
if [ -n "$rom" ] && [ -f "$b/cores/gambatte_libretro.dylib" ]; then
  for s in "09_quick_menu:2" "10_quick_menu_display:9"; do
    (cd "$b" && CRESCENT_CORES="$b/cores" CRESCENT_SHOT="$out/${s%%:*}.png" CRESCENT_SHOT_MENU="${s#*:}" CRESCENT_SHOT_FRAME=200 \
      ./crescent_runner --core gambatte --system gb --rom "$rom" >/dev/null 2>&1)
  done
else
  echo "skipped the quick menu: needs build/cores/gambatte_libretro.dylib and a roms/gb/*Crescent* test ROM"
fi
ls "$out"
