# arduino-esp32 core sources

`String`, `Print`, `Stream` and the `FS` classes of the Arduino core for ESP32, taken from
[espressif/arduino-esp32](https://github.com/espressif/arduino-esp32) tag `3.3.0`
(commit `dbaf6a3226317a7c5e452e7b8a15e54c86bc2b6a`), LGPL-2.1-or-later - see `LICENSE.md`.

They are compiled for the host so the simulated firmware uses the same string and file
semantics as on the device. The files are unmodified except for `vfs_api.cpp`, where two
lines are marked `bruce-sim:` (an extra include and a `const` qualifier).
