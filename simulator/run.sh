#!/bin/sh
# Build the simulator if needed and start it. Extra arguments go to bruce-sim
# (try --help). The first run seeds the simulated SD card from ../sd_files.
set -e
here=$(cd "$(dirname "$0")" && pwd)
build="$here/build"
data="$here/data"

[ -f "$build/Makefile" ] || [ -f "$build/build.ninja" ] || cmake -S "$here" -B "$build"
cmake --build "$build" -j

if [ ! -d "$data" ]; then
    mkdir -p "$data"
    cp -R "$here/../sd_files" "$data/sd"
fi
exec "$build/bruce-sim" --data "$data" "$@"
