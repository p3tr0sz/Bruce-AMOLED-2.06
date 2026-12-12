# Bruce simulator

Runs the UI of this firmware on your computer, in an SDL2 window, so menus and layouts
can be checked without flashing the watch.

It simulates one board: the **Waveshare ESP32-S3-Touch-AMOLED-2.06** (410x502, rounded
corners, touch, BOOT and PWR buttons).

```sh
brew install sdl2 cmake        # macOS; on Debian/Ubuntu: apt install libsdl2-dev cmake
simulator/run.sh
```

The first build downloads the same libraries the firmware uses (Arduino_GFX, ArduinoJson,
PNGdec, ...) and takes a couple of minutes.

## Controls

| Input | Board |
| --- | --- |
| Mouse click / drag | Finger on the touch panel: tap / swipe (a swipe to the right goes back) |
| `Enter` / `Space` | BOOT button (select) |
| `Esc` | PWR button: hold for 3 s for the power menu |
| `F1` | Corners: bezel mask / x-ray / raw panel |
| `F2` | Save `screenshot-N.png` |
| `F3` | Toggle the strict CO5300 model |
| `+` / `-` | Battery level |
| `C` | Charger plugged in / out |
| `Q` | Quit |

The **x-ray** corner mode keeps the pixels hidden behind the rounded bezel visible, tinted
red, which shows at a glance what a layout loses in the corners.

## What is real and what is not

The firmware sources are compiled unmodified. The simulator replaces the hardware under
them, not the code:

- **Real:** `src/main.cpp`, everything the UI is made of in `src/core` (display, menus,
  keyboard, settings, themes, file browser), the board's own `interface.cpp`, the display
  backend `lib/DisplayDrivers/src/backends/ardgfx.cpp`, the input layer in `src/hal`
  and the Arduino_GFX CO5300 driver.
- **Simulated hardware:** the CO5300 panel (it receives the driver's real command stream
  on a fake QSPI bus), the FT3168 touch controller on I2C, the AXP2101 battery and power
  key, GPIO, FreeRTOS tasks (host threads), LittleFS / SD / NVS (host directories).
- **Not built:** Wi-Fi, BLE, RF, NRF24, IR, RFID, LoRa, GPS, Ethernet, the JS interpreter,
  the WebUI and the serial command line. Their menu entries are there; opening one shows
  "Not in simulator" and returns to the main menu.

The panel model is **strict** by default: like the real panel, it ignores a write into
a one-row-high address window and a window that was not filled completely. The board
avoids both by drawing into a full-screen canvas and flushing whole frames (`USE_CANVAS`,
see the board's `.ini`); drawing code that goes around the canvas stays invisible here
too. `--no-strict` (or `F3`) turns that off, and the number of dropped writes is printed
on exit.

The simulator needs the `lib/DisplayDrivers` submodule:
`git submodule update --init lib/DisplayDrivers`.

## Files

`simulator/data/` is the board's storage, created on first run and ignored by git:

- `sd/` - the SD card (seeded from `sd_files/`). Delete the directory to run without a card.
- `littlefs/` - internal flash file system.
- `nvs/` - `Preferences`.

Delete `simulator/data` for a factory-fresh board.

## Scripting and screenshots

For repeatable checks, drive the simulator from a script, with or without a window:

```sh
simulator/build/bruce-sim --data simulator/data --headless \
  --script "wait 9000; shot menu.png; boot; wait 800; shot wifi.png; quit"
```

| Command | Effect |
| --- | --- |
| `wait <ms>` | Let the firmware run |
| `tap <x> <y> [ms]` | Touch at panel coordinates |
| `swipe <x1> <y1> <x2> <y2> [ms]` | Drag the finger between two points (default 250 ms) |
| `boot [ms]` | Press BOOT |
| `pwr` / `pwrlong` | Short press of PWR / held for 3.5 s (power menu) |
| `battery <0-100>`, `charging <0\|1>` | Battery state |
| `corners <0\|1\|2>` | Raw / bezel mask / x-ray |
| `strict <0\|1>` | Strict panel model |
| `shot <file.png>` | Save the screen |
| `quit` | Exit |

Commands are separated by `;` or newlines; `--script-file` reads them from a file. The
boot animation takes about 8 s unless a key or tap skips it.

Other options: `--scale N`, `--trace-panel` (log display controller commands),
`--quiet-stubs`.

## Layout

| Path | Content |
| --- | --- |
| `host/` | The virtual board and the SDL front end |
| `shim/core`, `shim/net` | Arduino and ESP-IDF headers for the host |
| `shim/vendor/arduino-esp32` | `String`, `Print`, `Stream`, `FS` from arduino-esp32 (LGPL-2.1) |
| `shim/libs` | Empty stand-ins for peripheral libraries (NimBLE, RF24, ...) so firmware headers compile |
| `stubs/` | Entry points of the modules that are not built |
| `tools/gen_stubs.py` | Regenerates `stubs/generated_stubs.cpp` |

### After changing the firmware

- New source file in `src/core`: add it to `FW_SOURCES` in `CMakeLists.txt`.
- New build flag in `boards/waveshare-amoled-2-06/*.ini`: mirror it in `BOARD_DEFS`.
- Link fails with undefined symbols (a menu calls a new module function): build, then run
  `simulator/tools/gen_stubs.py simulator/build` and build again.

## Limits

- Timing is the host's: drawing is far faster than over QSPI, so flicker and slow redraws
  on the device do not show up here.
- AMOLED image retention is not modelled.
- Colours are plain RGB565 to sRGB; the panel's gamut and brightness curve are not modelled.
- Built and tested on macOS (Apple clang, x86_64) only.
