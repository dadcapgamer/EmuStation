#!/bin/sh
# isolate_core.sh <output.a>   (run from a libretro core's source dir after `make platform=vita`)
#
# Merges the core's static library into one relocatable object and hides every symbol except the
# libretro API (retro_*) and the dynarec size hint, so core internals such as audio_init or
# state_save can never collide with EmuStation, libretro-common, SDL or newlib.
set -e
out="$1"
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
