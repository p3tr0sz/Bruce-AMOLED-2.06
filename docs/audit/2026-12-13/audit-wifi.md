# Audit: src/modules/wifi, ethernet, pwnagotchi, lib/BruceWifite (read-only)

Context: Arduino-ESP32 + FreeRTOS, small heap. The promiscuous RX callback runs in the WiFi task, so "callback" below means concurrent with the UI/main task. I did not find explicit `-std=` or exception flags in platformio.ini with my grep (not verified further).

Provenance: I did NOT run `git blame` per finding. channel_analyzer/jam_detect/wifi_spectrum look fork-authored (new watch features); responder, karma, deauther, pwngrid, wifi_recover, netcut are most likely upstream Bruce code, but this is unverified.

11 findings: 3 high, 4 medium, 4 low.

---

## Findings

### 1. [HIGH] [race] src/modules/wifi/sniffer.cpp:687-756 vs 1150-1175 — promiscuous callback mutates global std::map/std::set without the lock the prune path uses

Evidence (callback side, reached from `sniffer()` -> `analyzeFrame()` at :1064):
- `registeredBeacons.insert(beacon);` (:687)
- `BeaconFrame &frame = beaconRawCache[apKey];` (:696)
- `beaconSsidCache[info.apKey] = ssid;` (:708)
- `beaconLastSeen[info.apKey] = (uint32_t)millis();` (:756)

Evidence (prune side, `cleanupStaleBeacons()`):
- `if (!lockHandshakeState(pdMS_TO_TICKS(200))) return;` (:1153)
- `it = registeredBeacons.erase(it);` (:1167)
- `beaconSsidCache.erase(key); beaconLastSeen.erase(key); beaconRawCache.erase(key);` (:1173-1175)

The callback path never takes `handshakeMutex`, so the lock gives no mutual exclusion against it. Also `commitHandshakeCapture` (writer task) reads `beaconRawCache.find(apKey)` (:376) while the callback inserts.

Failure scenario: Brucegotchi calls `sniffer_prune_stale_beacons()` from its main task while beacons arrive. A tree insert in the WiFi task interleaves with erase/iteration in the main task -> red-black tree corruption -> crash or wild pointer. Needs only normal dense-RF traffic.

Fix sketch: take `handshakeMutex` around every access to these four containers in `analyzeFrame`/`resolveSsidForFrame`/`registerBeacon`/`cacheBeaconFrame`, or move beacon bookkeeping into the existing writer task (the frame is already queued there).

Confidence: high for the missing lock; medium that the prune caller is a different task than the callback (taken from the comment at :600-603 and :1151, Brucegotchi call site not opened).

### 2. [HIGH] [race] src/modules/wifi/karma_attack.cpp:2291-2293, 2223-2257 — SD write and std::vector mutation inside the promiscuous callback, racing the main karma loop

Evidence (in `probe_sniffer`, registered at :2682 via `esp_wifi_set_promiscuous_rx_cb(probe_sniffer)`):
```
handshakeBuffer.push_back(hs);
if (handshakeBuffer.size() > 20) handshakeBuffer.erase(handshakeBuffer.begin());
if (hs.complete) saveHandshakeToFile(hs);
```
`saveHandshakeToFile`: `File file = fs->open(filename, FILE_APPEND); ... file.write(hs.eapolFrame, hs.frameLen); file.close();`
Main task: `handshakeBuffer.size()` (:2459, :2787, :3283), `handshakeBuffer.clear()` (:2371 in `clearProbes()`, :2601).
The same callback also does `String` construction (`extractMAC`, `extractSSID`, `mac + ":" + String(fingerprint)`), `malloc` (:2323) and writes the `probeBuffer` ring (:2331-2333) that the main task reads.

Failure scenario: an EAPOL frame arrives while the user triggers `clearProbes()` -> concurrent `clear()` vs `push_back`/`erase` on the vector -> heap corruption / use-after-free. Separately, the SD open/write/close blocks the WiFi task and is not serialized with other SD users.

Fix sketch: the module already has `karmaQueue` for probe events; send handshake frames through a queue too and do the vector update and file write in the consumer task.

Confidence: high that the code runs in the callback; medium on the exact interleaving (where `clearProbes()` is called from during an active capture was not traced).

### 3. [HIGH] [race] src/modules/wifi/deauther.cpp:1059-1077 vs 1131 — `detectedClients` vector grown in the callback while the scan loop reads it

Evidence (callback): `for (auto &c : detectedClients) { ... stringToMAC(c.mac.c_str(), existingMAC); ...}`, `String vendor = getVendorFromMAC(MAC(eth.addr));`, `Host client(&ip, &eth, "", vendor, rssi); detectedClients.push_back(client);`
Evidence (main loop, promiscuous still on): `padprintln("Clients found: " + String(detectedClients.size()));`

Failure scenario: `push_back` reallocates in the WiFi task while the UI task reads the vector; formally a data race. Practical impact is limited because the main task only reads `size()` during the scan (the full iteration at :1149 happens after promiscuous is disabled), so the main risk is the per-frame heap/String work and vendor lookup inside the callback (possibly file-backed; `getVendorFromMAC` not opened). If I am ranking strictly by crash likelihood this is the weakest of the three highs; a reviewer could reasonably call it medium.

Fix sketch: push a 6-byte MAC + rssi through a FreeRTOS queue; build `Host`/vendor and mutate the vector only in the UI task.

Confidence: high on the code, medium on severity.

### 4. [MEDIUM] [race] src/modules/pwnagotchi/pwngrid.cpp:230-288 — String building, JSON parsing and shared container mutation in the callback

Evidence: `registeredBeacons.insert(Beacon);` (:255); `for (int i = 38; i < len; i++) { if (isAscii(...)) { essid += (char)snifferPacket->payload[i]; } }`; `deserializeJson(sniffed_json, essid);`; `add_new_peer(sniffed_json, snifferPacket->rx_ctrl.rssi);`. `add_new_peer` works on `pwngrid_peers`, which is also iterated at :177 and :191 (`for (auto peer_list : pwngrid_peers)`).

Failure scenario: UI code iterating `pwngrid_peers` while the callback adds a peer -> iterator invalidation / crash. `registeredBeacons` is the same set as finding 1.

Fix sketch: queue the raw advertisement to the UI task and parse there.

Confidence: medium. I did not open `add_new_peer`'s body past :58 or confirm which task runs the iterations at :177/:191.

### 5. [MEDIUM] [buffer] src/modules/wifi/responder.cpp:843, 916-921 — SMB2 Negotiate response sends 133 bytes from a 128-byte stack buffer

Evidence: `uint8_t resp[128];` ... `uint32_t smb2Len = 64 + 65;` ... `smbState.client.write(resp, 4 + smb2Len);`. The highest index explicitly written is `resp[4 + 123]` (127).

Failure scenario: any client that sends an SMB2 NEGOTIATE gets 5 bytes of adjacent stack (`resp[128..132]`) transmitted; out-of-bounds read, UB.

Fix sketch: size the buffer from the message length (`uint8_t resp[4 + 64 + 65] = {0}`) and fill the whole 65-byte body.

Confidence: high.

### 6. [MEDIUM] [buffer] src/modules/wifi/wifi_recover.cpp:168-169, 207, 104-119 — beacon SSID parser bounded by `incl_len` while the buffer is `read_sz`

Evidence: `size_t read_sz = (incl_len > MAX_PKT_READ) ? MAX_PKT_READ : incl_len; uint8_t *pkt = (uint8_t *)malloc(read_sz);` then `String ssid = extract_ssid_from_beacon(pkt, incl_len);`. Inside: `while (offset + 1 < len) { uint8_t tag_num = frame[offset]; uint8_t tag_len = frame[offset + 1]; ...`. `MAX_PKT_READ` is 8192; `incl_len` is accepted up to 256*1024.

Failure scenario: a pcap on SD with a beacon record whose `incl_len` is between 8193 and 262144 and no SSID tag in the first 8 KiB: the IE walk continues past the 8192-byte allocation -> heap over-read, possible crash.

Fix sketch: pass `read_sz` (the EAPOL path at :243 already checks against `read_sz`).

Confidence: high.

### 7. [MEDIUM] [buffer] src/modules/wifi/responder.cpp:233-256 (called from :1014) — NTLM Type 3 fields read without bounds; overflowable guard in `readUTF16`

Evidence: `uint16_t ntRespLen = le16(ntlm + 20); ... uint32_t wsOffset = le32(ntlm + 48);` with the only prior check being `ntlmIndex + 8 < smbLength` (:935). Then `if (base + offset + len > smbLength) return s; // safety` followed by `s += (char)pkt[base + offset + i];` where `base`, `offset` are `uint32_t` and `offset` comes from the packet.

Failure scenario: (a) a client places `NTLMSSP` + type 3 near the end of the SMB packet -> reads up to ~43 bytes past the `malloc(smbLength)` buffer. (b) `offset = 0xFFFFFFF0`, `len = 0x20` wraps the 32-bit sum below `smbLength`, the guard passes and `pkt[base + offset + i]` indexes far outside the buffer -> crash. Reachable by any host that connects to the responder's SMB port.

Fix sketch: require `ntlmIndex + 52 <= smbLength` before reading the fields; rewrite the guard as `offset > smbLength - base || len > smbLength - base - offset`.

Confidence: medium. Lines after :259 (NT response handling) were not read; they likely repeat the pattern.

### 8. [LOW] [buffer] missing `sig_len` check before reading the 802.11 header in three callbacks

- src/modules/wifi/deauther.cpp:1049-1056: `wifi_header_t *header = (wifi_header_t *)pkt->payload; ... memcmp(header->addr3, scanTargetBSSID, 6)`
- src/modules/pwnagotchi/pwngrid.cpp:236-252: `frame[0] | (frame[1] << 8)` and `memcpy(Beacon.MAC, apAddr, 6);`; also `int len = snifferPacket->rx_ctrl.sig_len - 4;` goes negative for `sig_len < 4` (harmless here because the loop starts at 38)
- src/modules/wifi/karma_attack.cpp:2273: `uint8_t frameSubType = (frame[0] & 0xF0) >> 4;` before the length check in `isProbeRequestWithSSID`; `extractMAC(pkt)` at :2276 reads `frame[10..15]` unguarded

Failure scenario: a runt frame shorter than 24 bytes causes a small over-read of the driver's RX buffer (stale bytes used as addresses; crash unlikely).

Fix sketch: `if (pkt->rx_ctrl.sig_len < 24) return;` at the top of each, as `analyzeFrame` in sniffer.cpp already does.

Confidence: medium (whether the driver ever delivers such short frames is unverified).

### 9. [LOW] [correctness] src/modules/wifi/karma_attack.cpp:2246-2256 — handshake file has pcap record headers but no pcap global header

Evidence: after `fs->open(filename, FILE_APPEND)` the function writes only `ts_sec`, `ts_usec`, `len`, `len` and the frame. No magic/version/linktype is written anywhere in the function.

Failure scenario: `HS_<mac>_UNKNOWN.pcap` produced by Karma is not a valid pcap and will be rejected by Wireshark/hcxtools.

Fix sketch: when `file.size() == 0`, write the global header (reuse the sniffer's `writeHeader`).

Confidence: medium-high (I did not check whether another function pre-creates the file with a header).

### 10. [LOW] [buffer] src/modules/wifi/karma_attack.cpp:966-969 — `extractRSNInfo` reads `frame[pos + 4]` with only `tagLen >= 2` guaranteed

Evidence: `if (tag == 0x30 && tagLen >= 2) { if (pos + 2 + tagLen <= len) { rsn.version = (frame[pos + 2] << 8) | frame[pos + 3]; uint8_t groupCipher = frame[pos + 4];` — and `frame[pos + 8]` only requires `tagLen > 6`, `frame[pos + 12]` only `tagLen > 12` (these two are in range).

Failure scenario: an RSN IE with `tagLen == 2` as the last IE (`pos + 4 == len`) -> one-byte read past the frame.

Fix sketch: require `tagLen >= 3` before reading `frame[pos + 4]`.

Confidence: high (impact minimal).

### 11. [LOW] [leak] src/modules/wifi/sniffer.cpp:83, 89, 134 — `registeredBeacons`, `beaconSsidCache`, `beaconLastSeen` have no size cap

Evidence: only `beaconRawCache` is limited (`beaconRawCache.size() >= MAX_BEACON_CACHE` at :692). The others are inserted per unique BSSID in the callback; removal happens only in `cleanupStaleBeacons()`.

Failure scenario: a long capture while moving through many APs (or under a beacon flood with random BSSIDs) in a mode that does not call the prune -> one map node + String per BSSID until the heap is exhausted.

Fix sketch: cap these like `beaconRawCache`, or prune from the writer task in all modes.

Confidence: low-medium. The comment at :1151 says the prune also runs from the "writer loop"; I did not find/verify that call site, so the growth may already be bounded in normal sniffer mode. A beacon flood within the timeout window is unbounded either way.

---

## Checked and found OK (no finding)

- sniffer.cpp `isItEAPOL`, `classifyEapolMessage`, `m1HasPmkid`, `extractSsid`, `cacheBeaconFrame`, EAPOL `memcpy` into `buf.mN.data`: all bounded by `sig_len` / `EAPOL_BUF_SIZE` / `BEACON_BUF_SIZE`.
- responder.cpp NBNS and LLMNR parsing (:623-760): lengths checked before each copy. `smbLength - 7` loop (:929) cannot underflow because the branch requires `smbLength >= 64`.
- wifi_recover.cpp EAPOL path: copy into `hs.eapol[256]` is clamped and within `read_sz`.
- channel_analyzer.cpp / jam_detect.cpp: callbacks only bump volatile counters; arrays indexed by channel 1-11 are sized `CH_MAX = 12`. (Counters are non-atomic `volatile`, a benign lost-update at worst.)
- karma `extractSSID`: `len <= 32` enforced before the VLA copy.

## Cross-cutting patterns

- Too much work in the promiscuous callback: Strings, std containers, malloc, JSON parsing and SD writes in the WiFi task (karma, deauther, pwngrid, and the beacon bookkeeping in sniffer). sniffer.cpp already has the right shape (copy frame -> queue -> writer task); the others should reuse it rather than each inventing their own.
- Duplicated 802.11 parsing: EAPOL detection/classification exists nearly verbatim in sniffer.cpp (:221-279) and karma_attack.cpp (:989-1020); the SSID IE walk exists in sniffer.cpp, karma_attack.cpp and wifi_recover.cpp. One shared bounds-checked frame-view helper (pointer + length, `addr1/2/3()`, IE iterator) would remove findings 6, 8 and 10 as a class.
- Parsers bound against a wire- or file-supplied length rather than the allocation size (findings 6, 7). A small owning buffer type that carries its size would make that mistake hard to write.
- Hand-computed offsets into fixed stack buffers for response building (responder SMB/NBNS/LLMNR, karma beacon/probe builders); finding 5 is the direct result. Derive buffer sizes from the message length.
- `sniffer()` calls `xQueueSendFromISR`/`portYIELD_FROM_ISR` although the callback runs in task context; works in practice but should be the task-context API with zero timeout.
- The promiscuous start/stop + channel-hop + Esc-handling scaffold is copy-pasted between channel_analyzer.cpp and jam_detect.cpp (`ca_start_wifi`/`jd_start_wifi`, `ca_stop_wifi`/`jd_stop_wifi` are near-identical) and could be one RAII session object.

## Coverage

- Read fully: channel_analyzer.cpp, jam_detect.cpp, wifi_spectrum.h.
- Read in part (the sections cited): sniffer.cpp (:210-830, :880-1170), responder.cpp (:60-260, :600-760, :810-1040), deauther.cpp (:1040-1190), karma_attack.cpp (:900-1020, :2223-2385), pwngrid.cpp (:228-297), wifi_recover.cpp (:104-284), netcut.cpp (:50-170).
- Grep-level only: wifi_atks.cpp, evil_portal.cpp, ethernet/ARPScanner.cpp, ethernet/DHCPStarvation.cpp, rest of karma_attack.cpp / deauther.cpp / responder.cpp.
- Not reached: sdr.cpp, wifite.cpp, dual_band_analyzer.cpp, wifi_spectrum.cpp, clients.cpp, ap_info.cpp, socks4_proxy.cpp, tcp_utils.cpp, scan_hosts.h, pwnagotchi/{pwnagotchi,spam,ui,mood}.cpp, ethernet/{ARPSpoofer,ARPoisoner,MACFlooding,HostInfo,EthernetHelper,ESPNetifEthernetClient}.cpp, all of lib/BruceWifite/**. Exit-path/leak review (category 4) and the evil portal's DNS/HTTP handling were therefore largely not audited.
