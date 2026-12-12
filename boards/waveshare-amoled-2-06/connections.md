# Waveshare ESP32-S3-Touch-AMOLED-2.06

Official references:
- https://www.waveshare.com/wiki/ESP32-S3-Touch-AMOLED-2.06
- https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-2.06

## MCU / memory

| What | Value |
|---|---|
| MCU | ESP32-S3R8 @ 240 MHz |
| Flash | 32 MB QSPI (the image uses the first 16 MB, `custom_16Mb.csv`) |
| PSRAM | 8 MB OPI (`qio_opi`) |
| USB | Native USB (CDC on boot) |

## Display (CO5300 AMOLED 410x502, QSPI)

| Pin | GPIO |
|---|---|
| CS | 12 |
| SCK | 11 |
| D0 | 4 |
| D1 | 5 |
| D2 | 6 |
| D3 | 7 |
| RST | 8 |

Panel window: column offset 22, row offset 0. Not inverted.
Brightness: CO5300 register (no backlight pin) — `_setBrightness()`.

The panel drops a write whose window is one row high, so the board draws into a
full-screen framebuffer (`USE_CANVAS`) and `interface.cpp` pushes it to the
glass from its own task whenever the contents change.

The glass has rounded corners of about 90 px radius. The UI is laid out for a
rectangle, so the ends of the status bar and of the touch footer sit under the
corners.

## Touch (FT3168, I2C 0x38)

| Pin | GPIO |
|---|---|
| SDA / SCL | 15 / 14 (system I2C) |
| INT | 38 |
| RST | 9 |

Read at register level in `interface.cpp`; reports display pixels.

## System I2C (SDA 15 / SCL 14)

| Device | Address |
|---|---|
| AXP2101 PMU | 0x34 |
| FT3168 touch | 0x38 |
| PCF85063 RTC | 0x51 (not used yet) |
| QMI8658 IMU | 0x6B (not used) |

## Buttons

| Button | Wiring | Function |
|---|---|---|
| BOOT | GPIO 0 | short = Next, double = Prev, long = Sel, extra long = Esc |
| PWR | AXP2101 power key (read over I2C) | short = Esc; turns the watch back on after power off |

## microSD (SDMMC pins, used in SPI mode)

| Pin | GPIO |
|---|---|
| SCK (CLK) | 2 |
| MOSI (CMD) | 1 |
| MISO (D0) | 3 |
| CS | 17 |

## Not on this board

No IR LED, no RF/NRF24/NFC/LoRa radio, no GPS and no expansion header.

## Flashing

Flash the merged image at address 0x0. Writing the application image alone at
0x0 leaves the board in a watchdog reset loop.
