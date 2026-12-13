# Audit 2: sdr, wifite, dual_band, wifi_spectrum, wifi_recover, evil_portal, ethernet, BruceWifite

Scope read in full: `src/modules/wifi/{sdr.cpp, wifite.cpp, dual_band_analyzer.cpp, wifi_spectrum.cpp/.h, wifi_recover.cpp}`,
`src/modules/wifi/evil_portal.cpp/.h`, `src/modules/ethernet/{ARPScanner, ARPSpoofer, ARPoisoner, DHCPStarvation, MACFlooding}.cpp + headers`,
`lib/BruceWifite/src/{core.c, radio.c, link.c, platform.cpp, bruce_wifite.h, core.h, link.h}`.
Skimmed: `responder.cpp` (prior reviewer filed its SMB2/NTLM bugs; not re-audited), `esp_wps_adapted.c`/`pixie.c` (vendored), `ESPNetifEthernetClient.cpp`/`EthernetHelper.cpp`/`HostInfo.cpp` (no packet parsing / no owning-pointer patterns found).
Did NOT re-file prior reviewer's wifi_recover:207 SSID over-read (their finding #6) — confirmed and not duplicated.

Provenance: `evil_portal` + all `ethernet/*` are upstream Bruce (R3Ck/Pirata/Andrea Canale/andreock, 2025, some fork touch-ups 2026). `sdr.cpp` + `wifite.cpp` UI are fork (pr3y). `wifi_recover.cpp` is fork (Mr.shadow). `lib/BruceWifite/{core.c,radio.c,...}` is the vendored MIT/GPL WIFITE library — reviewed closely and found clean on buffer bounds (see note at end).

Findings: 2 high, 5 medium, 3 low.

---

## Findings

### 1. [HIGH] [race] src/modules/ethernet/ARPScanner.cpp:130 vs 142/148/163 — TCPIP core lock leaked on every setup error return → whole lwIP stack deadlocks
Evidence:
```
void ARPScanner::setup() {
    LOCK_TCPIP_CORE();                                   // :130
    ...
    if (esp_netif_get_ip_info(...) != ESP_OK) { ...; return; }   // :139-142  no UNLOCK
    if (ip_info.ip.addr == 0 || ip_info.netmask.addr == 0) { ...displayError...; return; } // :144-148 no UNLOCK
    ...
    if (net_iface == nullptr || net_iface->linkoutput == nullptr || net_iface->hwaddr_len != 6) { ...; return; } // :159-163 no UNLOCK
    ...
    UNLOCK_TCPIP_CORE();                                 // :206 (only the success path)
```
Failure scenario: user opens the Ethernet ARP scanner while the interface has no DHCP lease (`ip_info.ip.addr == 0`) — a routine state. `setup()` returns at :148 still holding the lwIP core mutex. The next lwIP/socket operation anywhere in the firmware (WiFi, web UI, any TCP) blocks forever on `LOCK_TCPIP_CORE()`; networking is dead until reboot.
Fix sketch: single exit via `goto unlock;`, or RAII guard that unlocks in its destructor, covering all three early returns.
Confidence: high on the missing unlocks; medium on severity — real only when `CONFIG_LWIP_TCPIP_CORE_LOCKING` is set (the macro is present in the framework; Arduino-ESP32 commonly enables it). Upstream (lock added by Pirata 2025-12-22).

### 2. [HIGH] [race] src/modules/wifi/evil_portal.cpp:674-741 — credentials captured in the AsyncTCP callback mutate String/int members the main loop reads and rewrites, with no lock
Evidence: `credsController()` (runs on the AsyncTCP server task) does `lastCred = ""`, `lastCred += ...` (:679,711), `capturedCredentialsHtml = htmlResponse + capturedCredentialsHtml` (:739), `totalCapturedCredentials++` (:740), plus `saveToCSV()` SD open/write/close (:818-842). Concurrently the main task in `loop()`/`drawScreen()` reads those and `printLastCapturedCredential()` MUTATES the same String: `lastCred.remove(0, newlineIndex + 1)` and `lastCred = ""` (:477-482).
Failure scenario: a victim POSTs credentials while the portal screen is repainting. `lastCred` (Arduino `String`) is grown on the TCP task while `printLastCapturedCredential` reallocs/frees its buffer on the main task → concurrent heap mutation → use-after-free / heap corruption / crash. `capturedCredentialsHtml` prepend races the `creds_GET()` reader likewise. The SD write also blocks the TCP task and is unserialised with other SD users.
Fix sketch: push captured fields through a FreeRTOS queue to the main task and do all String/SD work there; or guard every access with a mutex. At minimum snapshot under a critical section.
Confidence: high. Upstream.

### 3. [HIGH] [correctness] src/modules/ethernet/ARPSpoofer.cpp:173-178 and ARPoisoner.cpp:156-161 — pbuf read after pbuf_free (use-after-free)
Evidence (ARPSpoofer):
```
netif->linkoutput(netif, p);
pbuf_free(p);                                             // :173
...
if (pcapFile) { pcapFile.write((const uint8_t *)p->payload, p->tot_len); }  // :178 reads freed pbuf
```
ARPoisoner.cpp:156/161 is byte-for-byte the same pattern.
Failure scenario: every spoof packet (sent twice per 2 s) frees `p`, then dereferences `p->payload`/`p->tot_len` to append to the PCAP. The pbuf memory is back on the lwIP pool and may already be reused by the network stack → the PCAP records garbage, or a reallocated pbuf is read, or a crash. With MITM/pcap enabled this fires continuously.
Fix sketch: write to the PCAP before `pbuf_free(p)`; capture `p->payload`/`p->tot_len` into locals first if order matters.
Confidence: high. Upstream (Andrea Canale).

### 4. [MEDIUM] [correctness] src/modules/ethernet/DHCPStarvation.cpp:36-57 & MACFlooding.cpp:37-58 — constructor runs loop() even when setup() bailed, dereferencing an uninitialised/NULL pbuf
Evidence: members `struct pbuf *p;` / `netif;` are never initialised (DHCPStarvation.h:27-28; same in MACFlooding.h). `setup()` returns early on `netif == NULL` (DHCP :140-144) *before assigning `p`*, or sets `p = NULL` on alloc failure (:146-151). The constructor ignores the result and calls `loop()` unconditionally, which calls `send_DHCP_packet()` → `uint8_t *ethernet_frame = (uint8_t *)p->payload;` (:169) on an uninitialised/NULL pointer. `~DHCPStarvation()` then does `pbuf_free(p)` on the same garbage pointer (:42). MACFlooding is identical (:43,137-151,163-169).
Failure scenario: launched when no lwIP netif is present (or under heap pressure so `pbuf_alloc` fails) → NULL/wild-pointer dereference in `send_*` and a wild `pbuf_free` in the destructor → crash.
Fix sketch: have `setup()` return bool, initialise `p=nullptr`/`netif=nullptr` in the class, and guard `loop()`/the destructor on `p != nullptr`.
Confidence: high on the code; medium on trigger frequency (netif_list usually non-NULL when WiFi is up). Upstream.

### 5. [MEDIUM] [leak] src/modules/wifi/evil_portal.cpp:37 — AsyncResponseStream allocated on every captive request and never sent
Evidence: `CaptiveRequestHandler::handleRequest` opens `AsyncResponseStream *response = request->beginResponseStream("text/html");` (:37) but every branch then calls `portalController`/`credsController`/`request->send(200,...)` with a *different* response and never passes `response` to `request->send(response)`.
Failure scenario: `beginResponseStream` heap-allocates a response object the request does not own until `send()`. On a small-heap ESP32 serving a captive portal, each page hit (and OS captive-probe spam does many) leaks one stream object → heap exhaustion over a session.
Fix sketch: delete the unused `beginResponseStream` line; build the response only in the branch that sends it.
Confidence: medium (depends on the ESPAsyncWebServer build's ownership semantics; most versions leak an unsent stream). Upstream.

### 6. [MEDIUM] [leak] src/modules/wifi/evil_portal.cpp:266, 275 + ~EvilPortal (evil_portal.cpp:34) — CaptiveRequestHandler is new'd but never deleted
Evidence: `_captiveHandler = new CaptiveRequestHandler(this)` (:266) is allocated in `setupRoutes()`, which is called from `beginAP()` and again from every `restartWiFi()`. `restartWiFi()` does `_captiveHandler = nullptr;` (:275) without `delete`, then `setupRoutes()` news another. `~EvilPortal() {}` is empty, so the final handler also leaks, along with the web/DNS servers in background mode.
Failure scenario: each "set SSID" (`_pendingWifiRestart` → `restartWiFi`) leaks one handler; destroying a background-mode portal leaks the handler, and the web server keeps the stale handler registered.
Fix sketch: `delete _captiveHandler;` before reassigning and in the destructor; or hold it in a `std::unique_ptr` and let the server own it.
Confidence: medium (AsyncWebServer may or may not delete handlers in `end()`; the `=nullptr` without `delete` is unambiguously a leak). Fork/upstream mix (Ninja-jr 2026 touched :275).

### 7. [MEDIUM] [design] src/modules/wifi/evil_portal.cpp:849-867 (via credsController :716) — verifyCreds() blocks the AsyncTCP task ~6 s and reconfigures the radio from inside a server callback
Evidence: in verifyPwd mode, `credsController` (AsyncTCP task) calls `verifyCreds()` which does `WiFi.begin(Ssid, Password)` then a `while(!WiFi.isConnected()){ if(i>12) break; vTaskDelay(500); i++; }` loop (:855-860) — up to 6 s — then `WiFi.disconnect`. 
Failure scenario: the async server/callback task is documented to never block (link.h:10-11 states the same rule for driver callbacks). Blocking it 6 s stalls all other HTTP/DNS handling and the TCP stack, and `WiFi.begin` reconfigures the shared STA interface from the callback while the main loop also drives WiFi — connection-state races and watchdog risk.
Fix sketch: set a flag in the callback and perform the join/verify on the main task (the code already has `verifyPass`/`_pendingWifiRestart` style deferral for other actions).
Confidence: medium-high. Upstream.

### 8. [LOW] [correctness] src/modules/ethernet/DHCPStarvation.cpp:159 — 252-byte memcpy from the 8-byte `udp_payload` member relies on struct member adjacency
Evidence: `memcpy(ethernet_frame + ETH_HDRLEN + IP_HLEN, &udp_payload, DHCP_HDRLEN + UDP_HLEN);` copies 244+8=252 bytes starting at `udp_payload` (a `udp_hdr`, 8 bytes). It "works" only because `dhcp_payload` immediately follows in memory with no padding; reading one member's bytes past its end to reach the next is UB and breaks if the compiler inserts padding. Line 162 then redundantly re-copies 8 bytes of `dhcp_payload`.
Failure scenario: a toolchain/layout change inserts padding between `udp_payload` and `dhcp_payload` → the emitted DHCP discover carries padding bytes / malformed payload (functional bug in the outgoing attack packet, not a device-input safety issue).
Fix sketch: copy `&udp_payload` (8) and `&dhcp_payload` (244) in two correctly-sized memcpys.
Confidence: medium. Upstream.

### 9. [LOW] [correctness] src/modules/wifi/sdr.cpp:184-191 — sdrBankHeapInit marks the region in-heap even when the fence allocation fails
Evidence:
```
if (heap_caps_add_region(...) != ESP_OK) return;
s_region_in_heap = true;
s_fence = (uint8_t *)heap_caps_malloc(J_BANK_LEN, MALLOC_CAP_8BIT);  // may return NULL
```
If the fence malloc fails, `s_region_in_heap==true && s_fence==nullptr`, and `sdr_init_radio` (:374) then refuses with "IQ Record needs reboot" even though no radio ever took the bank — a permanent false-negative for the session, and the 64 KiB bank is now in the heap unfenced (other allocations may land in it, which is exactly what the fence exists to prevent).
Failure scenario: transient heap fragmentation at first IQ-record entry bricks the feature until reboot and defeats the fence invariant.
Fix sketch: on fence-alloc failure, remove the region again / leave `s_region_in_heap=false`, and retry later.
Confidence: medium. Fork.

### 10. [LOW] [correctness] src/modules/ethernet/ARPScanner.cpp:91, 218 — unbounded busy-wait on a non-volatile global `wait_ping`
Evidence: `bool wait_ping = true;` (:91, plain global, not volatile/atomic) is cleared in `ping_cb`/`ping_cb_fail` (esp_ping task) and spun on with `while (wait_ping) { delay(1); }` (:218) on the main task, with no timeout.
Failure scenario: if the ping session starts but no success/timeout/end callback fires, the UI hangs forever. The non-volatile/non-atomic cross-task flag may also be cached in a register (works today only because `delay()` is a function call barrier).
Fix sketch: make it `volatile`/atomic and add a wall-clock timeout to the wait.
Confidence: low-medium. Upstream.

---

## Cross-cutting patterns
- Error/early-exit paths that don't release what they acquired: TCPIP core lock (ARPScanner #1), pbuf read-after-free (#3), constructors that run the work loop regardless of a failed `setup()` (#4), and heap handlers/streams never freed in evil_portal (#5,#6). Exit-path cleanup is the weakest area across ethernet + evil_portal.
- Async/promiscuous callback code sharing mutable state with the main/UI task without a queue or lock (#2) and blocking inside callbacks (#7) — same class the prior reviewer flagged in sniffer/karma/deauther; evil_portal is the HTTP-side instance.
- Raw owning pointers where RAII fits: `new CaptiveRequestHandler` (#6), bare `pbuf*`/`File` members, `malloc`/`free` of pcap buffers. A lock/alloc guard (`std::scoped_lock`, `unique_ptr`, a pbuf RAII holder) would eliminate #1, #3, #6 structurally.
- Struct-layout-dependent memcpy sizes (#8) and the ARP modules' duplicated frame-build + send + pcap-write + free logic (ARPSpoofer == ARPoisoner, DHCP == MAC setup) — one shared helper would have fixed #3/#4 in one place.
- Positive: the vendored `lib/BruceWifite/{core.c,radio.c}` WIFITE engine is markedly more careful than the surrounding fork code — every wire parser (`wf_scan_beacon`, `wf_eapol`, `wf_eap`, `wf_reassemble`, `wf_m2..m7`, `decrypt`) bounds length before indexing, uses a refcount+critical-section gate for the promiscuous callback's job lifetime, and constant-time compares; no buffer finding there. `sdr.cpp`, `dual_band_analyzer.cpp`, `wifi_spectrum.*` and `wifite.cpp` (UI) are also bounds-clean and single-task.

Coverage: read fully — sdr.cpp, wifite.cpp, dual_band_analyzer.cpp, wifi_spectrum.*, wifi_recover.cpp, evil_portal.cpp/.h, ARPScanner/ARPSpoofer/ARPoisoner/DHCPStarvation/MACFlooding .cpp + headers, BruceWifite core.c/radio.c/link.c/platform.cpp/headers. Skimmed — responder.cpp (prior reviewer), esp_wps_adapted.c + pixie.c (vendored), ESPNetifEthernetClient/EthernetHelper/HostInfo.cpp. Not reached — none in scope.
