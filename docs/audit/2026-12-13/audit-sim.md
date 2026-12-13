# Simulator and tests audit (audit-sim)

21 findings: 0 critical, 3 high, 7 medium, 11 low. The worst are in the test runner and build config (false passes), not in rtos.cpp.

Read-only was kept in the repo. I ran `nm` on the existing simulator/build objects to check stubs. I did not run the test suite (it writes to simulator/tests/out).

## FINDINGS (most severe first)

1. [high] [test] simulator/tests/run.py:37,182-183,250 — pass threshold lets ~411 changed pixels through, and masked pixels inflate the denominator
  Evidence: `MAX_FRAC = 0.002`; `total = gw * gh` / `frac = changed / total`; `status = "ok" if frac <= MAX_FRAC`. `masked_px` (line 174) is computed and never used.
  Failure scenario: the frame is 410x502 = 205,820 px, so up to 411 changed pixels pass. A deleted 330 px row separator on the status panel, the missing close chevron (~130 px), or "87%" rendering as "88%" all stay under 411 and report "ok". For home.txt (`ignore_top 230`, 94,300 px masked) the effective tolerance on the compared area is 0.37%.
  Fix sketch: screenshots are lossless and deterministic, so require an exact match (changed == 0) outside the masks, or an absolute budget of a few pixels; divide by unmasked pixels.
  Confidence: high

2. [high] [test] simulator/tests/run.py:227-231,236-239,259-261,268 — several ways the run reports success without having tested anything
  Evidence: `r = run_sim(script, outdir)` then only `if not shots:`; the return code is never read. `for shot in shots:` iterates what was produced, not what baselines expect. `if update: print("baselines written."); return 0` runs before the `if failures:` check. `print(f"all {len(scenarios)} scenario(s) passed.")`.
  Failure scenario: (a) the firmware segfaults or aborts after the screenshot is written: pass. (b) a scenario with two shots crashes after the first: the second baseline is silently not compared (today every scenario has one shot, so this is latent). (c) `python3 run.py hmoe` (typo) prints "all 0 scenario(s) passed", exit 0. (d) `--update` with a scenario that produced no screenshot exits 0. (e) the runner never rebuilds, so it passes against a stale build/bruce-sim while the source is broken.
  Fix sketch: fail on `r.returncode != 0`; derive expected shots from baselines/ and from `shot` commands and fail on any missing; fail on unknown scenario names and on zero selected; return 1 from --update on failures; build (or check binary mtime) first.
  Confidence: high

3. [high] [test] simulator/CMakeLists.txt:59 — hand-copied board flags have drifted: the simulator defines HAS_HAPTIC=1, the Waveshare board does not
  Evidence: `HAS_WATCH_HOME=1 HAS_WATCH_KEYBOARD=1 SWIPE_RIGHT_IS_BACK=1 HAS_HAPTIC=1 ...` under the comment "build flags of [env:waveshare-amoled-2-06]". HAS_HAPTIC appears only in boards/lilygo-t-watch-ultra/lilygo-t-watch-ultra.ini:92. src/core/watch_home.cpp:189 `#if defined(HAS_HAPTIC)` adds a "Vibration" row. Introduced in commit 735bea71.
  Failure scenario: baselines/status_panel__status_panel.png (I opened it) contains a "Vibration / Swipes" row that the Waveshare hardware never draws. The golden image certifies a layout no real board has; a real regression in the 4-row Waveshare panel layout cannot be seen. Any further ini change drifts the same way.
  Fix sketch: generate BOARD_DEFS from the .ini at configure time (or a checker script that diffs them and fails the build); remove HAS_HAPTIC and re-capture the baseline, or add a second simulated board.
  Confidence: high

4. [medium] [test] simulator/host/main.cpp:89,116,140 and tests/scenarios/*.txt — all synchronisation is wall-clock sleeps; `shot` does not wait for a settled frame
  Evidence: `uint64_t now = sim::nowMicros() / 1000;` / `if (op == "wait") resumeAt = now + arg(1, 100);` / `else if (op == "shot") screenshot(frame, ...)`. Every scenario starts with `wait 9000`; src/main.cpp:317 holds the boot image `while (millis() < i + 7000)`. screenshot() takes only Panel::_m, while the flush task sends several windows per pass under its own busLock (src/hal/display/canvas_flush.cpp:129-144).
  Failure scenario: on a loaded host boot overruns the ~2 s margin, or a 120 ms tap falls between InputHandler polls, so the shot shows the wrong screen: flaky failure. A shot can also land between two windows of one flush pass and capture old and new bands mixed. Ten scenarios cost about 100 s of fixed sleeping.
  Fix sketch: expose a commit counter/last-commit time on Panel and add `waitstable <quiet ms> <timeout ms>` that fails on timeout; seed the test config with instantBoot; make an unreached state a script error with non-zero exit.
  Confidence: high (mechanism); I did not run the suite under load

5. [medium] [race] simulator/host/rtos.cpp:90-95,97-102,158-167 — vTaskDelete of another task is deferred, and a deleted task can keep running indefinitely
  Evidence: `handle->deleted = true; // dies at its next delay`; vTaskDelay uses `std::this_thread::sleep_for(...)` (the cv notify does not interrupt it); in ulTaskNotifyTake `auto ready = [&] { return t->notify > 0 || t->deleted; };` followed by no deleted check.
  Failure scenario: (a) src/core/led_control.cpp:786 `vTaskDelete(ledEffectTaskHandle)`: on hardware the task stops at once; here it keeps executing up to its next vTaskDelay, so code that frees or reuses the task's data right after deleting it is a use-after-free only in the simulator. (b) a task blocked in xQueueReceive/xSemaphoreTake(portMAX_DELAY) never dies. (c) a deleted task looping on ulTaskNotifyTake(portMAX_DELAY) gets an always-true predicate, returns 0 immediately forever and spins a core. (c) is latent: no source in today's simulator build calls ulTaskNotifyTake.
  Fix sketch: make every blocking primitive a cancellation point (wait with a deleted predicate, throw TaskExit after waking); implement the delay as cv.wait_for so delete/suspend wake it; have vTaskDelete wait for the target to acknowledge.
  Confidence: high

6. [medium] [race] simulator/host/rtos.cpp:121-125 — vTaskSuspend of another task gives up after 100 ms and returns with the target still running
  Evidence: `handle->cv.wait_for(lk, std::chrono::milliseconds(100), [&] { return handle->parked || handle->deleted; });` (result ignored). `parked` is only set inside checkpoint(), not while the target sleeps in vTaskDelay.
  Failure scenario: target is computing or blocked on a semaphore: the caller proceeds to "touch shared state" while the target runs, a race that cannot happen on hardware. Target is inside a long delay: every suspend costs the caller 100 ms. Latent today: the only vTaskSuspend caller (src/modules/wire/sump_server.cpp:137) is not in the simulator build.
  Fix sketch: mark the task parked for the duration of its sleep (it re-checks at the second checkpoint), and log loudly or abort when the timeout expires instead of returning silently.
  Confidence: high

7. [medium] [correctness] simulator/stubs/stub_runtime.cpp:31-35 + tools/gen_stubs.py:72-74 — off the UI thread every stub returns integer 0 regardless of the real return type
  Evidence: `extern "C" uintptr_t sim_stub_##n(void) { return sim_stub_hit(name); }` and `if (sim::onFirmwareThread()) sim::unavailable(name); ... return 0;`. Stubbed functions include `String getScriptsFolder(FS *&)` and `std::vector<Option> getScriptsOptionsList(...)` (src/modules/bjs_interpreter/interpreter.h:17-18) and about 50 constructors/destructors.
  Failure scenario: a background task calls a stub returning a class by value: the hidden return slot is never written, the caller then destroys an uninitialised String/vector and crashes or corrupts the heap. A stubbed constructor returns leaving the object uninitialised. For bool/pointer returns the task silently continues with false/nullptr, which can look like a legitimate "nothing found" result in a screenshot.
  Fix sketch: off the UI thread, end the calling task (throw TaskExit) instead of returning; or generate typed stubs from the headers.
  Confidence: medium (ABI mechanism is certain; I found no current off-UI-thread caller of a class-returning stub; the three callers I checked are UI-thread)

8. [medium] [correctness] simulator/host/main.cpp:26-36 — setup() runs outside the try block, and only sim::Unavailable is caught
  Evidence: `setup(); for (;;) { try { loop(); } catch (sim::Unavailable &) {`.
  Failure scenario: src/core/startup_app.cpp:48 calls the stubbed getScriptsFolder() from setup() when a startup app is configured: Unavailable escapes firmwareMain and std::terminate aborts the simulator. Same for `vTaskDelete(NULL)` on the loop thread (TaskExit is not caught there). Separately, unwinding by exception from an arbitrary depth skips any non-RAII cleanup in firmware menus (flags, held semaphores), which hardware never does.
  Fix sketch: wrap setup() too and catch TaskExit; print which stub ended setup and exit non-zero.
  Confidence: high for the terminate path; the skipped-cleanup consequence is unverified for any specific menu

9. [medium] [test] simulator/host/core.cpp:63-68,147-151 and main.cpp:283-286,309 — restart replays the script; every exit path returns 0
  Evidence: `if (savedArgv) execv(savedArgv[0], savedArgv);` ; `fprintf(stderr, "[sim] deep sleep requested - exiting\n"); ... _exit(0);` ; `_exit(0); // firmware threads are still running`.
  Failure scenario: a scenario that triggers ESP.restart() re-executes with the same --script from the top, restarts again, and loops until run.py's 120 s timeout; `subprocess.TimeoutExpired` is not caught, so the whole run dies with a traceback and no summary. Deep sleep, firmware power-off, a failed `shot` write (result ignored at main.cpp:140) and unknown script commands (main.cpp:142, only logged) all exit 0.
  Fix sketch: in headless mode treat restart/deep sleep as a terminal event with a distinct exit code; return non-zero when any script command failed; catch TimeoutExpired per scenario.
  Confidence: high

10. [medium] [design] simulator/shim/core/freertos/FreeRTOS.h:28-33, rtos.cpp:63,135,138, core.cpp:130,157-171, shim/core/esp_task_wdt.h — resource limits and exclusion that crash real hardware are not modelled
  Evidence: `#define portENTER_CRITICAL(m) (void)(m)`; xTaskCreatePinnedToCore ignores the stack size parameter; `UBaseType_t uxTaskGetStackHighWaterMark(TaskHandle_t) { return 4096; }`; `void *ps_malloc(size_t size) { return malloc(size); }`; `uint32_t esp_get_free_heap_size(void) { return 300 * 1024; }`; `esp_task_wdt_reset(void) { return ESP_OK; }`.
  Failure scenario: a task created with a 2048-byte stack that overflows on the watch runs fine here; an allocation that fails on 8 MB PSRAM succeeds; a loop that trips the task watchdog runs forever; code relying on a critical section for exclusion races between host threads (latent: no compiled source uses one today). A green simulator run says nothing about these classes.
  Fix sketch: back critical sections with one global recursive mutex; give threads a stack proportional to the requested size (pthread attr); optional heap budget that makes ps_malloc fail; document the rest in README "Limits".
  Confidence: high

11. [low] [race] simulator/host/panel.h:33, main.cpp:139,255 — Panel::strict is written by the main thread without the panel mutex
  Evidence: `bool strict = true;` (public) ; `panel.strict = !panel.strict;` ; read in finishWrite()/commit() on firmware threads under `_m`.
  Failure scenario: F3 or script `strict 0` while the flush task is inside commit(): a data race (UB, a TSan report); in practice a window is judged half with the old and half with the new setting.
  Fix sketch: `std::atomic<bool>` or a setter that takes `_m`.
  Confidence: high

12. [low] [correctness] simulator/host/main.cpp:43-44,289-291 + panel.cpp:180-181 — a screenshot consumes the dirty flag, leaving the window stale
  Evidence: `sim::panel().render(f.px.data(), sim::opt.cornerMode, true);` ; render: `_dirty = false;` ; window loop: `if (panel.render(..., false)) { SDL_UpdateTexture(...)`.
  Failure scenario: windowed mode, a commit lands just before F2/`shot`: the screenshot clears `_dirty`, the next render returns false and the texture is not updated, so the window shows the previous frame until the firmware draws again.
  Fix sketch: do not clear `_dirty` on forced renders, or update the texture after a screenshot.
  Confidence: high (narrow timing window)

13. [low] [correctness] simulator/host/panel.cpp:39-41,60-67,118 — RAMWRC (write continue) is accepted in data paths but never re-arms writing
  Evidence: command() always runs `finishWrite();` (sets `_writing = false`, and in strict mode `_stats.droppedPartial++`), only `case RAMWR:` sets `_writing`; pixels() accepts `_cmd == RAMWRC` but pushPixel() returns on `!_writing`.
  Failure scenario: a driver that splits a window into RAMWR + RAMWRC chunks shows nothing and is counted as a dropped partial write, a false alarm blamed on the firmware. Latent if Arduino_GFX 1.7.0's CO5300 path never sends 0x3C.
  Fix sketch: on RAMWRC keep `_writing` and `_pending`.
  Confidence: medium (did not read the Arduino_CO5300 source to confirm it never sends 0x3C)

14. [low] [design] simulator/shim/libs/XPowersLib.h:14,25-33 — the PMU model bypasses the I2C bus and derives key edges from polling
  Evidence: `bool init(TwoWire &, int, int, uint8_t) { return true; }` ; `if (down && !_wasDown) _pressed = true;` evaluated only inside getIrqStatus().
  Failure scenario: the firmware polls every 150 ms (boards/waveshare-amoled-2-06/interface.cpp:246); a press and release between two polls is lost here but latched by the real chip. Because no PMU call touches Wire, the shared-I2C-bus locking added in commit 5b3f0062 is not exercised at all; removing i2cLock() would not change any simulator result.
  Fix sketch: latch edges where pkeyDown is written (main thread), and route the PMU through sim::I2CDevice at 0x34.
  Confidence: high

15. [low] [design] simulator/host/storage.cpp:81-88,98-108 — NVS model always succeeds and has none of NVS's limits; key is used as a path
  Evidence: `stdfs::create_directories(dir, ec); _dir = dir.c_str(); _open = true; return true;` ; `std::ofstream f(std::string(_dir.c_str()) + "/" + key, ...)`.
  Failure scenario: a key or namespace longer than 15 characters fails on hardware (put returns 0) but works here; `begin(name, true)` on a missing namespace returns false on hardware, true here. A key containing "/" or ".." writes outside <data>/nvs. Usage in the simulator build is small (src/core/utils.cpp:81,101), so impact is limited today.
  Fix sketch: reject keys/namespaces over 15 chars or containing '/', honour readOnly, return false when the directory cannot be created.
  Confidence: high

16. [low] [correctness] simulator/host/storage.cpp:17-21,50-54 and main.cpp:172-173 — small storage/CLI defects
  Evidence: `static std::vector<std::string *> all; all.push_back(new std::string(s));` (unsynchronised, grows on every begin()) ; `stdfs::remove_all(sim::dataPath("littlefs"), ec); return true;` ; `auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };` with `sim::opt.dataDir = next();`.
  Failure scenario: `bruce-sim --data` with the value missing sets dataDir to "", so the stores resolve to /sd, /littlefs, /nvs and LittleFS.format() runs remove_all("/littlefs"). format() reports success even when removal failed and leaves the mount point missing. Two tasks mounting at once race on the vector. Firmware paths with ".." are joined verbatim by the vendored VFS and leave the data directory.
  Fix sketch: reject options with missing values; keep one mount-point string per filesystem object; recreate the directory in format() and return the real result.
  Confidence: high

17. [low] [leak] simulator/host/rtos.cpp:37,65,183,236,251,293 — every RTOS object is leaked and delete is a no-op
  Evidence: `SimTask *t = new SimTask(); // never freed` ; `void vSemaphoreDelete(SemaphoreHandle_t) {} // leaked on purpose` ; `void vQueueDelete(QueueHandle_t) {}`.
  Failure scenario: firmware that uses a semaphore or queue after deleting it (crash on hardware) works here; LeakSanitizer output would be dominated by these. Each BusyIndicator leaks one SimTask.
  Fix sketch: own tasks through shared_ptr held by the thread and a registry; on delete, mark the object dead and assert on later use in debug builds.
  Confidence: high

18. [low] [correctness] simulator/host/png.cpp:31,41,81 — write errors are not checked despite the documented contract
  Evidence: png.h: "Returns false on I/O error"; `fwrite(out.data(), 1, out.size(), f);` (unchecked) ; `return fclose(f) == 0;`.
  Failure scenario: a short write mid-file (disk full) followed by a successful close returns true and leaves a truncated PNG; run.py then dies in zlib.decompress with a traceback instead of a clean failure.
  Fix sketch: accumulate fwrite results (or check ferror before fclose); use an RAII FILE handle.
  Confidence: medium (most short writes also fail at fclose)

19. [low] [test] simulator/tests/run.py:35,187-201,253 — diff image disagrees with the comparison
  Evidence: compare(): per-channel `abs(...) > CHANNEL_TOL` on masked data; diff_image(): `d = abs(r)+abs(g)+abs(b)` then `if d > CHANNEL_TOL`, called with the unmasked `got[2], base[2]`.
  Failure scenario: on any failure the masked clock area is painted red and sub-threshold pixels are marked changed, pointing the reader at the wrong region. CHANNEL_TOL = 8 also ignores most one-step RGB565 colour changes (one red/blue step is 8.2 levels, one green step 4).
  Fix sketch: build the diff from the same masked buffers and predicate; set CHANNEL_TOL to 0.
  Confidence: high

20. [low] [design] simulator/tools/gen_stubs.py:30,64 — generator overwrites the committed stub file even when nm failed, and nothing detects stale stubs
  Evidence: `out = subprocess.run(["nm"] + args + files, capture_output=True, text=True).stdout` (no returncode check) ; `with open(out_path, "w") as f:`.
  Failure scenario: nm errors (bad object, wrong tool) yield empty sets and the script writes a file with 0 stubs and prints success. A stale strong stub would also silently override a firmware function later given a weak default implementation. I checked the current build: 125 stubs, none also defined elsewhere, none unreferenced, so no instance exists today.
  Fix sketch: check=True; add a build-time or CI check that regenerating produces no diff.
  Confidence: high for the unchecked nm; the weak-override case is hypothetical

21. [low] [design] simulator/CMakeLists.txt:9,119,171-178 — first-party host code is built with no warnings enabled and shares the firmware's suppression list
  Evidence: `file(GLOB HOST_SOURCES ${SIM}/host/*.cpp)` into the same target as the firmware with `-Wno-narrowing ... -Wno-format -Wno-parentheses -Wno-switch ...`; no -Wall/-Wextra anywhere; GLOBs lack CONFIGURE_DEPENDS; FetchContent pins mutable tags (v1.7.0, 2.0.6, ...) except SimpleCLI.
  Failure scenario: a new src/core/menu_items/*.cpp is not compiled until someone re-runs cmake (run.sh only configures when build/ is empty), so the link fails or the stub generator runs against a stale list; mistakes in host code that -Wall -Wextra -Wshadow -Wconversion would flag go unseen.
  Fix sketch: put host/ and stubs/ in their own target with -Wall -Wextra -Wpedantic -Wshadow -Wconversion (and -Werror), add CONFIGURE_DEPENDS, pin SHAs, add an `add_test` that runs tests/run.py.
  Confidence: high

## Cross-cutting patterns

- The test layer is where results lie: generous tolerance, unchecked exit codes, flags copied by hand from the .ini, and no CI job (nothing under .github references the simulator).
- Everything is driven by the host's wall clock: script waits, taps, swipes, boot. There is no virtual time and no "wait until settled" primitive.
- rtos.cpp's condition-variable use is sound (all waits have predicates under the right mutex; I found no missed wakeup). Its problems are semantic: delete and suspend are cooperative, and blocking primitives are not cancellation points.
- "Always succeeds" is the default for hardware shims (PMU init, Preferences, heap, watchdog, ledc, sleep), so firmware error paths are never executed.
- Ownership is raw `new` with intentional leaks throughout rtos.cpp and storage.cpp, and FILE* in png.cpp; RAII would cost little here.
- Host/target differences that no flag covers: LP64 vs ILP32 (`unsigned long` millis never wraps), clang vs GCC, host filesystem case rules vs FAT/LittleFS.

## Sanitizers

None are wired up: CMakeLists.txt is C++20 (gnu extensions), has no -fsanitize option, no warning flags, no hardening flags (_LIBCPP_HARDENING_MODE, _FORTIFY_SOURCE), and the default build is RelWithDebInfo (-O2 -g -DNDEBUG). Adding ASan+UBSan is about ten lines: a SIM_SANITIZE cache option applied with target_compile_options/target_link_options to both simlibs and bruce-sim, plus -fno-omit-frame-pointer. Expect UBSan to report in firmware and vendored code first (for example the uint16-to-uint32 pointer cast in canvas_flush.cpp bandHash), which is useful but needs triage. LeakSanitizer will show nothing because the process leaves through _exit(0), and would be noisy otherwise because of finding 17. TSan is harder: it needs a separate build, and it will report the firmware's deliberate unsynchronised flags (volatile bools, input flags) along with finding 11, so it needs a suppressions file before it is usable as a gate; the detached threads plus _exit avoid shutdown noise.

## Coverage

Read fully: host/main.cpp, core.cpp, rtos.cpp, panel.h/.cpp, qspi_bus.cpp, Arduino_ESP32QSPI.h, storage.cpp, net.cpp, board.cpp, png.h/.cpp, md5.cpp (no defects found), sim.h, compat_rfidmenu.h, stubs/stub_runtime.cpp, stubs/module_globals.cpp, tools/gen_stubs.py, tests/run.py, tests/README.md, all scenarios, run.sh, CMakeLists.txt, shim/core/freertos/*.h, shim/libs/XPowersLib.h, shim/core/Preferences.h, MD5Builder.h, and (for context) src/hal/display/canvas_flush.cpp and boards/waveshare-amoled-2-06/interface.cpp.
Skimmed: stubs/generated_stubs.cpp (symbol list), shim/net/WiFi.h, simulator/README.md, two baseline PNGs, the skill guides' reference files (headings only beyond the two SKILL.md files).
Not reached: the other shim/libs headers (NimBLE, IR, RF24, FastLED, mbedtls, lwip...), shim/core beyond the files named, shim/net beyond WiFi.h.
