#!/bin/sh
# One-command pre-push check: build both watch firmwares and run the UI smoke tests.
#   scripts/check.sh            build firmwares + run the visual-regression suite
#   scripts/check.sh --sim      skip the firmware builds, only the simulator suite
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
PIO=~/.platformio/penv/bin/pio

if [ "$1" != "--sim" ]; then
  echo "== building firmware: lilygo-t-watch-ultra"
  "$PIO" run -e lilygo-t-watch-ultra
  echo "== building firmware: waveshare-amoled-2-06"
  "$PIO" run -e waveshare-amoled-2-06
fi

echo "== building simulator"
cmake -S "$ROOT/simulator" -B "$ROOT/simulator/build" >/dev/null
cmake --build "$ROOT/simulator/build" -j >/dev/null

echo "== UI smoke tests"
cd "$ROOT/simulator/tests" && python3 run.py
