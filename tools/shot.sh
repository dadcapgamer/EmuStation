#!/bin/sh
# Headless screenshot of the desktop frontend for design review.
#   tools/shot.sh out.png "r,r,ok,d"     (tokens: u d l r L R ok back tri sq start select)
cd "$(dirname "$0")/../build" || exit 1
export EMUSTATION_DATA="${EMUSTATION_DATA:-$PWD/demo}" EMUSTATION_ASSETS="$PWD"
EMUSTATION_SHOT="$1" EMUSTATION_SCRIPT="$2" ./emustation >/dev/null 2>&1 &
pid=$!
for i in $(seq 1 60); do kill -0 $pid 2>/dev/null || exit 0; sleep 0.25; done
kill $pid
