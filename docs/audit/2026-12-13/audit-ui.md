# UI / display layer audit

Scope: src/core display.*, watch_home.*, watch_keyboard.*, mykeyboard.*, main_menu.*, theme.*, busy.*, scrollableTextArea.*, spectrum_plot.*, epaper.*, tftLogger/, menu_items/, startup_app.*, include/MenuItemInterface.h.

25 findings, all confirmed by reading the code; nothing was built or run. Most defects are upstream Bruce code; the fork-authored ones are marked. The build passes no `-std` or exception flags in `platformio.ini`, so C++20/23 features were not demanded.

Counts: 4 high, 13 medium, 8 low.

## Findings (most severe first)

### 1. [HIGH] [buffer] src/core/display.cpp:2808 — `drawBmp` sizes a stack VLA from the BMP header width (upstream)
- Evidence: `w = read32(bmpFS);` (truncated to `uint16_t`), then `uint8_t lineBuffer[w * 3 + padding];`
- Failure scenario: a BMP on SD with header width 20000 puts 60 kB on the 16 kB loop stack (`SET_LOOP_TASK_STACK_SIZE(16 * 1024)`), giving a stack overflow and reboot when the file is opened in the file browser. The return of `bmpFS.read(lineBuffer, …)` is also unchecked, so a truncated file pushes stale rows.
- Fix sketch: reject `w == 0 || w > tft.width()`; use a heap or PSRAM line buffer (`std::unique_ptr<uint8_t[]>` with `std::nothrow`); check the read length.
- Confidence: high

### 2. [HIGH] [buffer] src/core/tftLogger/tftLogger.cpp:279-313 (also :94-97, :174-178) — image slot `0xFF` is used as an index when the image table is full, and `MAX_LOG_IMAGES` is 1 (upstream)
- Evidence: `uint8_t imageSlot = 0xFF;` … neither loop finds a slot … `size_t fileLen = strlen(images[imageSlot]);` / `memcpy(buffer + pos, images[imageSlot], fileLen);`, with `#define MAX_LOG_IMAGES 1` in `include/tftLogger.h`.
- Failure scenario: logging is on (WebUI running, or serial `display start`) with an image theme. The carousel draws item 1's image, then item 2's without a `fillScreen` in between (`drawMainBorder(false)`). Slot 0 is taken, so `images[255]` is read about 130 kB past a 512-byte allocation. Garbage heap bytes go into the log and out through `getBinLog` to the WebUI client, or the read faults.
- Fix sketch: if no slot is free, evict slot 0 or return; bounds-check `imageSlot < MAX_LOG_IMAGES` in all three readers.
- Confidence: high for the out-of-bounds index, medium for the exact trigger sequence.

### 3. [HIGH] [correctness] src/core/display.cpp:2345 — `showJpeg` loads the whole file with throwing `new`; the null checks are dead code (upstream)
- Evidence: `uint8_t *data_array = new uint8_t[data_size]; if (data_array == nullptr) {…}`
- Failure scenario: a JPEG larger than the largest free block makes `new` abort (or throw uncaught `bad_alloc`), so the device reboots instead of showing an error. The file is then read one byte at a time (`picture.read()`), and the function returns `true` even when `decodeArray` fails.
- Fix sketch: `new (std::nothrow)` or `ps_malloc` behind a `unique_ptr`, a size cap, a block `read()`, and `return decoded`.
- Confidence: high

### 4. [HIGH] [race] src/core/tftLogger/tftLogger.cpp:45-80, 148-194, 81-133, 222 — the log buffer and queue are shared across tasks with no lock (upstream)
- Evidence: `setLogging(false)` does `free(log); … log = nullptr;` and `clearLog()` does `memset(log, …)`, while `getBinLog` walks `log[i]` from the AsyncTCP handler (`webInterface.cpp:510`) and the serial task calls `stopAsyncSerial()`. Also `if (async_serial && asyncSerialQueue) { xQueueSend(asyncSerialQueue, &l, 0); }` against the task's `vQueueDelete(logger->asyncSerialQueue)`.
- Failure scenario: the UI task is inside `pushLogIfUnique` when the serial task runs `display stop`; `log` is freed mid-`memcpy`, a use-after-free write. Or a `/getscreen` request reads `log` while the UI task frees it in `stopWebUi()`. Or `display stop` then `display start` before the old task exits: the old task later deletes the new queue.
- Fix sketch: one mutex around log/images/queue (or copy under a short critical section); join the serial task before reuse.
- Confidence: medium (race windows read from code, not reproduced).

### 5. [MEDIUM] [race] src/core/watch_home.cpp:218-220, 308-310; src/core/watch_keyboard.cpp:298-300; src/core/display.cpp:923-928, 965-1015 — `touchPoint` is read and consumed without `inputLock()` (watch files are fork code; `loopOptions` is mixed)
- Evidence: `if (touchPoint.pressed) { const int tx = touchPoint.x, ty = touchPoint.y; touchPoint.pressed = false;` versus the input task (priority 2, `main.cpp:97-113`) doing `touchPoint.Clear(); … InputHandler();` under the lock. Also `EscPress = true;` at `display.cpp:932` and `:967`, although the comment at `:951` says the input task clears these flags every cycle.
- Failure scenario: the input task preempts between the `pressed` test and the x/y reads. The consumer hit-tests (0,0) or x from one tap and y from another, giving a missed tap or the wrong key or tile. The close-button tap is wiped before `check(EscPress)` at `:1067`.
- Fix sketch: one helper `bool takeTouch(int &x, int &y)` that copies and clears under `inputLock()`, used at all six sites; route the close button through `tapActivate`-style local state instead of `EscPress`.
- Confidence: high that it is unlocked, medium on how often it shows.

### 6. [MEDIUM] [correctness] src/core/theme.cpp:91-93, 98 — `strtoul` gets `nullptr` when a colour is a JSON number (upstream)
- Evidence: `if (!_th["priColor"].isNull()) { _priColor = strtoul(_th["priColor"], nullptr, 16); }`
- Failure scenario: a theme file with `"priColor": 65535` (number, not string) is non-null, converts to a null `const char*`, and `strtoul` dereferences it: crash when the theme is applied.
- Fix sketch: `if (_th["priColor"].is<const char*>())`, or accept both types.
- Confidence: high

### 7. [MEDIUM] [buffer] src/core/scrollableTextArea.cpp:68-70 — `getLine` clamps to `size()`, one past the end (upstream)
- Evidence: `return linesBuffer[(lineNumber >= linesBuffer.size()) ? linesBuffer.size() : lineNumber];`
- Failure scenario: a JS script calls the text viewer's `getLine(9999)` (`dialog_js.cpp:260`); the code copy-constructs a `String` from memory past the vector, giving garbage or a crash. An empty buffer hits it too.
- Fix sketch: return `String()` when out of range.
- Confidence: high

### 8. [MEDIUM] [correctness] src/core/scrollableTextArea.cpp:57-66 — unsigned underflow in `scrollToLine` (upstream)
- Evidence: `if (lineNumber > linesBuffer.size() - _maxVisibleLines)`
- Failure scenario: with 2 lines and 10 visible rows, `size - max` wraps, the `else` sets `firstVisibleLine = 2`, and `draw()` paints only "..." with no text. Callers: `spi_bus.cpp:170`, `uart_terminal.cpp:159` with `scrollToLine(getMaxLines())`.
- Fix sketch: compute `maxFirst = size > max ? size - max : 0; firstVisibleLine = min(lineNumber, maxFirst)`.
- Confidence: medium (logic traced, not run).

### 9. [MEDIUM] [correctness] src/core/scrollableTextArea.cpp:3-6, 163-177, 119-121 — uninitialised member, a non-terminating loop, and an unbounded file load (upstream)
- Evidence: the first constructor's init list omits `_indentWrappedLines`, which `addLine` reads (`if (!firstLine && _indentWrappedLines)`). `size_t len = _maxCharactersPerLine; … start += len;`. `while (file.available()) addLine(file.readStringUntil('\n'));`
- Failure scenario: (a) `viewFile` uses the first constructor, so wrapped lines are randomly indented and lose a character of width. (b) A width narrower than one glyph gives `len == 0` and an endless `emplace_back("")` until out of memory. (c) Viewing a multi-MB file from the file manager allocates one `String` per line until the heap is gone, then aborts.
- Fix sketch: default member initialisers; `len = max(1, …)`; cap the bytes or lines loaded, or page from the file.
- Confidence: high for (a) and (c), medium for (b).

### 10. [MEDIUM] [correctness] src/core/display.cpp:3041-3044, 2995-2997 — `drawPNG` ignores x/y when not centred, and the `.bin` cache is never invalidated (upstream)
- Evidence: `if (center) { xpos = …; ypos = …; }` with no `else`; `PNGDraw` uses the globals `xpos`/`ypos`. `if (fs.exists(binPath)) { … if (drawPngBin(…)) return true;`
- Failure scenario: `drawPNG(fs, f, 40, 60, false)` on a cold cache draws at the previous call's position (initially 0,0); the second call, served from cache, draws at (40,60). Replacing a PNG with a same-named file keeps showing the old image. An image wider than `MAX_IMAGE_WIDTH` leaves a header-only cache file and still returns success.
- Fix sketch: always assign `xpos`/`ypos`; store source size or mtime in the cache header; remove the cache when decode is skipped.
- Confidence: high

### 11. [MEDIUM] [race] src/core/mykeyboard.cpp:1242-1284 — `KeyStroke.word` is iterated and cleared without `inputLock()` (upstream; keyboard boards only, not the watches)
- Evidence: `if (KeyStroke.pressed) { … for (auto i : KeyStroke.word) { … } … KeyStroke.Clear(); }`, while `_getKeyPress()` in the same file takes the lock for exactly this.
- Failure scenario: the input task does `KeyStroke.word.push_back()` (e.g. `lilygo-t-deck/interface.cpp:228`) during the iteration; the vector reallocates, giving a use-after-free read or heap corruption.
- Fix sketch: `keyStroke key = _getKeyPress();` and work on the copy.
- Confidence: high

### 12. [MEDIUM] [correctness] src/core/display.cpp:2438, 2440-2446, 2562-2575 and display.h:112 — `Gif::gif` is never initialised and leaks on failure (upstream)
- Evidence: `Gif::Gif() : gifPosition(0, 0) {}`; the destructor does `if (gif != nullptr) { gif->close(); delete gif;`; `openGIF` returns at `if (!fs->exists(filename)) return false;` before `gif = new AnimatedGIF();`.
- Failure scenario: `Gif g; g.openGIF(fs, "missing.gif");` then destruction deletes a garbage pointer. `getLastError()` and `getCanvasWidth()` dereference it unchecked. `native_gifOpen` (`display_js.cpp:707-726`, out of scope) never deletes the `Gif` when the open fails, so each failed JS open leaks a `Gif` and its `AnimatedGIF`. `showGif` also dereferences `fs` before the null check that `openGIF` has.
- Fix sketch: `std::unique_ptr<AnimatedGIF> gif;`, delete copy operations, null-guard the accessors.
- Confidence: high

### 13. [MEDIUM] [correctness] src/core/display.cpp:320-325 — `wrapText` drops characters (upstream, commit 3793b465)
- Evidence: `if (splitPos <= 0) splitPos = maxCharsPerLine; lines.push_back(remaining.substring(0, splitPos)); remaining = remaining.substring(splitPos + 1);`
- Failure scenario: "ABCDEFGHIJ" at width 5 yields "ABCDE" and "GHIJ"; the 'F' is lost. Splits on '-' or '_' also delete that character, so file names and SSIDs in `displayError`/`displayInfo` are shown wrong.
- Fix sketch: skip one character only when the split character is a space; keep '-' and '_' at the line end; no skip on a forced split.
- Confidence: high

### 14. [MEDIUM] [leak] src/core/menu_items/EthernetMenu.cpp:11-19 — `EthernetHelper` leaks on every run, and the link wait cannot be left (upstream)
- Evidence: `eth = new EthernetHelper();` … `while (!eth->is_connected()) { delay(100); }`; callers do `eth->stop();` and never `delete`.
- Failure scenario: each Scan Hosts / DHCP Starvation / MAC Flooding run leaks one helper. With the W5500 present and no cable, the loop never ends and never checks Esc, so only a reboot gets out. `EthernetHelper *eth;` is also uninitialised in the header.
- Fix sketch: a `std::unique_ptr` local to each action; add a timeout and an Esc check.
- Confidence: high

### 15. [MEDIUM] [race] src/core/busy.cpp:16-17, 59-70 — every `BusyIndicator` shares one `spinning` flag and one binary semaphore; creation is unchecked (fork)
- Evidence: `volatile bool spinning`, `SemaphoreHandle_t finished`; `if (finished == nullptr) finished = xSemaphoreCreateBinary();`; `xSemaphoreTake(finished, portMAX_DELAY);`
- Failure scenario: two live instances (a nested scan helper, or one on another task) start two tasks on the same flag. The first `stop()` ends both; both `xSemaphoreGive` on a binary semaphore can collapse to one token, so the second `stop()` blocks forever. If the semaphore allocation fails, `xSemaphoreGive(nullptr)` asserts. Current call sites are sequential, so this is latent.
- Fix sketch: per-instance state (task handle plus `ulTaskNotifyTake`, or a per-object semaphore); treat a failed create as "no animation".
- Confidence: high on the mechanism; no nesting exists in the tree today.

### 16. [MEDIUM] [design] src/core/menu_items/WifiMenu.cpp:126-165 — menus go "back" by recursion (upstream)
- Evidence: `[this]() { bruceConfig.setTerminalLog(!bruceConfig.TerminalLog); configMenu(); }`, `{"Back", [this]() { optionsMenu(); }}`
- Failure scenario: every toggle of "SSH/Telnet Log" or "Hidden Networks" nests another `configMenu → loopOptions → lambda` frame with a fresh `vector<Option>`. Repeated toggling grows the stack and heap without bound until the 16 kB loop stack overflows.
- Fix sketch: the `while (true) { build; loopOptions; }` pattern `ConfigMenu` already uses.
- Confidence: high for the growth; the toggle count needed was not measured.

### 17. [MEDIUM] [correctness] src/core/display.cpp:1251 with src/core/menu_items/ConfigMenu.cpp:64-89, 96-146, 153-175 — Config submenus spin when a script starts in the background (upstream)
- Evidence: `if (interpreter_state > 0 && !interpreter) { break; }` returns the current index; the caller has `if (selected == -1 || selected == localOptions.size() - 1) { return; }` inside `while (true)`.
- Failure scenario: the user sits in Config > Display & UI and a script is started over serial (`run_bjs_script_headless` sets `interpreter_state = 1`). `loopOptions` returns at once, the loop rebuilds and redraws forever, and the interpreter waits for `interpreter_state == 2`, which only `loop()` sets. It hangs until the user backs out by hand.
- Fix sketch: return -1 from `loopOptions` in that case, or check `returnToMenu`/`interpreter_state` in every rebuild loop (only `optionsMenu()` does).
- Confidence: medium (traced, not run).

### 18. [LOW] [correctness] src/core/mykeyboard.cpp:1094-1095, 1163, 892 — "Ex" (cancel) cannot be reached on the hex and numeric keyboards with 3 or 5 buttons, or by serial navigation (upstream)
- Evidence: `if (y < 0 && x >= buttons_number) x = 0; if (x >= KeyboardWidth) x = 0;` with `KeyboardWidth == 4` and the BACK button at index 4.
- Failure scenario: `hex_keyboard()` on a button-only board: the cursor wraps from index 3 to 0 and cannot land on BACK (or Show/Hide), so input cannot be cancelled.
- Fix sketch: apply the width clamp only when `y >= 0`.
- Confidence: medium-high

### 19. [LOW] [correctness] src/core/mykeyboard.cpp:1511 — a pin number is passed where EXT1 wants a bitmask (upstream)
- Evidence: `esp_sleep_enable_ext1_wakeup((gpio_num_t)DEEPSLEEP_WAKEUP_PIN, ESP_EXT1_WAKEUP_ANY_LOW);`
- Failure scenario: on EXT1-only chips, pin 0 gives mask 0 (no wake source) and pin 9 gives mask `0b1001` (GPIO0 and GPIO3). The S3 watches take the ext0 branch and are not affected.
- Fix sketch: `1ULL << DEEPSLEEP_WAKEUP_PIN`.
- Confidence: high

### 20. [LOW] [correctness] src/core/display.cpp:1274 — `progressHandler` overflows in `map()` (upstream)
- Evidence: `int barWidth = map(progress, 0, total, 0, tftWidth - 4 * BORDER_PAD_X);`, fed `file.position(), file.size()` from `file_sharing.cpp:53`.
- Failure scenario: on a 410 px panel, `progress * ~360` exceeds 2^31 past about 6 MB. `barWidth` goes negative, the `barWidth < 3` branch clears and redraws the box on every call, and the bar resets.
- Fix sketch: 64-bit math or `progress / (total / width)`; guard `total == 0`.
- Confidence: medium (assumes the core's 32-bit `long map()`).

### 21. [LOW] [correctness] src/core/mykeyboard.cpp:285-311 — the "parsed only once" shortcut file is re-read on every menu pass if it fails to parse or is `{}` (upstream; keyboard boards)
- Evidence: `if (shortcutsJson.size() == 0) { … fs->open("/shortcuts.json") … if (deserializeJson(…)) { …; return false; }`
- Failure scenario: a corrupt `/shortcuts.json` means a file open and parse roughly every 10 ms while in the main menu.
- Fix sketch: a separate `static bool loaded` flag.
- Confidence: high

### 22. [LOW] [correctness] src/core/mykeyboard.cpp:1256-1257 — copy-paste condition (upstream)
- Evidence: `current_text.length() != (max_FM_size + 1) && current_text.length() != (max_FM_size + 1)`
- Failure scenario: the second term was meant to be `max_FP_size + 1` (compare `:401`); the character that crosses the two-line threshold is printed at the old cursor before the redraw.
- Fix sketch: correct the constant.
- Confidence: medium (intent inferred).

### 23. [LOW] [design] include/MenuItemInterface.h:53-81 — `drawIconInBox` swaps global `bruceConfig.priColor`/`bgColor` for the duration of a draw (upstream; used by the fork's `watch_home.cpp:83`)
- Evidence: `bruceConfig.priColor = fgColor; bruceConfig.bgColor = bgColor; drawIcon(...); bruceConfig.priColor = oldPriColor;`
- Failure scenario: another task reads or saves the config during a grid or tile draw (a WebUI or serial settings write calling `saveFile()`), and the swapped colours are persisted or used by other drawing.
- Fix sketch: pass colours into `drawIcon(scale, fg, bg)`, or draw through a small palette struct.
- Confidence: medium (the concurrent `saveFile` path was not traced).

### 24. [LOW] [leak] src/core/spectrum_plot.cpp:98-123, 178-181 — the owning raw `_wf` has no destructor, and envelope values are not clamped (upstream)
- Evidence: `_wf = (uint8_t *)calloc(...)` freed only in `end()`; `sp_heat[row[i] * (SP_HEAT_N - 1) / 100]`.
- Failure scenario: a caller that returns early without `end()`, or calls `begin()` twice, leaks `_wfRows * _plotW` bytes. An envelope value of 107 or more indexes past the 16-entry `sp_heat`.
- Fix sketch: `~SpectrumPlot() { end(); }` (or a `unique_ptr`); free in `begin()`; clamp to 100.
- Confidence: medium (callers not audited).

### 25. [LOW] [design] src/core/display.cpp and src/core/watch_*.cpp — duplicated logic and board `#ifdef`s inside the generic menu loop (mixed fork and upstream)
- Evidence:
  - `screenH()` is defined twice (`watch_home.cpp:34`, `watch_keyboard.cpp:45`).
  - The chevron loop is duplicated (`watch_home.cpp:203-207` and `:240-246`).
  - 12/24-hour formatting plus the `#if defined(HAS_RTC) _rtc… #else rtc…` pair appears in `watch_home.cpp:44-50` and `display.cpp:1886-1893, 1929-1933`.
  - `displayError`/`Warning`/`Info`/`Success`/`TextLine` are five copies (`display.cpp:486-534`).
  - There are 22 `padprint`/`padprintln` overloads.
  - `HAS_WATCH_HOME` blocks sit inside `loopOptions` (`display.cpp:905-917, 1071-1081, 1241-1245`).
  - About 12 kB of bitmap arrays are defined in `display.h:280-537`.
- Fix sketch: `watch_ui.h` with `screenH()`, `drawChevron()`, `formatClock()`, `nowTm()`; one `showStripe(kind, txt, wait)`; one template for `padprint`; replace the ifdef blocks with a `MenuHooks` struct of optional callbacks, the way `gridSwipeHandler` already works; move the bitmaps to a `.cpp`.
- Confidence: high

## Cross-cutting patterns
- **Input state has a lock that consumers bypass.** `inputLock()` exists and `check()`/`checkSwipe()` use it, but `touchPoint`, `KeyStroke`, and direct `EscPress = true` writes do not. A single `takeTouch()` / `takeKey()` API would close the whole class.
- **File-derived sizes drive allocations with no cap.** This covers the BMP VLA, the JPEG whole-file `new`, `fromFile`, and the PNG-bin width. `GIFDraw` and `PNGDraw` also put screen-width arrays on the stack. One "load image/text with limits" helper would cover them.
- **Raw owning pointers.** `Gif::gif`, `EthernetMenu::eth`, `SpectrumPlot::_wf`, and `tft_logger::log`/`images` each have a confirmed leak or lifetime bug; `unique_ptr` or a destructor fixes each in place.
- **Function-static and file-global UI state.** `s_sub*`, `s_pageUp*`, `last_index`, the scroll `i`, the global `options` vector, `xpos`/`ypos`, `masked`, and `spinning` make screens non-reentrant. The PNG position bug and the `BusyIndicator` nesting hazard come straight from this.
- **`tft_logger` is unsynchronised but used from several tasks.** The UI task, the AsyncTCP task, the serial task, and now the fork's "busy" spinner task all go through it, and it toggles a `logging` flag on every primitive.
- **Navigation relies on return-code conventions.** Menu loops depend on recursion or on "-1 or last index means back", which produced both the stack growth and the interpreter livelock. A small `enum class MenuResult` would make the exits explicit.

## Coverage
- Read fully: `display.cpp`, `display.h`, `watch_home.cpp`, `watch_keyboard.cpp`, `busy.cpp`/`.h`, `mykeyboard.cpp`/`.h`, `main_menu.cpp`, `theme.cpp`, `scrollableTextArea.*`, `spectrum_plot.*`, `epaper.cpp`, `startup_app.cpp`, `tftLogger.cpp` + `include/tftLogger.h`, `include/MenuItemInterface.h`.
- Skimmed: `menu_items/` (`ConfigMenu` lines 1-175 and 295-310, the option-building parts of `BleMenu`, `EthernetMenu`, `WifiMenu`; the rest by pattern grep only).
- Not reached: `main_menu.h`, `theme.h`, `watch_home.h`, `watch_keyboard.h`, `epaper.h`, `startup_app.h`, the icon-drawing halves of the menu items.
