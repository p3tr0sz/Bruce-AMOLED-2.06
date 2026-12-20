# Host unit tests

Unit tests of the firmware's pure logic, built for the host with PlatformIO's `native` platform and
Unity. They run in a few seconds with no board attached.

```sh
~/.platformio/penv/bin/pio test -d tests/unit                    # all suites
~/.platformio/penv/bin/pio test -d tests/unit -f test_clock_logic  # one suite
```

This is a separate PlatformIO project because the root `platformio.ini` gives every environment
ESP32 board settings through its `[env]` section, and the native platform can't build with them.

## Suites

- `test_clock_logic`: alarm scheduling (`secondsUntil`, `dueAt`), the 3-ring auto-snooze limit,
  and `millis()` wrap-around, from `src/modules/others/clock_logic.h`.

## Adding a suite

Code under test must build without Arduino: move the logic into a plain header (as
`clock_logic.h` is) and have the firmware call it. Then add
`test/test_<name>/test_main.cpp` and include headers relative to `src/`.

CI runs these suites and the simulator UI tests in `.github/workflows/tests.yml`.
