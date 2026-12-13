# JS interpreter audit — src/modules/bjs_interpreter

24 findings: 1 critical, 6 high, 11 medium, 6 low.

Context for all findings: nothing was built or run; every finding is from reading the code. The engine is mquickjs with a compacting GC. Its README says "The address of objects can move each time a JS allocation is called... avoid having variables of type JSValue in C" and requires `JS_PushGCRef`. GC fires whenever the bump allocator reaches the stack (`check_free_mem`, mquickjs.c:499), so it runs routinely in any long-lived script, not only near OOM. `git log` shows no fork-authored commits in this directory; it is all upstream Bruce code. C++ standard and exception flags are not set in the `platformio.ini` sections I read; board inis not checked.

Paths are relative to `src/modules/bjs_interpreter/` unless stated. `mquickjs.c` is `.pio/libdeps/waveshare-amoled-2-06/mquickjs/mquickjs.c`.

## Findings

### 1. [critical] [buffer] whole module, e.g. storage_js.cpp:32, wifi_js.cpp:79,299,306, mic_js.cpp:223-234 — JSValues are held in C locals across allocating engine calls with no GC root.
- Evidence: `grep JS_PushGCRef|JS_PUSH_VALUE *.cpp` returns 0 hits (only the timers use `JS_AddGCRef`). Typical: `JSValue obj = JS_NewObject(ctx); JS_SetPropertyStr(ctx, obj, "ok", ...); ... JSValue samplesArray = JS_NewArray(ctx, numSamples); ... JS_SetPropertyStr(ctx, obj, "samples", samplesArray);` (mic_js.cpp:223-234). Even `JS_GetPropertyStr`/`JS_SetPropertyStr` allocate (they call `JS_NewString`, mquickjs.c:2705).
- Other locations: helpers_js.cpp:351-365 (JSON to JS recursion), helpers_js.cpp:27-52 (exception object after `JS_GetException`), keyboard_js.cpp:120, ble_js.cpp:29-43, device_js.cpp:31-63, gpio_js.cpp:171, display_js.cpp:660, buffer_js.cpp:53-67 (`bytes` across `JS_NewObjectClassUser`), rfid_js.cpp (every result object), wifi_js.cpp:340-366 (`storageWriteArgs[]`).
- Failure scenario: `while(true){ var r = mic.captureSamples({numSamples:4096}); }` or a loop over `wifi.scan()` / `storage.readdir()`. When the arena fills inside the binding, GC frees or moves the unreachable `obj`/`arr`, and the following `JS_SetPropertyStr` writes through a stale pointer: JS heap corruption, garbage results, crash. `httpFetch` is near-deterministic: `headersObj` (line 299) is unreachable while a multi-KB body string is allocated (line 318).
- Fix sketch: an RAII `JsRoot` wrapper over `JS_PushGCRef`/`JS_PopGCRef` plus a small object-builder helper (`JsObj o(ctx); o.set("ok", ...)`); test on the simulator with the engine's `DEBUG_GC`, which moves objects on every allocation.
- Confidence: high (the contract is explicit in the engine docs).

### 2. [high] [buffer] wifi_js.cpp:258-279 — chunked HTTP decoding trusts a signed chunk size from the server, giving a remote heap overflow.
- Evidence: `int chunkSize = strtol(chunkSizeStr.c_str(), NULL, 16); if (chunkSize == 0) break; contentLength += chunkSize; ... payloadCap = (size_t)contentLength + 1; payload = realloc(payload, payloadCap); ... stream->readBytes(payload + bytesRead, toRead);`
- Failure scenario: a server sends chunks "10" (16 bytes), "-8", "8". After the first, bytesRead=16 and cap=16. "-8" shrinks cap to 8 and reads nothing. "8" sets cap back to 16 and writes 8 bytes at payload+16: an 8-byte overflow with attacker-controlled data and size. Separately, `payload = realloc(payload, ...)` leaks the old block on failure (line 266).
- Fix sketch: parse with `strtoul`, reject negative or oversized values, cap the total, derive capacity from `bytesRead + chunkSize`, use a temp pointer for realloc.
- Confidence: high.

### 3. [high] [buffer] helpers_js.cpp:140-191 — `js_fill` bounds its native memset with the script-visible `length` property, not the real backing-store size.
- Evidence: `char *raw = (char *)JS_GetTypedArrayBuffer(ctx, &byte_len, *this_val); ... JSValue len_val = JS_GetPropertyStr(ctx, *this_val, "length"); ... memset((uint8_t *)raw + (size_t)start, b, (size_t)count);` — `byte_len` is never compared with `len` in this branch.
- Failure scenario: `var a = new Uint8Array(4); Object.setPrototypeOf(a, {length: 200000}); Array.prototype.fill.call(a, 65);` writes 200000 bytes over and past the JS arena. Also, `raw` is fetched before `JS_GetPropertyStr`/`JS_ToNumber` (which allocate and can run a user `valueOf`), so it can be stale by the time of the memset.
- Fix sketch: compute the element count from `byte_len / elemSize`, convert arguments first, fetch `raw` last.
- Confidence: medium (not verified that `setPrototypeOf`/`defineProperty` succeeds on typed arrays; the stale-`raw` part is high).

### 4. [high] [buffer] wifi_js.cpp:143-217, globals_js.cpp:14-22, buffer_js.cpp:47-53,100-105, dialog_js.cpp:38-46 — C pointers into the moving JS heap are used after later allocations.
- Evidence: `bodyRequest = JS_ToCString(ctx, jsvBodyRequest, &stringBuffer);` (the `JSON.stringify` result, referenced by nothing) followed by more `JS_GetPropertyStr` calls and then `http.sendRequest(requestType, (uint8_t *)bodyRequest, bodyRequestLength)`. `const char *filename = JS_ToCString(...); ... JS_Eval(ctx, script, script_len, filename, 0);`. `bytes = JS_NewUint8ArrayCopy(ctx, (const uint8_t *)input, input_len);` and `return JS_NewStringLen(ctx, buf, len);` pass a JS-heap source to a function that allocates and then memcpy's (mquickjs.c:1359-1363). `JS_NewString(ctx, leftButton ...)` likewise.
- Failure scenario: `wifi.httpFetch(url, {method:"POST", body:{...}, headers:{...}})` with a GC during header parsing sends a garbage body or method. `Buffer.from(bigString)` at a GC boundary copies from the string's old address.
- Fix sketch: copy to `String`/`std::vector` immediately after `JS_ToCString` (storage_js.cpp:105-107 already does this, with a comment explaining why); add a `js_to_string(ctx, v) -> String` helper.
- Confidence: high for the lifetime violation, medium for how often it manifests.

### 5. [high] [buffer] display_js.cpp:772-774, 105, 119 — `JS_ToInt32` writes 4 bytes through `(int *)` casts of `int16_t`/`uint8_t` locals.
- Evidence: `int16_t width...; uint8_t colorDepth = 16; uint8_t frames = 1; ... JS_ToInt32(ctx, (int *)&width, argv[0]); ... JS_ToInt32(ctx, (int *)&colorDepth, argv[2]);` and `uint8_t align = 0; uint8_t baseline = 0; ... JS_ToInt32(ctx, (int *)&align, argv[0]);`
- Failure scenario: `display.createSprite(100, 50, 8)` overwrites 2 to 3 bytes of neighbouring stack slots per call; depending on layout `frames` or `height` is zeroed, giving a wrong sprite. `display.setTextAlign(2, 1)` can zero the other variable. Sprite width, height and depth are also never range-checked, and `createSprite()`'s result is ignored.
- Fix sketch: read into an `int` temp, clamp, then assign.
- Confidence: high (UB; the visible effect depends on stack layout).

### 6. [high] [correctness] display_js.cpp:653-656, 672-675 — `gifDimensions` and `gifReset` call `JS_GetOpaque` without checking the class, giving type confusion.
- Evidence: `if (!this_val || !JS_IsObject(ctx, *this_val)) return ...; GifData *opaque = (GifData *)JS_GetOpaque(ctx, *this_val); ... gif->getCanvasWidth();`. `JS_GetOpaque` only does `assert(p->class_id >= JS_CLASS_USER)` (mquickjs.c:1136).
- Failure scenario: `var g = display.gifOpen(p); g.gifReset.call(display.createSprite())` casts `SpriteData` to `GifData` and calls `Gif::reset()` on a `tft_sprite`. `g.gifDimensions.call({})` aborts on the assert, or reads a union member as a pointer if `NDEBUG`.
- Fix sketch: one `template<T> T* js_opaque(ctx, val, classId)` that checks `JS_GetClassID`, as `getAreaPointer` (dialog_js.cpp:216) and `gifPlayFrame` already do.
- Confidence: high.

### 7. [high] [race] interpreter.cpp:16-19, 155-160, 190-217; src/main.cpp:614; src/core/serial_commands/interpreter_commands.cpp:18 — start/stop is not synchronised: the handle is cleared while the task is alive, and the script globals are overwritten before the "already running" check.
- Evidence: `if (interpreter_state == -1) { interpreterTaskHandler = NULL; }` (main loop, after `js exit` merely sets the flag). `script = readBigFile(...); ... scriptName = strdup(...); ... startInterpreterTask();`, where the latter does `if (interpreterTaskHandler != NULL) { log_w("Interpreter task already running"); interpreter_state = 1; return; }`. `script = code; if (script == NULL) return false;`.
- Failure scenario A: `js exit` over serial while the script sits in a blocking native (dialog, `wifi.connect`, `delay`). The loop clears the handle and the user launches another script, so a second task is created. The first task then finishes and runs `free(script); script = NULL;` on the new task's buffers: use-after-free or double free.
- Failure scenario B: `serial.cmd("js run_from_file /x.js")` from a script, or any `js` command while a script runs, leaks the running script's source buffer plus two strdups, and the new script never runs. `interpreter_state` is a plain `int8_t` written by three tasks.
- Fix sketch: own the script state in a struct passed as `pvParameters`; reject start while a task exists; clear the handle only from the task itself; make the state `std::atomic<int8_t>` or a task notification.
- Confidence: high for B, medium-high for A.

### 8. [medium] [correctness] globals_js.cpp:43-62, 212-251 — timer state lives behind a script-writable global, so a script can free it while `run_timers` iterates.
- Evidence: `static const char *kTimersStateProp = "__bruce_timers_state"; ... JS_SetPropertyStr(ctx, global, kTimersStateProp, holder);`. `run_timers` caches `state` once and keeps using `th` after `JS_Call`. The finalizer does `free(state)`.
- Failure scenario: `setTimeout(function(){ __bruce_timers_state = 0; gc(); }, 0)`. The holder is collected, the finalizer frees `state`, and `run_timers` then reads `th->main` and loops over freed memory.
- Fix sketch: keep the state in `JS_SetContextOpaque` (or a static owned by the interpreter task) instead of a global property.
- Confidence: medium-high.

### 9. [medium] [correctness] dialog_js.cpp:19-32, 131-149, 166-168; keyboard_js.cpp:26-27; ir_js.cpp:25-27; wifi_js.cpp:125-126, 190-191; buffer_js.cpp:41-42 — `JSCStringBuf` goes out of scope or is reused while its pointer is still live.
- Evidence: `if (!JS_IsUndefined(v)) { JSCStringBuf sb; leftButton = JS_ToCString(ctx, v, &sb); }`. `JSCStringBuf sb; const char *s = JS_ToCString(ctx, jsvChoice, &sb); options.push_back({s, [&result, s]() { result = s; }});`. `key = JS_ToCString(ctx, jsvKey, &sb); value = JS_ToCString(ctx, jsvValue, &sb);`. One-character strings are stored in the buf itself (mquickjs.c:2158-2160).
- Failure scenario: `dialog.choice(["Y","N"])` returns whatever is in a dead stack slot after `loopOptions`. `dialog.message("Delete?", {left:"N", right:"Y"})` shows and returns the same letter for both buttons. A one-character header key is overwritten by its value.
- Fix sketch: same `String`-returning helper as finding 4.
- Confidence: high (UB; the visible result depends on slot reuse).

### 10. [medium] [buffer] dialog_js.cpp:255-260, 270-277 — TextViewer bindings pass unchecked or uninitialised indices into `linesBuffer`.
- Evidence: `for (size_t i = area->firstVisibleLine; i < area->lastVisibleLine - 1; i++) visibleText += area->linesBuffer[i];`. `lastVisibleLine` is only assigned in `draw()` (src/core/scrollableTextArea.cpp:226), not in the constructors. `area->getLine(ln)` goes to `linesBuffer[(lineNumber >= linesBuffer.size()) ? linesBuffer.size() : lineNumber]` (scrollableTextArea.cpp:69), one past the end.
- Failure scenario: `dialog.createTextViewer("x").getVisibleText()` before any draw gives an uninitialised or 0-1 underflowed bound and an out-of-bounds vector read. `viewer.getLine(9999)` or `getLine(-1)` copies a `String` from past the end. `fontSize: 0` or a negative width from the options object also reaches the constructor unchecked.
- Fix sketch: validate in the binding; initialise `lastVisibleLine`; fix `getLine` to return "" (core reviewer's file).
- Confidence: high.

### 11. [medium] [correctness] helpers_js.cpp:142, 191-225 and every `JS_GetTypedArrayBuffer` caller — a view's byteOffset is ignored, so subarrays read and write the wrong bytes.
- Evidence: the engine returns `(const char *)(arr->buf)` (mquickjs.c:2143) with `*plen = typed_array.len * size` and never adds `typed_array.offset`. `js_fill` then does `memset((uint8_t *)raw + (size_t)start, ...)`.
- Failure scenario: `var a = new Uint8Array(8); a.subarray(4).fill(1)` fills a[0..3]. `storage.write(p, buf.subarray(16))`, `uart.write`, `i2c.write`, `nrf24.send`, `drawJpg` and `btoa` all send the first N bytes of the parent buffer.
- Also: `JS_IsTypedArray` (helpers_js.cpp:59) accepts `JS_CLASS_ARRAY_BUFFER`, for which the getter returns NULL, and excludes Float32/Float64, so those cases in `js_fill` are dead code.
- Fix sketch: add the offset in the accessor, or expose a (ptr, len) helper that does; fix the class range.
- Confidence: high.

### 12. [medium] [correctness] display_js.cpp:601-608 — `drawGif` reads x, y, center one slot too early.
- Evidence: `int base = file.paramOffset; if (argc > base && JS_IsNumber(ctx, argv[base])) JS_ToInt32(ctx, &x, argv[base]);`, where `argv[base]` is the path itself (`paramOffset` is 0 for the path-only form, helpers_js.cpp:314). `drawJpg` correctly uses `argv[base + 1]`.
- Failure scenario: `display.drawGif("/a.gif", 10, 20)` gives x=0, y=10, center=true.
- Related: the `drawJpg` guards are off by one (`argc > base` guards `argv[base + 1]`, line 578) and can read `argv[4]` with arg_count 4.
- Fix sketch: index from base+1 and guard with `argc > base + n`.
- Confidence: high.

### 13. [medium] [correctness] display_js.cpp:392-438 — `drawBitmap` never draws on the AMOLED backend, the palette length is unchecked, and the size arithmetic overflows.
- Evidence: the binding passes `bpp8 = (bpp == 8)` and a palette only for bpp 4 or 1, but lib/DisplayDrivers/src/backends/ardgfx.cpp:363/888 start with `if (!_gfx || !data || !bpp8 || !cmap) return;`, so no combination satisfies both. `if (!palette || paletteSize == 0)` is the only palette check. `expectedSize = bitmapWidth * bitmapHeight * 2;` is int arithmetic on script values.
- Failure scenario: on waveshare-amoled-2-06, `display.drawBitmap(...)` is a silent no-op for every bpp. On palette-honouring backends, a 1-entry palette with 4bpp data reads past the palette. w=65536,h=65536 wraps `expectedSize` to 0 and passes the size check with an empty buffer. Line 472 also prints non-terminated typed-array data with `%s`.
- Fix sketch: convert to RGB565 in the binding, or give the HAL a real indexed-blit contract; validate palette >= 2^bpp entries; use `size_t` with overflow checks and reject non-positive dimensions.
- Confidence: high for the no-op and the palette check; medium for overflow impact (backend-dependent).

### 14. [medium] [leak] display_js.cpp:707-726 — `gifOpen` leaks the `Gif` when the open fails.
- Evidence: `Gif *gif = new Gif(); bool success = gif->openGIF(...); if (success) { ... return obj; } ... return JS_ThrowTypeError(ctx, "Failed to open GIF file");` with no `delete gif` on that path.
- Failure scenario: a script that probes for optional gifs in a loop leaks one `Gif` (plus any decoder buffers) per miss until the heap is exhausted.
- Fix sketch: `std::unique_ptr<Gif>`, released into `GifData` only on success.
- Confidence: high.

### 15. [medium] [leak] interpreter.cpp:136-147 — only i2c is reclaimed when a script ends; other script-acquired resources persist.
- Evidence: the cleanup path is `js_timers_deinit(ctx); i2c_js_release(); JS_FreeContext(ctx); free(mem_buf);`. Nothing resets `uartReady`/Serial1 (uart_js.cpp:8), `_txSessionActive`/RF module (subghz_js.cpp:10), `g_tagReader`/`g_srixReader` (rfid_js.cpp:14,31), BLE (`BLEDevice::init` in `ble.scan` and `ble.advertise`, never deinit), `hid_usb`, screen brightness, or `bruceConfigPins.rfFreq` (subghz_js.cpp:105).
- Failure scenario: a script calls `subghz.txSetup()` or `uart.begin(...)` and is aborted with Esc or throws. The CC1101 stays in TX setup, Serial1 stays bound to the pins, and the BLE stack stays resident until reboot.
- Fix sketch: a per-module `*_js_release()` registry called from one teardown function, modelled on `i2c_js_release`.
- Confidence: high.

### 16. [medium] [leak] interpreter.cpp:70-81, 91-98, 137-146 — script buffers leak on early-exit paths; bytecode is freed before the context and is loaded unchecked.
- Evidence: both "Failed to allocate memory" paths call `stopInterpreterTask(); return;` without freeing `script`, `scriptDirpath`, `scriptName`. `free((char *)script);` precedes `js_timers_deinit(ctx)` (which allocates) and `JS_FreeContext(ctx)`, while the engine header says "'buf' must be allocated as long as the JSContext exists" and "the bytecode is not checked so it should come from a trusted source". `.BIN` files are offered by the picker (line 184, 290). The `JS_NewContext` result is not null-checked.
- Failure scenario: low memory at launch leaks the whole script file each attempt. A crafted .bin on the SD card gives arbitrary memory corruption. A GC during teardown of a bytecode script may walk freed bytecode.
- Fix sketch: an RAII holder for the three buffers, freed after `JS_FreeContext`; gate bytecode behind a setting or a signature.
- Confidence: high for the leak; low for the teardown GC touching freed bytecode (not traced).

### 17. [medium] [race] runtime_js.cpp:6-8; subghz_js.cpp:26,62; audio_js.cpp:13,31; badusb_js.cpp:17; serial_js.cpp:82 — background mode and CLI re-entry run interpreter code concurrently with the main loop on shared globals.
- Evidence: `interpreter_state = 0;` releases `loop()` (src/main.cpp:608-610) while the interpreter task keeps executing bindings that use `tft`, the global `options` (`options.clear()` in dialog_js.cpp:121, menu_js.cpp:32), `returnToMenu`, and `check()`. `serialCli.parse(...)` is called from the interpreter task while `handleSerialCommands` (src/core/serialcmds.cpp:41,51) parses on its own path.
- Failure scenario: a script calls `runtime.toBackground()` and then `dialog.choice([...])`. It clears and refills the same `options` vector that the main menu's `loopOptions` is iterating: invalidated iterators and a destroyed `std::function` mid-call. Individual draw calls are mutex-protected in ardgfx, but cursor and text state interleave.
- Fix sketch: refuse UI bindings unless foreground; route script-issued CLI commands through the existing `cmdQueue`; give the script menus their own vector.
- Confidence: medium (the background path was not exercised).

### 18. [medium] [correctness] i2c_js.cpp:93-106, 108-147 — `i2c.read` and `i2c.writeRead` perform the bus transaction and then always throw.
- Evidence: `return JS_ThrowInternalError(ctx, "i2c.read: not implemented");` after `requestFrom`, with the TODO "Create JS_NewArrayBufferCopy in MicroQuickJS", although mquickjs.h already declares `JS_NewUint8ArrayCopy` (used in storage_js.cpp:84). `(uint8_t)len` also silently truncates lengths over 255.
- Failure scenario: any sensor script (`i2c.writeRead(0x68, "\x75", 1)`) throws every time.
- Fix sketch: return `JS_NewUint8ArrayCopy(ctx, buf.data(), got)`; range-check addr and len.
- Confidence: high.

### 19. [low] [correctness] globals_js.cpp:334-335; serial_js.cpp:58-65; notification_js.cpp:13,24; subghz_js.cpp:163-170; wifi_js.cpp:43,58-65; mic_js.cpp:68 — script-controlled durations are unbounded and cannot be interrupted.
- Evidence: `JS_ToInt32(ctx, &ms, argv[0]); vTaskDelay(pdMS_TO_TICKS(ms));`. `maxloops = t; ... while (maxloops) { ... maxloops -= 1;`. `delayMs = (uint32_t)d; ... delay(delayMs);`. `delayMicroseconds(-duration);`.
- Failure scenario: `delay(-1)`, `serial.readln(-1)` or `notification.blink(-1)` block for weeks. The Esc handler only runs between bytecodes, so the script can only be killed by reboot. `-duration` on INT_MIN is UB. `notification.blink` also hard-codes `digitalWrite(19, HIGH)`, a USB pin on ESP32-S3.
- Fix sketch: clamp to a sane maximum and sleep in slices that poll the interrupt condition (one shared `js_sleep_interruptible`).
- Confidence: high.

### 20. [low] [correctness] many call sites — engine error returns and NULL C strings are ignored.
- Evidence: `strcmp(JS_ToCString(ctx, jsvMessage, &sb), "Script exited")` (helpers_js.cpp:32); `char *script = readBigFile(...); JSValue ret = JS_Eval(ctx, (const char *)script, script_len, filename, 0);` with no NULL check (globals_js.cpp:20-22); `JS_ToInt32(ctx, &length, lengthVal);` with unchecked results throughout; `JS_PushArg` with no `JS_StackCheck` (wifi_js.cpp:149-152); `int nets = WiFi.scanNetworks(); JSValue arr = JS_NewArray(ctx, nets);` with negative error codes (wifi_js.cpp:78-79).
- Failure scenario: `load("/missing.js")` evaluates a NULL buffer. A script that hits out-of-memory reaches the fatal handler, where an exception value can reach `strcmp` as NULL. Recursive `load()` nests `JS_Eval` on the 8K/16K task stack with no depth limit.
- Fix sketch: check and propagate `JS_EXCEPTION`; null-check; add a load depth counter.
- Confidence: medium (the NULL-input behaviour of `JS_Eval` was not traced to a crash).

### 21. [low] [correctness] device_js.cpp:47 — `current_raw` reports the raw voltage.
- Evidence: `JS_SetPropertyStr(ctx, obj, "current_raw", JS_NewInt32(ctx, gi.volt_raw_mv));`; `DeviceGaugeInfo` has `curr_raw_ma` (src/hal/device.h:102).
- Failure scenario: `device.getBatteryDetailed().current_raw` returns millivolts.
- Fix sketch: use `gi.curr_raw_ma`.
- Confidence: high.

### 22. [low] [correctness] subghz_js.cpp:26,62-64; badusb_js.cpp:17; audio_js.cpp:13; nrf24_js.cpp:92; mic_js.cpp:76-84 — smaller logic defects.
- Evidence: `serialCli.parse("subghz tx_from_file " + String(filename) + ...)`: paths with spaces split into extra arguments, and script text is spliced into a CLI line. `if (buf[i] == 0 && i > 0) break;`: `nrf24.receive` truncates the payload at the first 0x00. `float parsedGain = (float)tmpGain / 10.0f;` while the doc comment and example say `gain: 2.5`, which becomes 0.2 and is rejected, silently giving 1.0.
- Failure scenario: `subghz.transmitFile("/my signal.sub")` fails. A received packet `01 00 02` is reported as "0100".
- Fix sketch: call the underlying functions directly instead of going through the CLI; return the real payload length; fix the gain parsing or the doc.
- Confidence: high.

### 23. [low] [design] gpio_js.cpp:6-168 — pin numbers from scripts go straight to `pinMode`/`digitalWrite`/ledc with no board deny-list.
- Evidence: `if (s && s[0] == 'G') pin = atoi(&s[1]); ... digitalWrite(pin, val);`; only `pinMode` rejects `pin < 0`.
- Failure scenario: `gpio.pinMode(<display QSPI, PMU I2C or flash pin>, OUTPUT)` blanks the AMOLED or hangs the PMU bus until reboot.
- Fix sketch: a board-provided `hal_gpio_is_user_pin(pin)` check in one shared `js_get_pin()` helper.
- Confidence: medium (reserved pins per board not enumerated).

### 24. [low] [design] display_js.cpp, gpio_js.cpp, rfid_js.cpp, helpers_js.cpp, keyboard_js.cpp — heavy copy-paste where small helpers would remove the bug classes above.
- Evidence: `if (argc > N && JS_IsNumber(ctx, argv[N])) JS_ToInt32(...)` appears 113 times in display_js.cpp and 29 in gpio_js.cpp. `if (target.isSprite) target.sprite->X(...); else target.display->X(...)` appears 21 times. `js_fill` repeats the same clamp block three times. `internal_print` (helpers_js.cpp:376) and `internal_print_mq` (serial_js.cpp:8) are near-identical, as are `atob`/`atob_bin` and the three keyboard switch blocks. rfid_js.cpp builds `{success,message}` objects about 20 times. `native_httpFetch` is a 290-line function.
- Fix sketch: `js_arg_int(ctx, argc, argv, i, def, lo, hi)`, a common drawing-surface interface for sprite and display, `js_result(ctx, ok, msg)`, and splitting `httpFetch` into parse / transfer / build-response.
- Confidence: high.

## Cross-cutting patterns
- **No GC discipline anywhere:** JSValues and JS-heap `char*` are treated as stable. A `JsRoot` RAII type plus a `js_to_String()` copy helper fixes findings 1, 4, 9 and most of 20 mechanically.
- **No typed argument layer:** every binding hand-rolls argc/type/range handling, which is where findings 5, 10, 12, 13, 19 and 23 come from.
- **Native handles are checked ad hoc:** one `js_opaque<T>(ctx, val, classId)` helper would cover finding 6; internal state must not live in script-visible globals (finding 8).
- **Interpreter lifecycle is global mutable state** (`script`, `scriptSize`, `interpreter_state`, `interpreterTaskHandler`, `options`, `returnToMenu`) shared by three tasks with no lock or atomic. It needs a single owner object and one teardown path that also releases per-module resources (findings 7, 15, 16, 17).
- **Two bugs in the Bruce fork of the engine** (out of my scope, but they surface through the glue): `JS_GetTypedArrayBuffer` ignores byteOffset (finding 11), and `JS_GetOwnPropertyByIndex` returns `JS_ToCString` through a function-local `JSCStringBuf` (mquickjs.c:2747-2753), so one-character object keys in `dialog.choice({a:"..."})` and `httpFetch` headers are dangling.
- **Cheap verification:** the simulator build with the engine's `DEBUG_GC` defined would turn most of findings 1 and 4 into immediate, reproducible failures.

## Coverage
- **Read fully:** interpreter.cpp/.h, helpers_js.cpp/.h, globals_js.cpp/.h, display_js.cpp, storage_js.cpp, dialog_js.cpp, keyboard_js.cpp, wifi_js.cpp, serial_js.cpp, buffer_js.cpp, runtime_js.cpp, menu_js.cpp, gpio_js.cpp, i2c_js.cpp, uart_js.cpp, mic_js.cpp, nrf24_js.cpp, ir_js.cpp, subghz_js.cpp, protopirate_js.cpp, badusb_js.cpp, ble_js.cpp, led_js.cpp, device_js.cpp, audio_js.cpp, notification_js.cpp, math_js.cpp, rfid_js.cpp, user_classes_js.h.
- **Skimmed:** mqjs_stdlib.c (function table and arg counts only), the engine's mquickjs.h/.c and README (API contracts only), src/main.cpp loop, src/core/serialcmds.cpp, src/core/scrollableTextArea.cpp, ardgfx.cpp `pushImage`.
- **Not reached:** mqjs_stdlib.h (generated), gen_mqjs_headers.py, the remaining `*_js.h` headers, the simulator stubs.
