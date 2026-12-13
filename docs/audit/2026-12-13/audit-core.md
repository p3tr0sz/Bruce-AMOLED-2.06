[HIGH] [race] src/core/connect/esp_connection.cpp:239 (also :198) — ESP-NOW receive callback mutates `std::vector`s that the main loop reads and erases, with no lock
  Evidence: callback (WiFi task): `recvQueue.push_back(recvMessage);` and `peerOptions.push_back({macLabel.c_str(), [this, peerMac]() { setDstAddress(peerMac); }});`. Main loop: `Message recvFileMessage = recvQueue.front(); recvQueue.erase(recvQueue.begin());` (file_sharing.cpp:89-90, serial_commands.cpp:127-128) and `loopOptions(peerOptions);` (esp_connection.cpp:29). `printMessage()` also runs in the callback with `delay(100)` plus Serial prints.
  Failure scenario: a frame arrives while the main loop is in `erase()`/`front()`, or a pong arrives while `loopOptions` iterates `peerOptions`; `push_back` reallocates and the other task uses freed storage, giving heap corruption or a crash. `recvQueue` is unbounded (250 B per frame), so a broadcast flood during "receive" exhausts the heap. `sendStatus`/`recvStatus`/`lastSenderMac` are also written cross-task as plain fields.
  Fix sketch: replace `recvQueue` with a bounded FreeRTOS queue (`xQueueSend` from the callback, `xQueueReceive` in the loop); queue peer MACs the same way and build `peerOptions` on the main task; make the status fields `std::atomic`; drop `delay`/printing from the callback.
  Confidence: high

[HIGH] [buffer] src/core/serial_commands/util_commands.cpp:350 — `display dump` puts a 32 KB array on the 8 KB serial-commands task stack
  Evidence: `uint8_t binData[MAX_LOG_ENTRIES * MAX_LOG_SIZE];` with `MAX_LOG_ENTRIES 256`, `MAX_LOG_SIZE 128` under `BOARD_HAS_PSRAM` (include/tftLogger.h:35-36); `#define SERIAL_CMDS_TASK_STACK_SIZE 8192` (include/precompiler_flags.h:10); `display.addPosArg("option", "dump");`.
  Failure scenario: both fork boards define `BOARD_HAS_PSRAM`. Sending `display` (dump is the default argument) over USB serial, WebUI `/cm`, or ESP-NOW overflows the stack and panics or silently corrupts adjacent heap.
  Fix sketch: allocate from heap/PSRAM as `/getscreen` does (or share that buffer), or stream entries straight from the log.
  Confidence: high

[HIGH] [correctness] src/core/wifi/webInterface.cpp:235-240 — upload handler spins forever if the destination cannot be opened, and uses a cross-request global for the target folder
  Evidence: `RETRY: request->_tempFile = _webFS.open(uploadFolder + "/" + filename, "w"); if (!request->_tempFile) { goto RETRY; }`. `uploadFolder`/`_webFS` are globals set by `listFiles()` (`_webFS = fs; ... uploadFolder = folder;`) and mutated in the handler (`if (uploadFolder == "/") uploadFolder = "";`).
  Failure scenario: (a) FS full, SD removed, an invalid name, or a nested path whose parent creation failed makes `open` fail; the async_tcp task loops forever (its WDT is disabled by `CONFIG_ASYNC_TCP_USE_WDT=0`) and all networking is dead until reboot. (b) A second browser tab or client lists another folder mid-upload, and later files land in the wrong folder or filesystem.
  Fix sketch: one attempt, then answer 500 and abort; pass folder and fs as request parameters and keep the open `File` in `request->_tempFile` only.
  Confidence: high

[HIGH] [buffer] src/core/wifi/webInterface.cpp:246-257 — encrypted upload works once per boot and reads past the chunk buffer
  Evidence: `static int chunck_no = 0; if (chunck_no != 0) { request->send(404, "text/html", "file is too big"); return; } else chunck_no += 1;` and `String plaintext = String((char *)data).substring(0, len);`
  Failure scenario: `chunck_no` is never reset, so every encrypted upload after the first fails with "file is too big" until reboot, leaving an empty `.enc` file. `data` is not NUL-terminated, so `String(char*)` runs `strlen` past the TCP buffer (over-read, possible fault) and truncates at any embedded NUL. `request->send()` inside the upload callback is followed by a second send in the completion handler.
  Fix sketch: keep per-request state in `request->_tempObject`; build the plaintext with a length-aware copy; accumulate chunks or reject by total length.
  Confidence: high

[HIGH] [correctness] src/core/passwords.cpp:162 (with :16-20, :114-119) — encrypted files often cannot be decrypted, and the "10-pass" key derivation is a single MD5
  Evidence: encode: `dataStrHex += String(dataStr[i], HEX) + " ";` (no zero padding). Decode: `for (int i = 0; i < cypertextData.length(); i += 3) { ... hexCharToDecimal(cypertextData[i]); ... cypertextData[i + 1]`. KDF: `String hash = password; for (...) { md5.begin(); md5.add(hash); md5.calculate(); }` — `hash` is never updated.
  Failure scenario: any ciphertext byte below 0x10 (about 1 in 16 per byte) is written as one hex digit; the fixed 3-character stride mis-parses the rest, `isValidAscii` fails, and the user sees "decryption failed (invalid password?)". The stored secret is unrecoverable on-device. Separately, the key is `MD5(password)` used as a repeating 16-byte XOR pad, so 16 known plaintext bytes recover the keystream.
  Fix sketch: emit `%02X` and parse by tokens; use mbedTLS PBKDF2 + AES-GCM (already linked) under a new `Version`, keeping a v1 decoder that tolerates one-digit tokens.
  Confidence: high on the code; I did not run an encrypt/decrypt round trip

[HIGH] [correctness] src/core/serial_commands/storage_commands.cpp:155-163 (also crypto_commands.cpp:55-56, interpreter_commands.cpp:30) — `_readFileFromSerial` result is dereferenced without a null check and leaked on most paths; the size comes unchecked from the command line
  Evidence: `int fileSize = sizeStr.toInt(); ... char *txt = _readFileFromSerial(fileSize + 2); if (strlen(txt) == 0) return false; File f = ...; if (!f) return false; ... free(txt);`. crypto: `char *txt = _readFileFromSerial(); if (strlen(txt) == 0) return false; String txtString = String(txt);` with no `free` anywhere. js: `fileSize = strFileSize.toInt(); char *txt = _readFileFromSerial(fileSize + 2);`
  Failure scenario: `storage write /x 99999999` (or 2147483647, where `fileSize + 2` overflows) makes malloc return NULL and `strlen(NULL)` faults. Empty input or a failed open leaks the buffer. Every `crypto encrypt_to_file` leaks `SAFE_STACK_BUFFER_SIZE` bytes. `js run_from_buffer -5` requests about 4 GB.
  Fix sketch: return an owning type (`std::unique_ptr<char[], free>` or `String`); validate `0 < size <= cap` first; null-check at every caller.
  Confidence: high

[MEDIUM] [correctness] src/core/serial_commands/rf_commands.cpp:62-65, 99-103, 146-150; screen_commands.cpp:69; sound_commands.cpp:19-20 — `std::stoul`/`std::stoull` on untrusted arguments aborts the firmware
  Evidence: `uint64_t key = std::stoull(strKey.c_str(), nullptr, 16); unsigned long frequency = std::stoul(strFrequency.c_str());`
  Failure scenario: `tone abc 100` or `subghz tx zz 433920000 1 1` makes libstdc++ call `__throw_invalid_argument`, which is `abort()` when exceptions are off, and the device reboots. The same commands are reachable from WebUI `/cm` and ESP-NOW.
  Fix sketch: one helper `bool parseUint(const String&, T&, int base)` over `strtoull` with end-pointer and range checks, used by every command.
  Confidence: high on the code; medium on abort, since I assumed Arduino-ESP32's default `-fno-exceptions` and found no override in platformio.ini

[MEDIUM] [correctness] src/core/sd_functions.cpp:307-314 — pasting a file into its own folder truncates the source
  Evidence: `File sourceFile = fs.open(fileToCopy, FILE_READ); ... File destFile = fs.open(path + "/" + fileToCopy.substring(fileToCopy.lastIndexOf('/') + 1), FILE_WRITE);` with no same-path check.
  Failure scenario: Copy `/docs/a.txt`, then Paste while still in `/docs`. The destination equals the source, `FILE_WRITE` truncates it, the read loop sees 0 bytes and returns true; the file is now empty.
  Fix sketch: refuse or auto-suffix when the destination equals the source (reuse `createNewFile`'s `_N` logic); copy to a temp name and rename.
  Confidence: medium (LittleFS allows the second open; FatFS depends on `CONFIG_FATFS_FS_LOCK`, which I did not check)

[MEDIUM] [race] src/core/config.cpp:932-952 and src/core/wifi/webInterface.cpp:181, 420, 440, 733 — web handlers mutate `bruceConfig` and rewrite the config file from the async_tcp task
  Evidence: `bool BruceConfig::isValidWebUISession(...) { ... webUISessions.erase(it); webUISessions.push_back(token); ... saveFile(); return true; }`; `saveFile()` ends with `if (setupSdCard()) copyToFs(LittleFS, SD, filepath, false);`
  Failure scenario: two browsers with different sessions alternate requests, so each authenticated request erases and re-pushes the vector, then does a full LittleFS rewrite plus SD copy on the network task. Meanwhile the main task changes any setting (`toJson()` iterates `webUISessions`) or the serial task runs `settings`. That is a vector use-after-free, or two writers truncating `/bruce.conf` at once. It also causes flash wear and SD/SPI access from a third task.
  Fix sketch: guard `BruceConfig` with a mutex; have callbacks only set a dirty flag and let the main loop save; keep sessions RAM-only.
  Confidence: high

[MEDIUM] [race] src/core/serial_commands/util_commands.cpp:237, 316-320, 384-415; src/core/utils.cpp:286 — the serial-commands task reads the global `options` vector and runs whole UI flows while the main task owns them
  Evidence: `for (auto opt : options) {` (optionsList, getOptionsJSON); `options[forceMenuOption].label.c_str()`; `_menuItems[i]->optionsMenu();`, `loopSD(LittleFS);`, `startWebUi(!noAp);` — all called from `_serialCmdsTaskLoop`.
  Failure scenario: `nav`/`optionsJSON` arrives while the main task executes `options = {...}`; the copy-iteration reads destroyed `Option` objects (String plus `std::function`) and crashes. `loader open <app>` starts a second menu loop on another task, so two tasks draw and consume input flags at once. `getOptionsJSON` also does not escape labels, so an SSID or filename containing `"` yields broken JSON.
  Fix sketch: the serial task should only enqueue intents (the `forceMenuOption` pattern) for the main loop; snapshot `options` under a mutex for listing; JSON-escape labels.
  Confidence: high

[MEDIUM] [correctness] src/core/serialcmds.cpp:25-42 — command results are matched to the wrong caller
  Evidence: `if (!waitForResponse) { return true; }` then `if (xQueueReceive(rspQueue, &result, pdMS_TO_TICKS(20))) { return result; }`, while the worker always does `xQueueSend(rspQueue, &result, 0);`. Also `strncpy(packet.text, command.c_str(), sizeof(packet.text) - 1);` truncates silently at 511 bytes.
  Failure scenario: WebUI `/cm` (wait=false) leaves its result in `rspQueue`; the next waiting caller (ESP-NOW `displayRecvCommand(parseSerialCommand(recvCommand))`) pops that stale value. Any command slower than 20 ms reports "failed" and its late result poisons the next call.
  Fix sketch: put a sequence id or per-call reply semaphore in `CmdPacket`; do not post replies for fire-and-forget commands; reject over-long commands.
  Confidence: high

[MEDIUM] [correctness] src/core/config.cpp:129, 135, 141, 234 (same pattern in src/core/theme.cpp:91-98) — `strtoul` gets a null pointer when a colour key is not a JSON string
  Evidence: `if (!setting["priColor"].isNull()) { priColor = strtoul(setting["priColor"], nullptr, 16);`
  Failure scenario: a `bruce.conf` on SD or LittleFS (editable via WebUI or mass storage) with `"priColor": 65535` passes `isNull()`, the `const char*` conversion yields nullptr, and `strtoul(nullptr, …)` faults during boot config load. The device boot-loops until the file is removed.
  Fix sketch: `if (auto s = setting["priColor"].as<const char*>()) ...`, also accepting integers; make all `fromFile` fields type-checked with `is<T>()`.
  Confidence: medium-high (did not execute)

[MEDIUM] [correctness] src/core/sd_functions.cpp:915-921 — `getFsStorage` refuses LittleFS when it is nearly full, so nothing can be read or deleted to free space
  Evidence: `if (sdcardMounted) fs = &SD; else if (checkLittleFsSize()) fs = &LittleFS; else return false;`; callers: `removeCallback`: `if (!getFsStorage(fs)) return false;`, likewise ls/cat/md5/stat, `BruceConfig::fromFile`, `FileSharing::appendToFile`.
  Failure scenario: no SD and under 4096 bytes free on LittleFS. `rm /big.file` fails before trying, config is not loaded at boot (defaults used), and `checkLittleFsSize()` calls `displayError` from whichever task invoked it.
  Fix sketch: split into `storageForRead()` (never fails on free space) and `storageForWrite(minFree)`; return a status and let the UI layer display it.
  Confidence: high

[MEDIUM] [correctness] src/core/sd_functions.cpp:237, 244 — the free-space check in `copyToFs` never runs, and the malloc is unchecked
  Evidence: `bool copyToFs(FS from, FS to, String path, bool draw)` ... `if (&to == &LittleFS && (LittleFS.totalBytes() - LittleFS.usedBytes()) < tot)` ... `uint8_t *buff = (uint8_t *)malloc(bufSize); while ((bytesRead = source.read(buff, bufSize)) > 0)`
  Failure scenario: `to` is a by-value copy, so its address never equals `&LittleFS`. "Copy->LittleFS" of a large file fills the flash, fails mid-write and leaves a partial file. Under low heap `buff` is NULL and `source.read(NULL, …)` faults. `int tot`/`360 * prog / tot` overflow past about 5.9 MB.
  Fix sketch: take `FS&`; check space before creating the destination; null-check the buffer; use `size_t`. Merge with `pasteFile` and `MifareKeysManager::copyFileToFS` into one `copyStream(File&, File&, progressCb)`.
  Confidence: high

[MEDIUM] [buffer] src/core/connect/file_sharing.cpp:153-176 and src/core/connect/serial_commands.cpp:90-111 — ESP-NOW receive trusts sender-supplied paths, and command authorization rests on a spoofable, racy MAC
  Evidence: `String messageFilepath = String(fileMessage.filepath); ... if (!(*fs).exists(messageFilepath)) (*fs).mkdir(messageFilepath); ... recvFileName = messageFilepath + "/" + filename + ext;`. Commands: `bool authorized = isAuthorizedPeer(lastSenderMac); ... padprintln("From: " + senderStr); ... if (trustPeer) { setDstAddress(lastSenderMac); }`; `lastSenderMac` is overwritten per frame in the callback; peers use `peerInfo.encrypt = false`.
  Failure scenario: while the watch is in "Receive File", any device in range sends `filepath="/BruceWebUI"`, `filename="index.html"` (or a script into `/BruceJS`, `/scripts`) and plants it with no prompt; `isFile` is never checked and frames from several senders interleave into one file. For commands, a second frame between queueing and the dialog changes `lastSenderMac`, so the "From:" shown and the MAC stored by "Always allow peer" may not be the command's sender. After trust, anyone spoofing that MAC runs arbitrary CLI commands unprompted.
  Fix sketch: store the sender MAC inside each queued message; bind a transfer to its first sender; confine received files to a fixed inbox directory with a sanitized basename; confirm sender and filename on-screen; use ESP-NOW encryption with a pairing key before "always allow".
  Confidence: high

[MEDIUM] [correctness] src/core/wifi/webInterface.cpp:398, 580-582, 598-679, 728-739, 543-566 — state-changing GET endpoints with no CSRF protection, and `/cm nav` blocks the network task for a caller-chosen time
  Evidence: `DefaultHeaders::Instance().addHeader("Access-Control-Allow-Origin", "*");`; `server->on("/reboot", HTTP_GET, ...ESP.restart()`; `/file` GET `action=delete`; `/wifi` GET `bruceConfig.setWebUICreds(usr, pwd)`; cookie set as `"BRUCESESSION=" + token + "; Path=/; HttpOnly"` (no SameSite). nav: `time = cmnd.substring(cmnd.lastIndexOf(' ')).toInt(); ... while (tmp > millis()) { ... vTaskDelay(pdMS_TO_TICKS(190)); }` inside the handler.
  Failure scenario: with a live session, a link or redirect to `http://bruce.local/wifi?usr=a&pwd=b` (top-level GET, cookie sent) replaces the WebUI credentials; the same works for `/file?action=delete&name=/…` and `/reboot`. `cmnd=nav sel 6000000` parks the single async_tcp task for 100 minutes, with its WDT disabled.
  Fix sketch: make mutations POST with a per-session CSRF token or Origin check; set `SameSite=Strict`; drop the wildcard CORS header; clamp nav duration and run the press on the main loop.
  Confidence: high on the code; medium on exploitability, which depends on browser SameSite defaults

[MEDIUM] [correctness] src/core/wifi/webInterface.cpp:351-355 — custom WebUI lookup skips LittleFS whenever an SD card is mounted, and mounts the SD from the network task for unauthenticated requests
  Evidence: `if (setupSdCard()) { if (SD.exists("/BruceWebUI/" + filename)) fs = &SD; } else if (LittleFS.exists("/BruceWebUI/" + filename)) { fs = &LittleFS; }`
  Failure scenario: with an SD card lacking `/BruceWebUI`, a custom UI on LittleFS is never served. `setupSdCard()` (SPI bus acquire, `SD.begin`) runs on async_tcp for every `/index.css`, `/index.js`, `/theme.css` hit before login, concurrent with main-task SD/display SPI use. Elsewhere, `listFiles`/`/file`/`/edit` do SD I/O from the same task without bus arbitration.
  Fix sketch: `if (sdcardMounted && SD.exists(..)) … else if (LittleFS.exists(..))`; never mount from a callback; funnel filesystem work through one storage mutex or task.
  Confidence: high on the logic; medium on the SPI race, since I did not audit `acquireSPIBus` locking

[MEDIUM] [correctness] src/core/configPins.cpp:450-454 — `setW5500Pins` overwrites the LoRa bus instead (copy-paste)
  Evidence: `void BruceConfigPins::setW5500Pins(SPIPins value) { LoRa_bus = value; validateSpiPins(W5500_bus); saveFile(); }`
  Failure scenario: configuring W5500 pins leaves `W5500_bus` unchanged, clobbers the LoRa pins with unvalidated values, and persists that.
  Fix sketch: `W5500_bus = value;`; replace the per-bus setters with one `setSpiBus(SPIPins BruceConfigPins::*member, SPIPins)`.
  Confidence: high

[MEDIUM] [correctness] src/core/sd_functions.cpp:708 — folder rename builds a path with no separator
  Evidence: `renameFile(fs, Folder + fileList[index].filename, fileList[index].filename);`, versus Delete on the next line: `deleteFromSd(fs, Folder + "/" + fileList[index].filename)`.
  Failure scenario: in `/music`, long-press folder `old` → Rename calls `fs.rename("/musicold", "/<new>")`. It fails, or renames an unrelated root entry that happens to be named `musicold`, moving it to `/`.
  Fix sketch: a single `joinPath(dir, name)` helper used everywhere (the file has four hand-rolled variants, including `Folder + (Folder == "/" ? "" : "/") + …`).
  Confidence: high

[MEDIUM] [leak] src/core/serial_commands/ir_commands.cpp:24-33 — `IrRead` leaked on timeout
  Evidence: `i = new IrRead(true); ... String r = i->loop_headless(10); if (r.length() == 0) return false; serialDevice->println(r); delete i;`
  Failure scenario: each `ir rx` that times out leaks an `IrRead` and whatever its destructor would release; repeated polling from a script exhausts the heap.
  Fix sketch: stack object or `std::unique_ptr<IrRead>`.
  Confidence: high

[MEDIUM] [correctness] src/core/settings.cpp:1973-1987 — App Store bytecode is fetched over plain HTTP, unverified, and "installed" whatever arrives
  Evidence: `http.begin("http://appstore.bruce.computer/service/appstorebin/"); ... file.print(http.getString()); ... displaySuccess("App Store installed", true);`
  Failure scenario: an on-path attacker (rogue AP, a normal environment for this device) substitutes `App Store.bin`, which the JS interpreter later executes with full device API access. An empty or truncated body is also reported as success, and the whole body is buffered in one heap `String`.
  Fix sketch: HTTPS with a pinned CA, or a signed payload with an embedded public key; stream to a temp file, check length and hash, then rename.
  Confidence: high

[LOW] [correctness] src/core/sd_functions.cpp:474-497 with :416 — `md5File`/`crc32File` return the hash of an empty string for files over `SAFE_STACK_BUFFER_SIZE`
  Evidence: `String txt = readSmallFile(fs, filepath); MD5Builder md5; md5.begin(); md5.add(txt);`; `readSmallFile`: `if (fileSize > SAFE_STACK_BUFFER_SIZE || ...) { displayError("File is too big", true); return ""; }`
  Failure scenario: `md5 /firmware.bin` prints `d41d8cd98f00b204e9800998ecf8427e` and returns success, so a host script verifying a YModem upload gets a wrong answer. `md5.add(String)` likely also stops at the first NUL for binary files (not verified).
  Fix sketch: stream the file in 512-byte chunks (`md5.addStream`, incremental CRC); return an error for unreadable files.
  Confidence: high for the size case; low for the NUL case

[LOW] [correctness] src/core/wifi/wifi_common.cpp:300, 394, 144 — WiFi connect paths have drifted apart; the task returns without deleting itself
  Evidence: `void wifiConnectTask(void *pvParameters) { if (WiFi.isConnected()) return;`; `wifiConnecttoKnownNet`: `if (password != "") { ... _connectToWifiNetwork(ssid, password); }` versus the task's `knownOpenNet` handling; `_setupAP`: `WiFi.softAP(...); ... wifiConnected = true; return true;`
  Failure scenario: returning from a FreeRTOS task function aborts if WiFi is already up when the startup task runs. `wifi on` and the menu path never join saved open networks (fixed only in the task copy). An AP password under 8 characters makes `softAP` fail while the UI reports the AP running. `wifiTransitioning`/`timezoneTaskHandle` are unsynchronized cross-task flags, and the task calls `drawStatusBar()` off the UI task.
  Fix sketch: one `connectKnownNetwork(ui)` used by all three callers; `vTaskDelete(NULL)` on every exit; check the `softAP` return; atomics for the flags.
  Confidence: high

[LOW] [buffer] src/core/serial_commands/storage_commands.cpp:551-554 — YModem block-0 parse assumes NUL terminators inside the 128-byte heap block
  Evidence: `char *filename = (char *)blockBuffer; char *sizeStr = filename + strlen(filename) + 1; if (strlen(sizeStr) > 0) { expectedFileSize = atol(sizeStr); }`
  Failure scenario: a header block with a valid CRC and no NUL makes `strlen` walk past the malloc'd 128 bytes and `sizeStr` point outside it; the result is a heap over-read and a garbage expected size.
  Fix sketch: `memchr` within 128 bytes for both fields; bail with NAK if absent.
  Confidence: high

[LOW] [correctness] src/core/massStorage.cpp:10-16, 87-106 — raw-sector writes are gated on filesystem free space; the global `USB` object is destroyed by hand; the card stays mounted while exposed
  Evidence: `uint64_t freeSpace = SD.totalBytes() - SD.usedBytes(); if (bufsize > freeSpace) { return -1; }`; `uint8_t blkBuffer[secSize]; memcpy(blkBuffer, buffer + secSize * x, secSize);`; `USB.~ESPUSB(); USB.enableDFU();`
  Failure scenario: on a full card the host cannot delete anything, because FAT/directory sector writes are rejected. The FatFS mount stays live, so any firmware-side SD write during the session (`saveFile()` → `copyToFs(..., SD)`, WebUI) corrupts the filesystem the host is editing. The destructor then calls a method on an explicitly destroyed global. `status`/`shouldStop` are plain statics written from the USB task.
  Fix sketch: drop the free-space test and the VLA copy; block or unmount firmware SD access for the session; replace the destructor hack with supported teardown; atomics for the flags.
  Confidence: high on the code; medium on impact

**Smaller confirmed items, not ranked**
- wg.cpp:40, 113-147: `wg_setup` calls `wg.begin` with empty keys when `wg.conf` is missing, ignores its result, always prints "Connected", and logs the private key to Serial (`Serial.println("Private Key: " + line)`).
- wifi_commands.cpp:61: `String("Starting Web UI ") + !noAp ? "AP" : "STA"` always prints "AP" (precedence).
- storage_commands.cpp:747: `storage copy a b` writes `/b/<basename a>`, not `/b`.
- config.cpp:463-481: config save truncates in place (power loss means defaults, and the next save wipes stored WiFi credentials); passwords and session tokens are plaintext and mirrored to SD.
- settings_commands.cpp:62: `settings priColor` is shown in hex but parsed as decimal.

**Cross-cutting patterns**
- Four execution contexts (main loop, `serialcmds` task, async_tcp callbacks, WiFi/ESP-NOW/USB callbacks) share `bruceConfig`, `options`, `fileToCopy`, `uploadFolder`, the `*Press` flags and SD/LittleFS with no lock or ownership rule. One "post work to the main loop" queue plus a storage mutex would retire most of the race findings.
- Raw owning pointers with early returns (`_readFileFromSerial`, `IrRead`, `readBigFile`, the copy buffer in `copyToFs`) leak or null-deref; RAII (`unique_ptr` with a `free` deleter, or stack objects) costs nothing on this toolchain.
- Untrusted numerics are parsed four different ways (`toInt`, `atoi`, `std::stoul` which aborts, `sscanf`) with no range checks; one checked `parseInt`/`parseHex` returning `bool` or `std::optional` should serve the CLI, web and config parsers.
- Path and file logic is copy-pasted: path joining (four variants in `loopSD`), three copy loops, two unique-filename generators (`createNewFile`, `FileSharing::createFilename`), two directory listers (`listFiles`, `listCallback`), and the trim/prefix/`getFsStorage`/`exists` preamble in about 12 storage callbacks. The copies have already diverged into bugs (the rename path and the `&to == &LittleFS` check).
- `FS` is passed by value in most helper signatures (`deleteFromSd(FS fs…)`, `copyToFs(FS from, FS to…)`, `createDirRecursive(…, FS fs)`), which defeats identity checks; take `FS&` consistently.
- Failures are reported as UI side effects (`displayError`) from core helpers, or swallowed (`wg.begin`, `softAP`, `file.read`, `deserializeJson` paths); core functions should return a status and leave display to the caller.

**Provenance and coverage**
Every finding above is in upstream Bruce code; per `git log --author`, the fork touched only settings.cpp, config.cpp/.h, wifi_common.cpp and globals.h within this scope.
- Read fully: wifi/webInterface.cpp, wifi_common.cpp, wg.cpp, wifi_mac.cpp; connect/*.cpp and esp_connection.h; serialcmds.cpp; serial_commands/{cli, helpers, storage, util, settings, wifi, crypto, interpreter, gpio}_commands.cpp; sd_functions.cpp; passwords.cpp; mifare_keys_manager.cpp; massStorage.cpp; utils.cpp; type_convertion.cpp; net_utils.cpp; USBSerial.h; include/SerialDevice.h; include/tftLogger.h.
- Skimmed or partial: config.cpp (load/save, sessions, setters), configPins.cpp (save path, setters), ir/rf/rfid_commands.cpp, settings.cpp (grep plus the App Store block).
- Not reached: led/sound/screen/power/badusb/wire_commands.cpp beyond a grep; config.h, configPins.h, settings.h and the other headers; include/globals.h, precompiler_flags.h, interface.h, MenuItemInterface.h, webFiles.h.
