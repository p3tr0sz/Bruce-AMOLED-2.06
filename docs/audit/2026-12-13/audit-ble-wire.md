# Audit: ble, ble_api, badusb_ble, wire, others

Branch dev. Read-only review; nothing was built or run, so every finding is from reading code.

Context used for judging severity:
- NimBLE-Arduino 2.5.1 (platformio.ini:235), `NIMBLE_MAX_CONNECTIONS` = 3 (nimconfig.h:225).
- Loop task stack is 16 KB (`SET_LOOP_TASK_STACK_SIZE(16 * 1024)`, src/main.cpp:23).
- Serial CLI commands run on their own task (`serialcmds`, src/core/serialcmds.cpp:79-94), not on the UI/loop task.
- Both watch boards have 8 MB PSRAM; T-Watch Ultra builds with `USB_as_HID=1`.
- Shared I2C lock: `lockSysI2CBus()` / `SysI2CGuard` / `I2CLease` in src/core/bus_HAL.{h,cpp}. src/modules/wire/i2c_bus.cpp goes through `I2CLease` everywhere; I found no bypass there.
- Provenance: per `git diff upstream/main...HEAD`, the only fork-side changes in scope are badusb_ble (ducky_expr.cpp is new, ducky_typer.cpp is +1546 lines) and small edits in ble_common/ble_spam/BLE_Suite/ble_ninebot. Everything in wire/ and others/ is identical to upstream/main.

Counts: 2 high, 6 medium, 11 low.

---

## Findings

### 1. [HIGH] [leak/correctness] src/modules/ble/ble_ninebot.cpp:108 — every Ninebot entry takes a NimBLE client slot and never returns it; the 4th entry dereferences nullptr
Evidence:
```cpp
pClient = NimBLEDevice::createClient();                       // :108, in setup(), run by the ctor
pClient->setClientCallbacks(new ScooterClientCallbacks(), false);   // :109
...
BLENinebot::~BLENinebot() {
    if (!scooterDisconnected) pClient->disconnect();
    pBLEScan->clearResults();
}
```
The menu constructs a temporary each time (`{"Ninebot", [=]() { BLENinebot(); }}`, BleMenu.cpp:40). There is no `deleteClient` and no deinit. NimBLE's `createClient()` returns `nullptr` with "Unable to create client; already at max" once all 3 slots are used (NimBLEDevice.cpp:341-351).
Failure scenario: open Ninebot and leave it three times without any other feature deinitialising BLE in between; on the fourth entry `createClient()` returns nullptr and line 109 crashes. Each entry also leaks one `ScooterClientCallbacks` (`deleteCallbacks = false`).
Fix sketch: null-check the result; `NimBLEDevice::deleteClient(pClient)` in the destructor (or create the client once); deinit on exit (see finding 7).
Confidence: high. Upstream code.

### 2. [HIGH] [buffer] src/modules/others/u2f.cpp:262-288 — `cborSkip()` recurses on host-supplied nesting with no depth limit
Evidence:
```cpp
if (major == 4) {
    if (!cborReadLen(c, add, n)) return false;
    for (uint32_t i = 0; i < n; i++) {
        if (!cborSkip(c)) return false;
    }
```
(same for maps, :281-285). It is called on any unknown key of a CTAP2 request (:1213, :1219, :1278, :1303). The request is the reassembled CTAPHID message, up to `kMaxMessageSize` = 1024 bytes (:38), processed by `device.poll()` on the UI task (:1768).
Failure scenario: a USB host sends a makeCredential/getAssertion whose unknown map value is about 1000 bytes of `0x81` (array of one). Each byte adds one recursion level, so roughly 1000 nested frames run on a 16 KB stack, which overflows it and resets the device.
Fix sketch: pass a depth parameter and fail above a small bound (8 is plenty for CTAP2).
Confidence: medium. The unbounded recursion and its reachability are confirmed; I did not measure the frame size, so the exact depth that overflows is an estimate. Upstream code.

### 3. [MEDIUM] [correctness] src/modules/wire/logic_analyzer.cpp:598-635 — SUMP sample buffer never flushes because its `uint8_t` index is compared with 256
Evidence:
```cpp
uint8_t chunk[256];
uint8_t chunkLen = 0;
...
chunk[chunkLen++] = b;
if (chunkLen == sizeof(chunk)) {
    out.write(chunk, sizeof(chunk));
    chunkLen = 0;
}
...
if (chunkLen) out.write(chunk, chunkLen);
```
`chunkLen` wraps 255 -> 0, so the comparison with 256 is never true. There is no out-of-bounds write, but the buffer is overwritten in place.
Failure scenario: PulseView arms a capture of N samples (up to 16384). The device sends only the last `N % 256` samples (nothing at all when N is a multiple of 256), so the host times out or shows garbage.
Fix sketch: make `chunkLen` a `size_t`.
Confidence: high. Upstream code.

### 4. [MEDIUM] [correctness] src/modules/badusb_ble/ducky_typer.cpp:2294-2298 and 2499-2503 — `MediaCommands` and `PresenterMode` dereference a null HID pointer when BLE init is refused
Evidence: `ducky_startKb` returns early with `hid` still null on the low-RAM paths:
```cpp
if (!radioHasMemForBle(false)) {
    displayError(radioLowRamError("Low RAM: free WiFi/SD"), true);
    returnToMenu = true;
    return;                                    // :707-711, also :733-737
}
```
`ducky_setup` (:903) and `ducky_keyboard` (:2109) check `returnToMenu` afterwards. The other two do not:
```cpp
ducky_startKb(hid, true, 1);
displayTextLine("Pairing...");
while (!hid->isConnected() && !check(EscPress)) { delay(50); };      // :2298
```
```cpp
ducky_startKb(hid, ble, 3);
...
while (!hid->isConnected() && !check(EscPress)) { vTaskDelay(pdMS_TO_TICKS(1)); }   // :2503
```
Both are always entered after `safeCleanupDuckyBLE(hid)`, which nulls `hid`.
Failure scenario: Wi-Fi is up and heap is below the BLE threshold; the user opens "Media Cmds" or "Presenter mode"; the error is shown and the next line crashes on a null pointer.
Fix sketch: `if (returnToMenu || hid == nullptr) return;` after `ducky_startKb`, or have `ducky_startKb` return bool.
Confidence: high. The early return at :707 is a fork commit (7d1f088d) layered on an upstream one; the missing checks are upstream.

### 5. [MEDIUM] [race] src/modules/wire/logic_analyzer.cpp:51, 380-390, 515-577 — global `laSession` is used from the UI task and the serial-CLI task with no lock
Evidence: `static LaSession laSession;` holds raw `bufs[]` and `std::vector<uint32_t> edges[]`. The UI path (`la_capture_and_view`, `la_viewer`, `la_save_csv`, `wire_la_sump_stream` from SUMP mode) runs on the loop task. `wire_la_capture`, `wire_la_dump` and `wire_la_status` are called from the CLI callbacks (src/core/serial_commands/wire_commands.cpp:197-218) on the `serialcmds` task. `wire_la_capture` ends with `s = req;`, which reassigns all four vectors.
Failure scenario: the waveform viewer is open (iterating `s.edges[c]` in `render`) and a host sends `wire la capture ...`. The assignment frees the vector storage the viewer is reading, giving a use-after-free. Two overlapping captures can also both free the same `bufs[c]`.
Fix sketch: one mutex around every `laSession` use, or a busy flag that makes the second entry point return "ERR: busy" (the UART terminal already does this with `wireUartActive`).
Confidence: medium. The two task contexts are confirmed; the interleaving needs a user on the screen and a host on serial at the same time. Upstream code.

### 6. [MEDIUM] [leak] src/modules/badusb_ble/ducky_typer.cpp:2505-2509 — cancelling Presenter pairing returns without tearing down the BLE keyboard
Evidence:
```cpp
if (!hid->isConnected()) {
    displayWarning("Canceled", true);
    returnToMenu = true;
    return;
}
```
The normal exit at :2652-2654 calls `safeCleanupDuckyBLE(hid)`; this path does not. `hid` is a reference to the global `hid_ble`.
Failure scenario: the user opens Presenter mode and presses Esc before a host pairs. The `BleKeyboard`, the NimBLE stack and the advertisement stay alive, so the watch keeps advertising as a Logitech-OUI keyboard that a host can still pair with, and the BLE heap is held until some later feature calls `safeCleanupDuckyBLE` or `stopBLEStack`.
Fix sketch: call `safeCleanupDuckyBLE(hid)` on this path (a scope guard would cover all exits).
Confidence: high. Upstream code.

### 7. [MEDIUM] [leak] src/modules/ble/ble_ninebot.cpp:98-114 — Ninebot initialises NimBLE directly and never deinitialises it
Evidence: `NimBLEDevice::init("");` at :102, with no `radioHasMemForBle()` / `radioSafeBleInit()` and no deinit in `loop()` or the destructor. Every other BLE entry point in the fork was moved to `radioSafeBleInit` (see the fork diff in ble_common.cpp, ble_spam.cpp, BLE_Suite.cpp).
Failure scenario: (a) with low free heap the unguarded init is the half-initialised-controller case the fork's guard exists to prevent; (b) after leaving Ninebot the stack stays up and keeps its heap until another module tears it down.
Fix sketch: use `radioSafeBleInit("")` and bail out on failure; deinit on exit unless BLE was already active.
Confidence: medium. Code confirmed; I did not reproduce the low-RAM failure.

### 8. [MEDIUM] [correctness] src/modules/badusb_ble/ducky_typer.cpp:782-785 — wired BadUSB waits for a USB host forever with no way out
Evidence:
```cpp
while (!tud_mounted()) {
    printStatusBadUSBBLE("Waiting USB Host...");
    delay(500);
}
```
Reached from `ducky_setup(…, false)`, `ducky_keyboard(…, false)` and `key_input_from_string` (called from the file menu, src/core/sd_functions.cpp:812/824, and from a serial crypto command, src/core/serial_commands/crypto_commands.cpp:101).
Failure scenario: on the T-Watch Ultra (`USB_as_HID=1`) running on battery, the user picks "type to USB" or BadUSB; the loop never checks Esc, so the watch is stuck until it is reset. When triggered from the serial command it blocks the CLI task instead.
Fix sketch: poll `check(EscPress)` in the loop and return a failure the callers check.
Confidence: high for the UI paths. Upstream code.

### 9. [LOW] [race] src/modules/wire/logic_analyzer.cpp:79-89, 166-178 — ISR-to-task handoff uses `volatile` fields
Evidence: `struct LaRxState { volatile bool done; volatile uint32_t count; };`, written in `la_rx_done_cb` (`st->count = …; st->done = true;`) and read by the polling loop, then `s.symbols[c] = rx[c].count;`.
Failure scenario: `volatile` gives no ordering guarantee between the two stores as seen from the other core, so the task can in principle see `done` before `count` and record 0 symbols. In practice the 20 ms poll makes this very unlikely.
Fix sketch: `std::atomic` for both, or publish `count` through a task notification from the ISR.
Confidence: low that it ever fires; the pattern itself is confirmed.

### 10. [LOW] [correctness] src/modules/ble/ble_common.cpp:52-61 and ble_ninebot.cpp:32-34 — callback "overrides" have pre-2.x signatures and are never called
Evidence:
```cpp
void onConnect(BLEServer *pServer) { deviceConnected = true; };
void onDisconnect(BLEServer *pServer) { deviceConnected = false; }
void onWrite(NimBLECharacteristic *pCharacteristic) { data = pCharacteristic->getValue(); }
void onDisconnect(NimBLEClient *client) { scooterDisconnected = true; }      // ninebot
```
NimBLE 2.5.1 declares `onConnect(NimBLEServer*, NimBLEConnInfo&)`, `onDisconnect(NimBLEServer*, NimBLEConnInfo&, int)`, `onWrite(NimBLECharacteristic*, NimBLEConnInfo&)` and `onDisconnect(NimBLEClient*, int)`. None of the four uses `override`, so they compile as unrelated functions.
Failure scenario: in ble_common, `deviceConnected` can never become true, so `disPlayBLESend()` would show "BLE disconnect" forever. That function and `ble_test()` have no callers in `src/`, so today this is dead code (it also leaks `new MyServerCallbacks()` / `new MyCallbacks()` per call and uses raw `BLEDevice::init`). In Ninebot the effect is live but benign: a remote disconnect is not noticed, and a later `clientDisconnect()` calls `disconnect()` on a dead link.
Fix sketch: correct the signatures and add `override`; delete `ble_test`/`disPlayBLESend` if they are not coming back.
Confidence: high.

### 11. [LOW] [correctness] src/modules/ble/ble_common.cpp:121-126 — `stopBLEStack()` deletes `hid_ble` without updating the ducky instance counter
Evidence: `if (hid_ble) { delete hid_ble; hid_ble = nullptr; }` after `BLEDevice::deinit(true)`. `activeBLEInstances` (ducky_typer.cpp:49) is not decremented.
Failure scenario: after finding 6 leaves a keyboard alive, a BLE scan calls `stopBLEStack()`. The counter stays at 1, the next BLE-keyboard session raises it to 2, and `cleanupDuckyBLE` takes the "Not last instance" branch (:115) and skips `BleKeyboard::end()`. The stack is still torn down by the forced deinit in `safeCleanupDuckyBLE` (:154), so the visible effect is limited to the skipped `end()` (its server disconnect and the delete of its internal HID object) and a counter that only grows.
Fix sketch: drop the counter (there is only ever one instance, `hid_ble`) or reset it in `stopBLEStack()`.
Confidence: medium. I did not read `BleKeyboard`'s destructor, so what exactly leaks when `end()` is skipped is unverified.

### 12. [LOW] [buffer] src/modules/badusb_ble/ducky_typer.cpp:1705-1717 — IF-chain walk indexes `lines[]` with -1 when a DEFINE turns `END_IF` into `ELSE IF`
Evidence:
```cpp
size_t next = (size_t)prog.jump[here];
while (true) {
    String nt = lines[next];
    if (!duckyDefines.empty()) applyDuckyDefines(nt, duckyDefines);
    ...
    if (duckyBlockKind(nt) == DuckyBlock_ElseIf) {
        ...
        next = (size_t)prog.jump[next];
        continue;
```
The pre-scan classifies raw lines; this walk classifies lines after DEFINE expansion. `prog.jump[]` of an `END_IF` line is -1. The guard at :1694 ("a block keyword the pre-scan did not match … must not jump") covers the line being executed but not the lines visited by this walk.
Failure scenario: a script with `DEFINE END_IF ELSE IF 0`, then `IF 0` … `END_IF`. The walk treats the END_IF line as an ELSE IF, the condition is false, `next` becomes `(size_t)-1`, and `lines[next]` reads far out of bounds and crashes.
Fix sketch: in the walk, stop if `prog.jump[next] < 0` and call `fail(next, "unmatched block keyword")`.
Confidence: high on the logic; it needs a deliberately hostile or very odd script. Not in upstream/main.

### 13. [LOW] [correctness] src/modules/badusb_ble/ducky_typer.cpp:2016-2029 — script size is checked only after the whole file is in RAM
Evidence:
```cpp
while (payloadFile.available()) {
    String l = payloadFile.readStringUntil('\n');
    ...
    runner.lines.push_back(l);
    if (runner.lines.size() > DUCKY_MAX_LINES) break;
}
...
if (runner.lines.size() > DUCKY_MAX_LINES || ESP.getFreeHeap() < DUCKY_MIN_FREE_HEAP) {
```
Line length is unbounded and the free-heap test runs after loading.
Failure scenario: the user picks a large file that is under 4000 lines (a few hundred KB of long lines, or a binary). `push_back` can fail to allocate before the check runs; a failed `operator new` aborts rather than returning. PSRAM on these boards makes this less likely, but BLE is already initialised at this point.
Fix sketch: check `payloadFile.size()` against a cap up front, and test free heap inside the loop.
Confidence: medium (not reproduced). Not in upstream/main.

### 14. [LOW] [correctness] src/modules/badusb_ble/ducky_typer.cpp:603-607 — `findDuckyCommand("")` returns the zero-initialised cache entry before the first successful lookup
Evidence:
```cpp
static DuckyCommandLookup cached;
static char cachedCmd[40] = "";
if (strcmp(cmd, cachedCmd) == 0) { return &cached; }
```
Before any hit, `cachedCmd` is `""`, so an empty command "hits" and returns an entry with `command == nullptr`, `key == 0`, `type == 0` (`DuckyCommandType_Cmd`).
Failure scenario: first script after boot whose first executable line is whitespace-only (`execLine` only skips `line.length() == 0`, :1651), or `HOLD` with no argument (`resolveHoldKey`, :1401): the interpreter calls `kb->press(0)` instead of ignoring the line or reporting "HOLD needs a key". Only possible until the first real command is looked up.
Fix sketch: return nullptr for an empty `cmd`, or track a `cacheValid` flag. Better, return the entry by value and drop the cache.
Confidence: high on the logic, low impact. The cache is upstream; the new callers are not.

### 15. [LOW] [correctness] src/modules/ble/BLE_Suite.cpp:4541 — unsigned underflow in the fallback MAC search
Evidence: `for (int i = 0; i < addressInfo.length() - 17; i++) {` — `String::length()` is unsigned, so for strings shorter than 17 characters the bound wraps to about 4 billion.
Failure scenario: `parseAddress()` with a short or empty string (the first loop cannot match it) spins through `substring`/`charAt` until `i` overflows; the device appears hung. The single caller (:4895) passes a scan-derived string that normally contains a full MAC.
Fix sketch: `for (int i = 0; i + 17 <= (int)addressInfo.length(); i++)`.
Confidence: medium (path reachability from the UI not confirmed).

### 16. [LOW] [design] src/modules/ble/ble_ninebot.cpp:66-80, 147-186 and src/modules/wire/i2c_bus.cpp:215 — menus re-enter themselves from their own option callbacks
Evidence: each Ninebot payload option ends with `std::vector<Option> nextOpts = buildModelOptions(pTXChar, deviceSelection); loopOptions(nextOpts);`; each device option calls `loopOptions(deviceSelection)` from inside a lambda stored in `deviceSelection`; I2C has `{String("Scan again"), []() { i2c_scan_menu(); }}`.
Failure scenario: every payload sent, failed connection or rescan adds another `loopOptions` frame plus a new options vector that is only released when the whole chain unwinds. A long session grows the stack and heap steadily.
Fix sketch: have the callback set a "next action" value and loop in the caller.
Confidence: high on the pattern; I did not measure how many levels fit in 16 KB.

### 17. [LOW] [buffer] src/modules/ble/ble_sniffer.cpp:73-74 — one-byte over-read of peer manufacturer data (LITE_VERSION builds only)
Evidence: `if (payload.size() >= 6) { uint32_t modelId = (payload[4] << 16) | (payload[5] << 8) | payload[6];`
Failure scenario: an advertiser sends exactly 6 bytes of manufacturer data with company ID 0xFE2C; viewing its details reads `payload[6]` past the vector. The copy in BLE_Suite.cpp:3887 correctly checks `>= 7`. Not compiled for the watch targets.
Fix sketch: `>= 7`, or share one implementation (see finding 18).
Confidence: high.

### 18. [LOW] [design] duplicated blocks that have already drifted
- `SnifferPacket`, `payloadToHex`, `parseManufacturerData` and `BLE_Sniffer()` exist in both ble_sniffer.cpp and BLE_Suite.cpp:3826-4160; finding 17 is the result.
- The Galaxy Buds / Galaxy Watch payload builders appear twice in ble_spam.cpp (383-453 and 1388-1454), byte for byte.
- The scan-result classification loop in `selectTargetFromScan` is pasted for the active and passive passes (BLE_Suite.cpp:4222-4250 and 4261 onward).
- The Presenter key handlers for Sel/Next/Prev are three copies of one block (ducky_typer.cpp:2587-2635).
- `SAMSUNG_MAC_OUIS` and `isSamsungDevice` are defined in both ble_spam.cpp:72/246 and BLE_Suite.cpp:71/84.
Confidence: high.

### 19. [LOW] [design] `ScannerData` in BLE_Suite.cpp:97-211 carries a mutex and snapshot cache for a concurrency that does not exist, and its failure mode is silent
Evidence: all `addDevice` calls come from the synchronous `getResults()` loops on the UI task (4249 onward); `g_scanCallbacks` in ble_common.cpp:88 is an empty class. `getSnapshot()` reads `snapshotCache` and `cacheTimestamp` before taking the mutex (:142), so it would not be safe if a second task were ever added, and `addDevice` drops the device when the 10 ms take times out. The class also stores six parallel vectors instead of one vector of structs.
Fix sketch: either remove the locking and the cache, or make it correct (check the cache under the lock) before any async scan callback is introduced.
Confidence: high on the code as read; I did not read every caller of `getSnapshot()`.

---

## Cross-cutting patterns

- BLE lifecycle is tracked in five places: `activeBLEInstances` (ducky), `BLEStateManager::bleInitialized` (BLE_Suite), `is_ble_inited` (ble_common), the spam advertiser, and Ninebot's raw init. Findings 1, 6, 7 and 11 all come from one path not knowing what another did. A single owner with scoped acquire/release would remove the class.
- Early `return` paths skip cleanup (findings 4, 6, 8). BLE_Suite already has an `AutoCleanup` guard; the ducky/HID code does not use one.
- Callback classes never use `override` (finding 10). Adding it across the BLE tree turns the next NimBLE signature change into a compile error.
- State shared between tasks is unguarded or relies on `volatile` (findings 5, 9; also `PendingCommandState::ready` in u2f.cpp:115, which hands a 1 KB buffer from the USB task to the UI task with a `volatile bool`).
- Narrow integer types used as lengths and indices (`uint8_t chunkLen` in finding 3; `uint8_t name_len = customName.length()` in ble_spam.cpp:358; unsigned subtraction in finding 15).
- Static caches that return pointers into shared storage (`findDuckyCommand`, `findDuckyCombination`, `bleSpamDeviceNameBuf`). The ducky code already has to copy the result defensively (:1820-1827); returning by value is simpler.

## Checked and found sound

- ducky_expr.cpp: recursion bounded by `DUCKY_EXPR_MAX_DEPTH`, number parsing rejects values above 0xFFFF, shifts and division by zero are guarded, all arithmetic is widened before truncation.
- ducky_typer.cpp function calls are bounded by `DUCKY_MAX_CALL_DEPTH`; block matching is validated before anything is typed.
- u2f.cpp CTAPHID reassembly (:760-818): `bc`, `chunk` and `remaining` are all clamped to the 1024-byte buffers; CBOR byte/text reads check `c.p + len > c.end` with `len` capped at 16 bits.
- ble_spam.cpp advertisement builders: name lengths are clamped before each `memcpy`.
- BLE_Suite.cpp `performRealHandshake` (:1153-1158) checks the peer response length before copying the 65-byte key.
- sump_server.cpp command parsing: fixed 4-byte reads with timeouts, `readCount` clamped to 16384.

## Not verified

- Worst-case stack use of the ducky interpreter (8 nested function calls, each through a 16-deep parenthesised expression) against the 16 KB loop stack. I could not estimate frame sizes reliably without a build.
- Whether exceptions are enabled in this toolchain (the BLE code uses `try/catch`, and no `-fno-exceptions` appears in the ini files I checked). Finding 13 assumes allocation failure is fatal either way.
- `BleKeyboard` internals in lib/Bad_Usb_Lib beyond `end()` (out of scope). While reading `end()` I noticed `pServer->getPeerInfo(i)` inside a loop over `j` (BleKeyboard.cpp:211); passing this to whoever owns lib/.

## Coverage

- Read fully: badusb_ble/ducky_expr.cpp, badusb_ble/ducky_typer.cpp, ble/ble_common.cpp, ble/ble_ninebot.cpp, ble/ble_sniffer.cpp, ble/fastpair_crypto.cpp, wire/logic_analyzer.cpp, wire/sump_server.cpp, wire/uart_terminal.cpp, wire/i2c_bus.cpp.
- Read in part: ble/ble_spam.cpp (lines 325-625, 1017-1700), ble/BLE_Suite.cpp (40-400, 1137-1270, 1687-2026, 3851-4060, 4163-4282, 4499-4566, 5361-5500; about a fifth of the file), others/u2f.cpp (100-375, 735-855, 1195-1306, 1740-1784), wire/continuity.cpp (1-90), wire/jtag_scan.cpp (1-60).
- Not reached: ble_api/** (ble_api.cpp, BLESerialService, BatteryService, BruceBLEService), ble/HFP_Exploit.cpp, the rest of BLE_Suite.cpp (HID/FastPair/audio attack engines and the menu code), wire/spi_bus.cpp, wire/wire_tools.h, others/audio.cpp, mic.cpp, clicker.cpp, ibutton.cpp, audio_player.cpp, timer.cpp, tururururu.cpp, qrcode_menu.cpp. The GATT write/notify callbacks in ble_api are the largest unreviewed risk in my scope.
