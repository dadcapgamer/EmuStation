#!/bin/sh
# isolate_core.sh <output.a>   (run from a libretro core's source dir after `make platform=vita`)
#
# Merges the core's static library into one relocatable object and hides every symbol except the
# libretro API (retro_*) and the dynarec size hint, so core internals such as audio_init or
# state_save can never collide with EmuStation, libretro-common, SDL or newlib.
set -e
out="$1"
# PicoDrive's ARM assembly takes struct offsets from a header generated at build time with readelf
# (tools/vita-cc/readelf). If that ever breaks, every offset is 0 and the core crashes on the Vita,
# so stop here instead. The header and the core's objects are deleted so the next build regenerates
# the header and recompiles everything (PicoDrive's Makefile doesn't rebuild the .o files when only
# the header changes).
if [ -f pico/pico_int_offs.h ] && ! grep -Eq 'OFS_EST_HighCol[[:space:]]+0x0*[1-9a-fA-F]' pico/pico_int_offs.h; then
  echo "isolate_core: pico/pico_int_offs.h has no real struct offsets (OFS_EST_HighCol is 0 or missing);" >&2
  echo "isolate_core: readelf failed during the PicoDrive build. Deleted the header and objects; fix and rebuild." >&2
  rm -f pico/pico_int_offs.h
  find . -name '*.o' ! -path './.git/*' -delete
  find . -name '*_libretro_vita.a' -delete
  exit 1
fi
lib=$(find . -name '*_libretro_vita.a' | head -1)
[ -n "$lib" ] || { echo "isolate_core: no *_libretro_vita.a found in $(pwd)" >&2; exit 1; }
arm-vita-eabi-ld -r --whole-archive "$lib" -o core_merged.o
# C++ cores (Nestopia) also carry weak template instantiations from libstdc++'s headers. The
# runtime's own objects may need them (e.g. basic_string<wchar_t>::_M_construct), so weak C++
# symbols stay global; the linker merges identical copies, so they cannot clash.
arm-vita-eabi-nm core_merged.o | awk '($2 == "W" || $2 == "V") && $3 ~ /^_Z/ { print $3 }' > core_keep.txt
keep=""
[ -s core_keep.txt ] && keep="--keep-global-symbols=core_keep.txt"   # objcopy fails on an empty list
arm-vita-eabi-objcopy -w --keep-global-symbol='retro_*' --keep-global-symbol='_newlib_vm_size_user' $keep core_merged.o
rm -f "$out"
arm-vita-eabi-ar rcs "$out" core_merged.o
echo "isolate_core: $lib -> $out"
