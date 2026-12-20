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
- `test_ducky`: the DuckyScript 3.0 parser. Covers expression evaluation (precedence,
  associativity, 16-bit wrap, errors, depth limit, variables, built-ins and calls), `VAR`
  assignments, `DEFINE` substitution, and the IF / WHILE / FUNCTION jump table with its error
  messages. Code under test: `src/modules/badusb_ble/ducky_expr.cpp` and `ducky_program.cpp`.
  The manual on-device payloads in `src/modules/badusb_ble/tests/` still cover typing and the
  HID side.

## Adding a suite

Code under test must build without the hardware. Move the logic into its own file that needs at
most Arduino's `String` (as `clock_logic.h` and `ducky_program.cpp` do) and have the firmware
call it. `shim/Arduino.h` provides a minimal `String`; extend it when new code needs more. Then
add `test/test_<name>/test_main.cpp` and include files relative to `src/`. Since
`test_build_src = no`, a suite `#include`s the `.cpp` files it tests.

CI runs these suites and the simulator UI tests in `.github/workflows/tests.yml`.
