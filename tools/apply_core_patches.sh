#!/bin/sh
# apply_core_patches.sh <patch dir>   (run from a libretro core's source dir, after checkout)
#
# Applies cores/patches/<core>/*.patch in name order. A patch that is already in the tree is
# skipped, so running it again (a re-configure, a shared source cache) is harmless.
set -e
dir="$1"
[ -d "$dir" ] || exit 0
for p in "$dir"/*.patch; do
  [ -f "$p" ] || continue
  if git apply --reverse --check "$p" 2>/dev/null; then
    echo "apply_core_patches: $(basename "$p") already applied"
  else
    git apply "$p"
    echo "apply_core_patches: applied $(basename "$p")"
  fi
done
