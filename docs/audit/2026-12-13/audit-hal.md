# Audit: HAL, boards, runtime skeleton (concurrency lens)

Build context: Arduino-ESP32 3.3.9, `-Os -flto`, no C++ standard override in the `platformio.ini` flags I read. `TwoWire` in this core has its own per-transaction mutex (`Wire.cpp:419-429`, released in `endTransmission(true)`/`requestFrom`). So unlocked I2C users cannot interleave bytes on the wire. What stays unprotected is the shared `rxBuffer` between `requestFrom()` and `read()`, multi-transaction sequences, and `end()`/`begin()`. Nothing was built or run; every finding is from reading the code.

## Findings

**1. [HIGH] [correctness] `boards/waveshare-amoled-2-06/interface.cpp:257-263` and `boards/lilygo-t-watch-ultra/interface.cpp:314-320` — a short power-key press opens the power menu about half the time (fork)**
- Evidence: `keyDownMs = pmuTm | 1;` ... `if (keyDownMs && pmuTm - keyDownMs >= 3000) { keyDownMs = 0; requestPowerMenu(); }` (T-Watch is the same with `now`).
- Failure scenario: the press is seen at an even `millis()` value, so `keyDownMs = pmuTm + 1`. In the same pass `pmuTm - keyDownMs` is `0xFFFFFFFF`, which is `>= 3000`, so `requestPowerMenu()` fires at once. `takePowerMenuRequest()` accepts it for 1.5 s, so the menu opens instead of only waking the screen.
- Fix sketch: keep a separate `bool keyDown` plus the unmodified timestamp, or skip the hold test in the pass that set it.
- Confidence: high (arithmetic; not run on hardware).

**2. [MEDIUM] [race] `src/core/bus_HAL.cpp:374-385, 406-412, 446-466` — the lease path on `sys_i2c` never takes the bus lock (upstream path, fork lock not wired in)**
- Evidence: `leaseSys()` returns `getSysI2CBus()` with no lock; `i2cProbe()` does `wire->beginTransmission(addr); return wire->endTransmission() == 0;`. `SysI2CGuard` appears only in the T-Watch `interface.cpp` (4 sites) and `lib/RTC/pcf85063_RTC.cpp`.
- Both watches set `i2c_bus == sys_i2c`, so every lease user lands on the touch/PMU bus unlocked: `i2c_finder.cpp`, `modules/wire/i2c_bus.cpp`, `bjs_interpreter/i2c_js.cpp`, the PN532/RFID2 I2C drivers.
- Failure scenario: main task does `requestFrom()` on a module, and Wire's internal lock is released. InputHandler (priority 2, every 15-40 ms) runs the touch `requestFrom()`, resetting `rxIndex` and overwriting `rxBuffer`. Main's `read()` then returns touch bytes, and the reverse gives a phantom touch coordinate.
- Fix sketch: have `I2CLease` on `Sys` expose a guard, or take `sysI2CLock` inside a transfer helper; at minimum lock in `i2cProbe`/`i2cScanAll`.
- Confidence: high on the missing lock; medium on how often it bites.

**3. [MEDIUM] [race/design] `boards/waveshare-amoled-2-06/interface.cpp:44-50` — the Waveshare board uses a private mutex, not `sysI2CLock` (fork)**
- Evidence: `static SemaphoreHandle_t i2cMutex = nullptr; static inline void i2cLock() { if (i2cMutex == nullptr) i2cMutex = xSemaphoreCreateRecursiveMutex(); ...`
- Failure scenario: any generic code that correctly takes `sysI2CLock()` (the PCF85063 driver if `HAS_RTC` is enabled later, or a fixed lease path from finding 2) still races with FT3168/AXP2101 polling, because the two locks are unrelated.
- Today no Waveshare code calls `sysI2CLock` (`HAS_RTC` is not set; the clock is `ESP32Time`), so the damage is limited to finding 2.
- Fix sketch: delete `i2cMutex` and use `SysI2CGuard` as the T-Watch does; this also removes four manual lock/unlock pairs.
- Confidence: high.

**4. [MEDIUM] [race] `src/main.cpp:111` -> `src/core/bus_HAL.cpp:549-582` — bus recovery tears down Wire with no bus lock (upstream)**
- Evidence: `checkAndRecoverSysI2CBus(); InputHandler();` and inside `if (wire) wire->end(); ... pinMode(scl, OUTPUT_OPEN_DRAIN); ... wire->begin(sda, scl, sysClock);`. Only the M5 branch has `trylockSysI2CBus()`.
- Failure scenario: a real wedge triggers recovery in InputHandler while the main task is inside `PPM.getBatteryPercent()` under `SysI2CGuard`. `end()` calls `freeWireBuffer()`; main's next `write()` does `txBuffer[txLength++] = data` on freed or null memory, or its transaction runs while the pins are bit-banged.
- Fix sketch: take `SysI2CGuard` (try-lock, skip the round if busy) around the end/bit-bang/begin section.
- Confidence: medium (needs a stuck bus to trigger; the path is confirmed).

**5. [MEDIUM] [race] `boards/lilygo-t-watch-ultra/interface.cpp:283-294` — the I2C lock and `inputLock` are held across a 200 ms sleep (fork)**
- Evidence: `SysI2CGuard bus; ... const uint8_t event = hal_touch_gesture_feed(down, t);`, then `gesture.cpp:96` `phase = wakeUpScreen() ? ...`, then `display.cpp:288` `vTaskDelay(pdMS_TO_TICKS(200));`.
- Failure scenario: tapping a dark screen makes the input task sleep 200 ms holding both locks. The main task's `_rtc.getTimeStruct()`, `getBattery()`, `check()` and `checkSwipe()` block for that time, so the first frame after wake stalls.
- Fix sketch: scope the guard to `hal_touch_read()` and the `drv.*` calls only; feed the gesture layer outside it.
- Confidence: high.

**6. [MEDIUM] [correctness] `src/core/mykeyboard.cpp:1505-1513` — deep sleep is entered with the panel still on and the flush task live**
- Evidence: `esp_sleep_enable_ext0_wakeup(...); esp_deep_sleep_start();` with nothing before it; `tft_display::sleep(bool) {}` is empty in `ardgfx.cpp`.
- Failure scenario: "Deep Sleep" from the power menu leaves the AXP2101 display rail and CO5300 untouched, so the AMOLED likely keeps showing the last frame (drain, burn-in). The flush task may also be cut mid-window.
- The T-Watch `powerOff()` does drop `EXPANDS_DISP_EN`; the deep-sleep path does not.
- Fix sketch: add a board hook that takes `CanvasFlushPause`, sends display-off / brightness 0, and cuts the display rail before sleeping.
- Confidence: medium (code path confirmed; panel behaviour in deep sleep not verified on hardware).

**7. [MEDIUM] [correctness] `src/hal/display/canvas_flush.cpp:91-96` — if the staging buffer cannot be allocated, the full frame is resent on every pass, forever (fork)**
- Evidence: `if (stagedPixels != (size_t)w * h) { free(staged); staged = ...ps_malloc(...); stagedPixels = staged ? (size_t)w * h : 0; first = true; }`
- Failure scenario: `ps_malloc` of about 412 kB fails. `stagedPixels` stays 0, so each 25 ms pass retries the allocation and sets `first = true`. All bands go out over QSPI continuously, and the stale-pixel race the commit fixed is back because `src = fb`.
- Fix sketch: track "allocation attempted for this geometry" separately from "have buffer"; retry rarely.
- Confidence: high on the logic; low likelihood, since the allocation happens once at boot.

**8. [MEDIUM] [race] `src/core/powerSave.cpp:31-36`, `src/core/display.cpp:281-295`, `src/main.cpp:120,136-137` — screen power state is shared across tasks with no synchronisation (upstream, made worse by the queued brightness)**
- Evidence: `bool isScreenOff = false; bool dimmer = false;` (plain globals); `isScreenOff = true; fadeOutScreen(startDimmerBright);` in the input task; `wakeUpScreen()` is called from both tasks (`wifi_common.cpp:64`, `mykeyboard.cpp:998`).
- Failure scenario: the input task is in the roughly 0.3-0.5 s fade loop. The main task calls `wakeUpScreen()`, which clears `isScreenOff`/`dimmer` and queues full brightness. The fade then keeps writing lower values down to 0. The screen is black with `isScreenOff == false`, so the next touch is not treated as a wake and acts on an invisible UI until the dimmer timer cycles.
- Related, low: `elapsed = millis() - previousMillis` can underflow to a huge value if another core updates `previousMillis` between the two reads, causing a spurious dim.
- Fix sketch: one owner task for the power state machine, with others posting "activity" via an atomic timestamp; abort the fade when activity is seen.
- Confidence: medium (interleaving reasoned, not reproduced).

**9. [LOW] [race] `src/hal/display/canvas_flush.cpp:78-79` — frame geometry is read outside `busLock` (fork)**
- Evidence: `const int w = canvas->getRotation() & 1 ? canvas->height() : canvas->width();`. `Arduino_GFX::setRotation` writes `_rotation`, then `_width`/`_height`. `CanvasFlushPause` only excludes the send and brightness sections.
- Failure scenario (Waveshare; the canvas owns rotation): the flush task samples between the two writes, gets w/h swapped with the same product, stages with the wrong stride, and sends one garbage frame. `resendAll` repairs it on the next pass. There is no out-of-bounds read, because the pixel count is unchanged.
- Fix sketch: take `busLock` around the geometry read and staging, or snapshot geometry under the pause.
- Confidence: medium.

**10. [LOW] [race] `boards/lilygo-t-watch-ultra/interface.cpp:328-334` — `powerOff()` uses the expander and PMU without the guard (fork)**
- Evidence: `xio.digitalWrite(pin, LOW); ... PPM.shutdown();` with no `SysI2CGuard`.
- Failure scenario: the XL9555 read-modify-write in `digitalWrite` or the `shutdown()` register read is interleaved with a touch poll. The wrong expander bits get written or shutdown is not set, and the device falls through to deep sleep with rails on.
- T-Watch `getBattery()`/`isCharging()` (lines 256-260, 345-348) also skip the `pmuReady` check that Waveshare has.
- Fix sketch: add the guard and the `pmuReady` checks.
- Confidence: high on the missing lock.

**11. [LOW] [race] `src/hal/inputs/gesture.cpp:151-155` — `hal_touch_gesture_cancel()` writes input-task state without `inputLock` (fork)**
- Evidence: `cancelRequested = true; touchPoint.pressed = false; touchSwipe = 0;`
- Failure scenario: the input task is inside `sendTap()` (`touchPoint.x = ...; .pressed = true; AnyKeyPress = true`) while main cancels. The in-flight tap survives the cancel and lands on the new screen. The `cancelRequested` test-then-clear is also non-atomic.
- Fix sketch: wrap the body in `inputLock()`/`inputUnlock()`; make the flag `std::atomic<bool>` with `exchange`.
- Confidence: medium.

**12. [LOW] [correctness] `src/core/settings.cpp:268-275` with both boards' power-key code — the PWR key cannot leave "Sleep" mode, and "panel sleep" is a no-op on CO5300**
- Evidence: the sleep loop waits on `check(AnyKeyPress)`; the PMU key path only calls `wakeUpScreen()` and never sets `AnyKeyPress`. `panelSleep()` only sends SLPIN under `ST7789_*`.
- Failure scenario: the user presses PWR to wake from Sleep and nothing happens. Meanwhile the flush task, touch polling and input task keep running at 80 MHz with the WDTs disabled.
- Fix sketch: set `AnyKeyPress` on the key press; give canvas boards a real panel sleep through the flush task.
- Confidence: high.

**13. [LOW] [design] duplicated board logic between the two `interface.cpp` files (fork)**
- Identical code: `applyBrightness`, `_pre_storage_gpio`, `buttonsCfg`, and the whole power-key state machine, including bug 1.
- Divergent code:
  - `_setBrightness` scales by `255` on Waveshare and `254` on T-Watch.
  - `getBattery()` returns a 5 s cached value and 100 for "no reading" on Waveshare; T-Watch does an uncached I2C read on every status-bar repaint and returns 0.
- Fix sketch: a shared `hal/power/axp2101_watch` helper (key poll, battery, charging) and a shared CO5300 brightness helper.
- Confidence: high.

**14. [LOW] [design] `src/hal/display/canvas_flush.cpp:165-172, 183-192` and `canvas_flush.h:35-38` — fragile RAII and unchecked creation (fork)**
- Evidence: `busLock = xSemaphoreCreateMutex(); xTaskCreate(..., &taskHandle);` with both results unchecked; `CanvasFlushPause` is copyable and wraps a non-recursive mutex.
- Failure scenario: a copied or nested pause in one task double-gives or self-deadlocks. If the mutex allocation fails but the task starts, `xSemaphoreTake(nullptr, ...)` asserts.
- Fix sketch: delete copy/move on the guard; check both results and fall back to "not running".
- Confidence: high (latent; no current caller nests).

**15. [LOW] [correctness] `src/hal/display/canvas_flush.cpp:36-39` — `bandHash` reads `uint16_t` pixels through a `uint32_t*` (fork)**
- Evidence: `const uint32_t *p = reinterpret_cast<const uint32_t *>(px);`
- Failure scenario: strict-aliasing UB under `-flto -Os`; with an odd panel width, odd rows are 2-byte aligned. Both current widths (410, 502) are even, so this is latent.
- Fix sketch: `memcpy` into a `uint32_t`, or hash 16-bit units.
- Confidence: medium.

**16. [LOW] [race] `src/hal/inputs/buttons.cpp:107, 142-159` — the input task draws and re-runs power save under `inputLock` (upstream)**
- Evidence: `checkPowerSaveTime();` then `tft.fillRect(tftWidth - 3, 0, 3, tftHeight, TFT_GREENYELLOW);`
- Failure scenario: on BOOT release it paints `bgColor` strips over whatever the main task is showing (watch face, full-screen image). A fade started from here blocks `check()` on the main task for the whole fade.
- Fix sketch: post a "long-press indicator" request to the UI task; drop the nested `checkPowerSaveTime()` (it already runs at `main.cpp:90`).
- Confidence: high.

**17. [LOW] [leak/race] `src/core/led_control.cpp:780-788` — the LED effect task is deleted from another task (upstream; not built for the watches)**
- Evidence: `vTaskDelete(ledEffectTaskHandle); ledEffectTaskHandle = NULL;`
- Failure scenario: the task is killed mid `FastLED.show()` while it holds a driver lock or is transmitting, leaving the strip or the driver lock stuck.
- Fix sketch: a stop flag, with the task deleting itself.
- Confidence: low — I did not read `ledEffectTask`'s body.

**18. [LOW] [design] `lib/RTC/pcf85063_RTC.cpp:5-6` — the library forward-declares firmware symbols (fork)**
- Evidence: `void sysI2CLock(); void sysI2CUnlock();`
- Consequence: the library no longer links standalone or in the simulator without stubs. The signature is duplicated rather than included, so drift is silent.
- Fix sketch: inject a lock callback or guard type.
- Confidence: high.

## Execution contexts (watch builds)

| Context | Shared state it touches | Protection |
|---|---|---|
| `loopTask` (prio 1, 16 k stack) | UI drawing; consumes input flags; RTC/`getBattery`/`isCharging`; leases; `wakeUpScreen`; `previousMillis`; rotation | `tftMutex` per primitive; `inputLock` in `check`/`checkSwipe`; `SysI2CGuard` (T-Watch) or private `i2cMutex` (Waveshare); none for leases or power state |
| `InputHandler` (prio 2, 4096 stack, every 10 ms) | Writes `*Press`, `touchPoint`, `touchSwipe`; gesture state machine; touch/PMU/haptic I2C; `checkPowerSaveTime` + fade; `isScreenOff`/`dimmer`; bus recovery; `tft.fillRect` | `inputLock` around `InputHandler()`; I2C guard on board calls; none for power state or recovery |
| `canvasFlush` (prio 1, 4096 stack, 25/100 ms) | Reads live framebuffer and canvas geometry; `staged`, `shown[]`; QSPI panel; `pendingBrightness`/`wake`/`resendAll` | Atomics for the three flags; `busLock` for send and brightness only; framebuffer read deliberately unlocked |
| `clockSave`, `updateTimezone`, `wifiConnectTask`, serial-commands task | RTC and time globals; WiFi | RTC goes through `BusGuard` on T-Watch; rest not audited |
| `busy` spinner (fork), `async_serial` | Draws to tft | `tftMutex` only (UI reviewer's scope) |
| ISRs | None on the watch builds. `halEncoderTick` (other boards) has `IRAM_ATTR` and only calls `tick()` | — |
| Timers | None in scope | — |

## Cross-cutting patterns

- The lock was added per board, not per bus: two different mutexes, and the generic lease API bypasses both. The bus owner (`bus_HAL`) should hand out the guard.
- Locks are held across blocking calls (`wakeUpScreen`'s 200 ms delay, the fade loop), usually nested as `inputLock` -> I2C lock. I found no reverse ordering, so no deadlock today.
- Screen power state is a set of plain globals written from two tasks; the queued, last-writer-wins brightness makes orderings observable.
- "Off" on the AMOLED boards means brightness 0 only: no panel sleep, no flush-task suspend, no rail control, and nothing on the deep-sleep path.
- The flush path is correct for the common case: the staged copy closes the stale-pixel race. Its edges (allocation failure, geometry change, creation failure) are unguarded.
- The two watch `interface.cpp` files share about 60 lines of copy-paste, including bug 1.

## Coverage

- **Read fully:** `src/main.cpp`, `src/core/bus_HAL.{h,cpp}`, `powerSave.cpp`, `i2c_finder.cpp`, `ram_profile.cpp`, `src/hal/display/canvas_flush.{h,cpp}`, `src/hal/inputs/{gesture,touch,buttons,encoder}.*`, `src/hal/power/{pmic,gauge}.cpp`, `src/hal/bright/bright.cpp`, `src/hal/device.h`, both boards' `interface.cpp`, the Waveshare `.ini`, `lib/RTC/pcf85063_RTC.cpp`.
- **Skimmed (grep or excerpts):** T-Watch `.ini` (flags only), `radio_mem.h`, `led_control.cpp` (task lifecycle only), `lib/HAL` (io_expander header, grep for tasks/ISRs), relevant parts of `display.cpp`, `settings.cpp`, `mykeyboard.cpp`, `watch_home.cpp`, `ardgfx.cpp`, core `Wire.cpp`, `Arduino_Canvas`/`Arduino_GFX` rotation; of the skill guides, both `SKILL.md` and `anti-patterns.md` were read, the other references by headings only.
- **Not reached:** `lib/HAL/sd_card/*`, PCA9555/AW9523 sources, `bright.h`, `keyboard.*`, `src/hal/README.md`, both `connections.md`. `boards/pinouts` does not exist in this tree.
