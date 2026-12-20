# Watch UI smoke tests

Visual-regression tests for the watch UI, run on the SDL simulator. Each scenario drives the UI
to a screen and screenshots it; the runner compares every screenshot to a committed baseline,
pixel for pixel, and fails on any difference beyond a small tolerance. This catches UI
regressions — a shifted row, a colour change, a layout that broke on a refactor — without a watch
on the bench.

## Run

```sh
# build the simulator once (or after changing UI code)
cmake -S simulator -B simulator/build && cmake --build simulator/build -j

cd simulator/tests
python3 run.py                     # run every scenario, compare to baselines
python3 run.py home power_menu     # only the named scenarios
python3 run.py --list              # list scenario names
python3 run.py --update            # re-capture the baselines (after an INTENTIONAL UI change)
```

## Sanitizer run

The same scenarios run against a simulator built with AddressSanitizer and UndefinedBehaviorSanitizer
catch memory errors (use-after-free, overflows) and undefined behaviour in the UI code:

```sh
cmake -S simulator -B simulator/build-asan -DBRUCE_SIM_SANITIZE=address,undefined
cmake --build simulator/build-asan -j
BRUCE_SIM=simulator/build-asan/bruce-sim BRUCE_SIM_TIMEOUT=300 python3 simulator/tests/run.py
```

`BRUCE_SIM` selects the simulator binary and `BRUCE_SIM_TIMEOUT` raises the per-scenario timeout
(in seconds; the sanitizer build is slower). A scenario fails on any sanitizer report, even if
the simulator exits cleanly, and its stderr is saved as `out/<scenario>.stderr.txt`. On Linux, set
`ASAN_OPTIONS=detect_leaks=0`: the firmware never frees its globals, so leak reports at exit are
noise.

No third-party packages — the PNG comparison is pure standard-library Python 3.

A failure writes `out/<scenario>__<shot>.expected.png`, `.actual.png` and `.diff.png` (changed
pixels in red) so you can see what moved.

## What is covered

`home`, `app_list`, `menu_wifi`, `menu_ble`, `menu_files`, `menu_config`, `menu_display`,
`menu_screenoff`, `power_menu`, `status_panel`.

The keyboard is not in the automated set: the simulator stubs WiFi ("Not in simulator"), so the
flows that open it (network password, hidden SSID) cannot run headless, and the file-browser
long-press that also opens it is timing-dependent without a display. `scenarios/keyboard.txt.manual`
keeps the recipe for driving it by hand in the windowed simulator.

## Writing a scenario

A scenario is a simulator script (one command per line) in `scenarios/<name>.txt`. Commands are
the simulator's own (`tap x y [ms]`, `swipe x1 y1 x2 y2 [ms]`, `pwr`, `pwrlong`, `wait ms`,
`shot <name>.png`, …; see `simulator/README.md`). Boot takes ~9 s, so start with `wait 9000`.
Take one or more shots; each becomes `baselines/<scenario>__<shotname>.png`.

The clock is live (the simulator reads the host time), so mask the areas that show the time with
directives at the top of the file:

```
# ignore_top 230       ignore the top N rows (the home face's big clock, or a status bar)
# ignore 10 60 200 40  ignore the rectangle x y w h (repeatable)
```

Add the scenario, run `python3 run.py <name>` to eyeball `out/<name>/`, then
`python3 run.py --update <name>` to record its baseline. Commit the baseline PNGs with the code.
