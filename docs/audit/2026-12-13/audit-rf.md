# RF module audit — src/modules/rf/**

Read-only review. Nothing was built or run; every finding is from reading the code.

Provenance: `git log -- src/modules/rf` shows no commits by the fork author. All of this is upstream Bruce code (Pirata, Pablo Ortiz López, eadmaster, etc.), so every finding below is inherited, not fork-introduced.

Build flags: I did not find an explicit `-std=` or exception flag in `platformio.ini` for these boards; `-Os` is set. I assumed the Arduino-ESP32 defaults (exceptions off, so `std::bad_alloc` aborts).

Overall shape: the ported C decoders, the `rf_stream*` arena, `rf_codec.cpp` and `RfRxSession` are bounded and checked. The defects are in the higher-level glue (send / record / emit / scan / spectrum / waterfall / listen).

## Findings (most severe first)

### 1. [HIGH] [correctness] rf_scan.cpp:1094-1103 — `rf_scan()` never terminates and starts its sweep at 0 MHz
Evidence:
```cpp
float freq = 0;                              // never set to start_freq
while (max_loops || !check(EscPress)) {
    vTaskDelay(1 / portTICK_PERIOD_MS);
    max_loops -= 1;
    setMHZ(freq);
```
Failure scenario: the only caller is the CLI (`rf_commands.cpp:246`, `rf_scan(startFreq, stopFreq, 10 * 1000); // 10s timeout`). `max_loops` counts 10000 → 0, Esc is checked exactly once, then it becomes -1 and is non-zero again, so `||` short-circuits and Esc is never checked again. The command hangs until reboot. With the default `max_loops = -1` Esc is never checked at all. Separately, `freq` starts at 0, so the first pass steps 0 → stop_freq in 0.01 MHz steps; `setMHZ()` silently retunes anything below 280 to 433.92, so RSSI seen at 433.92 is recorded against a bogus `mark_freq`.
Fix sketch: `float freq = start_freq;` and `while (!check(EscPress) && (max_loops < 0 || max_loops-- > 0))`.
Confidence: high.

### 2. [HIGH] [buffer] rf_send.cpp:193-198 — `loopEmulate` indexes `bitList` by the `keyList` position with no bounds check
Evidence:
```cpp
for (int i = 0; uint64_t key : keyList) {
    data.Bit = bitList[i++];
    data.key = key;
    sendRfCommand(data);
}
```
Failure scenario: a `.sub` on SD with `Protocol: RcSwitch`, one `Key:` line and no `Bit:` line. `readSubFile` leaves `bitList` empty; pressing Sel reads `bitList[0]` through a null data pointer and crashes. With more keys than bits it reads past the end. `txSubFile` (line 363) guards the same access with `if (i < bitList.size())`.
Fix sketch: same guard here, or pair key and bit length in one struct at parse time.
Confidence: high.

### 3. [HIGH] [correctness] rf_send.cpp:15-18, 297-316, 170-185 — global parse lists are not cleared on failure paths, so one file's codes are transmitted with the next file
Evidence:
```cpp
std::vector<int> bitList; std::vector<int> bitRawList;
std::vector<uint64_t> keyList; std::vector<String> rawDataList;   // file scope
...
if (!full || full.size() > 16384) { full.close(); return false; }  // lists kept
...
if (!rf_protocol_load(text.c_str(), decoded) || decoded.decodedFile.isEmpty()) return false; // lists kept
```
and `loopEmulate` on exit clears only `keyList`/`bitList`, not `rawDataList`/`bitRawList`. `readSubFile` never clears at entry.
Failure scenario: open file A whose protocol is not in the registry and which is larger than 16 KiB (or fails `rf_protocol_load`). `readSubFile` returns false with A's `Key:`/`RAW_Data:` entries still in the globals. `sendCustomRF` does `continue`; the user picks file B, and `txSubFile` sends A's codes first, on B's frequency and preset.
Fix sketch: clear all four at the top of `readSubFile`; better, return them in a parsed-file struct and delete the globals.
Confidence: high.

### 4. [MEDIUM] [buffer] record.cpp:332-339 — unchecked `malloc` written immediately
Evidence:
```cpp
rmt_symbol_word_t *code = (rmt_symbol_word_t *)malloc(rx_size * sizeof(rmt_symbol_word_t));
...
for (size_t i = 0; i < rx_size; i++) { code[i] = rx_items[i];
```
Failure scenario: heap exhausted during a 20 s recording (each capture allocates) → NULL → write to address 0 → crash. The M5 path's helper at line 91 does check.
Fix sketch: skip the capture and re-arm when `code == nullptr`.
Confidence: high.

### 5. [MEDIUM] [buffer] rf_send.cpp:489-512 — unchecked `calloc` sized from the RAW data string
Evidence:
```cpp
int *transmittimings = (int *)calloc(sizeof(int), buff_size + 1);
...
transmittimings[transmittimings_idx] = data.substring(startIndex).toInt();
```
Failure scenario: replaying a long capture (up to 16384 durations → 64 KiB of ints) while `rfcode` (by-value copy), `data` (second copy) and the original are all live. `calloc` fails → null write → crash. Also, an empty token (double space, or a leading space) parses as 0, which is the terminator, so the transmit is silently cut short.
Fix sketch: null-check; parse straight into the `std::vector<int>` the RMT encoder needs; skip empty tokens.
Confidence: high for the missing check; the truncation needs a malformed data string.

### 6. [MEDIUM] [leak] Radio left in RX and resources not released on exit paths
Locations:
- `rf_listen.cpp:130-131` — function ends with `detachInterrupt(...)` only; no `deinitRfModule()` after `initRfModule("rx", freq)` at line 67.
- `rf_spectrum.cpp:305-307` — `rf_SquareWave` ends with `rx.end(); returnToMenu = true;`; `RfRxSession::end()` only frees RMT, the radio stays in RX.
- `rf_waterfall.cpp:14, 34-35` — `initRfModule("rx", ...)` then `if (option == 4) { return; }`; Esc out of the menu (option 0) also falls through without deinit.
- `record.cpp:239` (`if (status.frequency < 300) return;`) and `record.cpp:302` / `rf_spectrum.cpp:107` (`if (rx_ch == NULL) return;`) — radio initialised, not deinitialised.
- `record.cpp:407` — `if (returnToMenu || check(EscPress)) return;` skips the `free(code)` loop at 411, leaking every captured buffer.
Failure scenario: open RF Listen (or SquareWave, or Waterfall → Main Menu) and leave. The CC1101 stays in RX with the TX/RX expander lines set until some other RF feature deinitialises it — continuous battery drain on a watch. Esc out of Raw Record after capturing leaks all the capture buffers each time.
Fix sketch: a scope guard (`struct RfRadioGuard { ~RfRadioGuard(){ deinitRfModule(); } }`) at each entry point; make `RawRecording` own its buffers (`std::vector<std::vector<rmt_symbol_word_t>>`).
Confidence: high.

### 7. [MEDIUM] [race] emit.cpp:76, 102-105 — draw task is deleted while it may be inside a display call
Evidence:
```cpp
xTaskCreate(rf_raw_emit_draw, "RawEmitDraw", 4096, NULL, 1, &rf_raw_emit_draw_handle);
...
vTaskDelete(rf_raw_emit_draw_handle);
```
The task runs `tft.drawFastVLine` and `check()` every 100 ms.
Failure scenario: emission ends while the task is inside a `tft.*` call that holds the display/bus lock. The task is destroyed with the lock held and the next draw from the main loop blocks forever.
Fix sketch: set a stop flag, have the task exit its loop and `vTaskDelete(NULL)` itself, and wait for a done notification. Or draw from the main thread between codes.
Confidence: medium — I did not read the display driver to confirm a lock is held across these calls (HAL reviewer's scope).

### 8. [MEDIUM] [correctness] rf_send.cpp:23, 31-39 — `filesystem` global is never reset, so "Recent" stops working after the first file-system use
Evidence:
```cpp
FS *filesystem = NULL;                               // file scope
{"Recent",   [&]() { yield(); }               },
{"LittleFS", [&]() { filesystem = &LittleFS; }},
...
if (filesystem == NULL) { selected_code = selectRecentRfMenu(); ...
```
Failure scenario: Custom SubGhz → SD Card, exit. Custom SubGhz → Recent: `filesystem` is still `&SD`, so the SD browser opens instead of the recent list, until reboot. If the SD card has since been removed, `loopSD(*filesystem, ...)` runs on an unmounted FS.
Fix sketch: `filesystem = NULL;` at the top of `sendCustomRF`, or a local.
Confidence: high.

### 9. [MEDIUM] [correctness] record.cpp:315-317, rf_spectrum.cpp:120-122 — raw record and spectrum capture at most 64 symbols per burst
Evidence:
```cpp
rmt_symbol_word_t item[64];
ESP_ERROR_CHECK(rmt_receive(rx_ch, item, sizeof(item), &receive_config));
```
with `signal_range_max_ns = 12000000`.
Failure scenario: a remote that repeats a 24-bit frame with inter-frame gaps under 12 ms produces one burst of several hundred symbols. Only the first 64 are kept; the saved or replayed recording is cut off mid-frame. `RfRxSession` already allocates 256–8192 symbols and reports `bufferFull()`.
Fix sketch: use `RfRxSession` here (the M5 branch of the same function already does).
Confidence: medium — the buffer size is confirmed; I did not check the IDF source for exactly how overflow is reported.

### 10. [MEDIUM] [correctness] rf_scan.cpp:1070-1078 — `rfSaveSignal` returns true when the file could not be created
Evidence:
```cpp
if (file) { file.println(subfile_out); ... }
else { displayError("Error saving file", true); }
file.close();
return true;
```
Failure scenario: SD full or removed. `save_signal` sets `cap.saved = true`, the list shows `*`, auto-save silently loses every capture. The `println` result is not checked either. The `char *key` parameter is unused.
Fix sketch: return false in the else branch; compare bytes written to `subfile_out.length() + 2`.
Confidence: high.

### 11. [MEDIUM] [leak] rf_utils.cpp:523-528, rf_scan.cpp:822-823 — recent-codes list keeps full RAW payloads with no byte cap
Evidence:
```cpp
void addToRecentCodes(struct RfCodes rfcode) {
    recent_rfcodes.push_back(rfcode);
    if (recent_rfcodes.size() > RECENT_RFCODES_MAX) ...   // 15 entries, any size
```
`replay_signal` calls it on every replay; the scan list caps itself at 200 kB but this global does not.
Failure scenario: replay one long RAW capture (~100 kB of text on PSRAM builds) 15 times → ~1.5 MB held for the rest of the session, surviving exit from RF. On non-PSRAM boards 15 smaller copies still fragment the heap.
Fix sketch: dedupe by key/filepath, cap total bytes, or store `shared_ptr<const String>` for the data as `rf_protopirate.cpp` does.
Confidence: high for the mechanism; the sizes are my estimate.

### 12. [LOW] [correctness] record.cpp:128-130 — inter-capture gap wraps to ~65 s
Evidence:
```cpp
uint16_t gap = (uint16_t)(receivedTime - status.lastSignalTime - signalDurationMs - 5);
```
Failure scenario: `receivedTime` is when the main loop got to the capture, not when it arrived. If the first capture was picked up late (the loop was in `sinewave_animation`, a full-width redraw) and the second promptly, the difference minus duration minus 5 goes negative, wraps, and truncates to ~65500. `emit.cpp:93` then waits ~65 s between bursts and `save.cpp:63` writes `-65500000`. Gaps over 65.5 s truncate the other way.
Fix sketch: signed arithmetic clamped to `[0, 65535]`; timestamp in the RMT callback.
Confidence: medium on the arithmetic, low on how often it fires.

### 13. [LOW] [correctness] rf_send.cpp:162 — signed shift overflow building the KeeLoq fix word
Evidence: `data.fix = data.btn << 28 | data.serial;` — `btn` is `uint8_t` from `txt.toInt()` in the file, promoted to `int`.
Failure scenario: `Button: 8` or higher shifts into the sign bit (undefined behaviour); `Button: 255` silently discards high bits. GCC produces the wrapped value today.
Fix sketch: `(uint32_t(data.btn & 0xF) << 28) | (data.serial & 0x0FFFFFFF)`.
Confidence: high that it is UB; no observed misbehaviour.

### 14. [LOW] [buffer] rf_send.cpp:265-290 — `.sub` loader has no size limit on the legacy path
Evidence: `while (databaseFile.available()) { line = databaseFile.readStringUntil('\n'); ... rawDataList.push_back(txt);` — the 16384-byte check at line 301 applies only to the registry-protocol branch.
Failure scenario: a multi-megabyte RAW `.sub` is read line by line into `rawDataList`; when the vector or a `String` cannot grow, `push_back` aborts (no exceptions) or lines are silently dropped.
Fix sketch: reject files over `RF_DECODE_MAX_FILE_BYTES` up front, as `rf_protopirate.cpp:57-61` does.
Confidence: medium — not tested on device.

### 15. [LOW] [race] protocols/rf_decoder.cpp:93-98 — M5 edge ISR calls `digitalRead()`
Evidence: `static void IRAM_ATTR rf_m5_edge_isr() { ... bool level = digitalRead(rf_m5_pin);` while `rf_listen.cpp:9` says "MUST be fully IRAM-safe: no digitalRead() (lives in flash)".
Failure scenario: if the Arduino core is built with ISRs in IRAM, an edge during a flash write runs flash-resident code with the cache disabled and crashes. Applies to the M5 RF433 module only, not the CC1101 boards this fork targets.
Fix sketch: `gpio_get_level()` or a direct register read.
Confidence: low — whether `digitalRead` is in IRAM depends on `CONFIG_ARDUINO_ISR_IRAM`, which I did not check.

### 16. [LOW] [design] RfCodes passed and copied by value along the display/send path
Locations: `sendRfCommand(struct RfCodes rfcode)` plus `String data = rfcode.data;` (rf_send.cpp:398-406); `display_info(RfCodes received, ...)` and `display_signal_data(RfCodes received, ...)` with `std::string txt = received.data.c_str(); std::stringstream ss(txt);` just to count tokens (rf_scan.cpp:917, 949-960); `rfSaveSignal(float, RfCodes codes, ...)`; `rf_raw_save(RawRecording recorded)`; `keeloq_save(RfCodes data)`; `rfTransmitRawBits(RfCodes data)`.
Failure scenario: showing info for a 100 kB RAW capture makes four transient copies of the payload; on a small heap the `std::string` allocation aborts.
Fix sketch: `const RfCodes &` everywhere; count spaces in place, as `capture_label` already does.
Confidence: high.

### 17. [LOW] [design] Three hand-rolled copies of RMT receive and of the frequency hunt
Evidence: identical `xQueueSendFromISR` callbacks at record.cpp:6, rf_spectrum.cpp:32, rf_decoder.cpp:75, each with its own channel/queue/`ESP_ERROR_CHECK` setup (the first two abort the device on any RMT error). `rf_freq_scan()` (record.cpp:158, under a `// TODO: replace frequency scans ... with this unified function`) duplicates `RFScan::fast_scan()` (rf_scan.cpp:215) line for line. The 57-entry frequency menu is built four times (rf_utils.cpp:580, 614; rf_waterfall.cpp:51; rf_bruteforce.cpp:12).
Fix sketch: route record and spectrum through `RfRxSession`; one `FrequencyHunter`; one `rf_pick_frequency(float current)`.
Confidence: high.

### 18. [LOW] [design] Feature state in mutable globals with generic names
Evidence: emit.cpp:7-11 (`volatile float frequency`, `selPressed`, `escPressed`, `rssiCount`, `outputState`, all non-static); record.cpp:14-16 (`float phase`, `lastPhase`); rf_send.cpp:20-23 (`String filepath`, `FS *filesystem`, `num_steps_keeloq`); rf_listen.cpp:5-7; rf_utils.cpp:176 (`recent_rfcodes`).
Consequence: `keeloq_save` writes to whatever `filesystem`/`filepath` last held, and overwrites the user's `.sub` with only the KeeLoq fields; if `loopEmulate` is reached with `filesystem == NULL` it dereferences null. Findings 3 and 8 are direct results. External-linkage names like `frequency` and `filepath` invite ODR collisions.
Fix sketch: `static` or anonymous namespace at minimum; pass a context struct.
Confidence: high for the pattern; I did not find a current caller that reaches `loopEmulate` with a null `filesystem`.

## Cross-cutting patterns
- The radio and the capture buffers have no owner. Every feature pairs `initRfModule`/`deinitRfModule` and `malloc`/`free` by hand and misses at least one exit path (finding 6). One RAII guard and an owning `RawRecording` remove the whole class.
- `RfRxSession` is the correct, checked receive path and is already used by scan, SquareWave and ProtoPirate. Record and Spectrum still use the older 64-symbol hand-rolled path (findings 9, 17).
- `.sub` parsing is split between a strict path (`rf_protocol_load`, ProtoPirate: size limits, pulse limits) and a legacy path (`readSubFile` into globals: no limits, no pairing of key and bit length). Findings 2, 3, 5 and 14 are all on the legacy path.
- Allocation results are checked in the newer code and not in the older (findings 4, 5).
- Loop exit conditions and timing arithmetic mix signed, unsigned and narrowing casts without clamping (findings 1, 12, 13).
- Large `RfCodes` payloads are copied by value at nearly every call boundary (findings 11, 16).

## Coverage
Read fully: record.cpp, emit.cpp, save.cpp, rf_listen.cpp, rf_utils.cpp/.h, structs.h, rf_scan.cpp/.h, rf_send.cpp/.h, rf_spectrum.cpp, rf_waterfall.cpp, rf_bruteforce.cpp/.h, rf_jammer.cpp/.h, protocols/rf_decoder.cpp/.h, rf_stream.cpp/.h, rf_stream_memory.c, rf_raw_capture.h, rf_codes.h.
Skimmed: rf_protopirate.cpp (lines 1-420 and 560-620), rf_codec.cpp (100-337), rf_stream_support.c (1-120), decoders/rf_decoder_fiat_v2.c, decoders/manchester_helpers.cpp, and a grep of `memcpy`/`strcpy`/`sprintf` across decoders/*.c (all fixed-size).
Not reached: rf_protocol_engine.cpp, rf_keeloq*.cpp/.c, rf_registry*.cpp, rf_encoder.cpp, rf_legacy_migrate.cpp, rf_protocol_radio.cpp, rf_stream_internal.h, rf_stream.c, and the other ~60 per-protocol decoders.
