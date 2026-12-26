# Garage Wi-Fi: log download and firmware updates (spec)

**Status: approved by James on 2026-12-15, all recommendations taken (W1-W3 and the defaults listed at the end).** All five steps (garage session and log download, signed firmware updates for Node A, ignition sense and the latched supply, the dash switch, updates for Node B and Node E) are built; see [As built (step 1)](#as-built-step-1), [As built (step 2)](#as-built-step-2), [As built (step 3)](#as-built-step-3) [CAN changes](#can-changes) for step 4 and [As built (step 5)](#as-built-step-5). The build order is below.

Two features, both for the garage only:

1. **Log download:** fetch Node A's SD card logs (the full-bus black box, see [architecture.md](architecture.md#sd-card-logger)) to a phone or PC over Wi-Fi, without pulling the card.
2. **Over-the-air (OTA) firmware updates:** install new firmware on the nodes without a USB cable.

The system design is in [architecture.md](architecture.md); the CAN layouts are in [can_map.md](can_map.md); the coding rules are in [../CLAUDE.md](../CLAUDE.md). Node C's immobilizer is specified in [node_c.md](node_c.md).

## Safety and security rules

These hold whatever else changes:

1. **Wi-Fi is off while the car can be driven.** Every node starts with the Wi-Fi and Bluetooth radios off. Node A turns Wi-Fi on only in a *garage session*, which needs the key off and the engine stopped, judged from Node A's own inputs (see [When Wi-Fi may be on](#when-wi-fi-may-be-on)). Key on or any engine rotation ends the session at once and powers the radio down.
2. **Wi-Fi never changes how the car runs.** Nothing reachable over Wi-Fi can touch ignition, fuel or the immobilizer. The CLAUDE.md rule "nothing received over CAN may cut ignition or fuel" applies to Wi-Fi the same way.
3. **No default passwords and no credentials in the repo.** Wi-Fi will not start until its passwords have been set on the board over USB. Passwords, keys and the firmware signing key never go in the repo, the docs, the wiki, a PR, a log, the console output or on CAN.
4. **Only firmware signed with James's private key is installed,** and only on the node it was built for. A failed or unsigned upload leaves the running firmware untouched.
5. **A bad update rolls itself back.** A new image must pass the boot check and run cleanly before it is kept; otherwise the node goes back to the previous firmware on its own.
6. **Node C (immobilizer) is not updated over Wi-Fi** (recommendation, choice W2). Its radio stays off in every build.

## Threats this design covers

| Threat | Protection |
|---|---|
| Someone nearby joins the car's Wi-Fi | WPA2/WPA3 with a long per-car password; the radio is on only in a garage session that James started; at most one connected device, plus the node being updated |
| Someone on the Wi-Fi tries the web page | Web password (stored only as a salted hash), 5 wrong tries lock the page for 15 minutes |
| A tampered or wrong firmware file | Signature check against the public key built into the running firmware; node name and chip checked before anything is written |
| An old firmware with a known bug is re-installed | Version check: older builds are refused unless downgrade is allowed over USB |
| An update that crashes or fails its self-test | ESP-IDF app rollback (two app slots), confirmed only after the boot check passes and 60 s of clean running |
| Wi-Fi switched on while driving | Session needs key off and engine stopped from Node A's own inputs; key on or engine turning ends it within 100 ms |
| Location history in the logs (0x300 GPS frames) | Logs are downloaded only after the web login, over the encrypted Wi-Fi link |

**Not covered:** an attacker with physical access and a USB cable can re-flash any board, because hardware Secure Boot and flash encryption are off. That is the same today without Wi-Fi. Node C's choice C9 (flash and NVS encryption before the car) stays the plan for the immobilizer; hardware Secure Boot for the other nodes is an optional later step (see [Later options](#later-options)).

## Network: car hotspot (choice W1)

**Recommended: Node A is a Wi-Fi access point** ("car hotspot"). James's phone or PC joins the network `P914-xxxx` (last 4 hex digits of Node A's MAC) and opens `http://192.168.4.1/` (also `http://p914.local/` where the device supports mDNS).

- Works anywhere: in the garage, at a track, at a friend's house. No home router settings, and no home Wi-Fi password stored in the car.
- WPA2-PSK, with WPA3-SAE where the phone supports it (Arduino-ESP32 4.0.0 builds with WPA3 SAE enabled). Channel 6 by default, `wifi channel` on the console to change it.
- One connected phone or PC. A second place exists only for the node being updated (step 5); any other second device is disconnected.
- The phone has no internet while connected to the car; that is expected.

Alternative: Node A joins James's home Wi-Fi as a client. The page then opens from any device at home, but the home password lives in the car, the car's page is visible to every device on the home network, and it fails anywhere else. Not recommended.

## When Wi-Fi may be on

A **garage session** starts only when **all** of these are true, judged by Node A:

1. **Requested:** James asked for it, with the USB console (`wifi on`) or the dash switch, Settings > Wi-Fi (see [CAN changes](#can-changes)). The request is remembered until the next key-off for up to 10 minutes, so James can ask with the key on and then turn the key off.
2. **Key off:** Node A's ignition sense input (GPIO 47) reads off for 5 s. Node A stays powered after key-off through the latched telemetry supply (choice W3).
3. **Engine stopped:** Node A's own RPM input (GPIO 21) has seen no pulse for 5 s.
4. **Not moving:** if Node C sends a trusted GPS speed (0x301), it is under 3 km/h. CAN data is used only to *refuse* or *end* a session, never to start one.
5. **Board healthy:** the boot check passed (no failed board ever turns on its radio).

A session **ends** at once (radio off within 100 ms, any upload in progress abandoned, the running firmware untouched) when any of these happens: key on, an RPM pulse, GPS speed 3 km/h or more, `wifi off` on the console, the dash switch off, 15 minutes with no device connected, or 60 minutes in total. The latched supply then switches the telemetry nodes off.

**Bench and Wokwi:** since step 3 the key rule applies in every mode. A bare bench board reads "key off" (the ignition input has a pull-up), and Wokwi has a key switch. (Before step 3, bench mode skipped the key rule and live mode refused.)

**Why key off, not key on with the engine stopped:** PerTronix warns that leaving the ignition on with the engine not running can overheat the coil and damage the coil and the Ignitor ([PerTronix instructions, Common Questions](https://images.oreillyauto.com/parts/img/documents/ptx/12830.pdf)). A 15-60 minute session with the key on would risk exactly that. Key off also means the engine cannot run, the same argument Node C's immobilizer rule uses.

## Power during a session (choice W3)

The telemetry nodes run from switched ignition today, so with the key off they are off. Architecture already plans a hold-up supply so the logger can close its file at key-off. **Recommended:** make that a **latched telemetry supply** that feeds Node A, Node B and Node E:

- Key on switches the rail on. At key-off Node A holds it on long enough to close the log file (a few seconds), or for the garage session (at most 60 minutes), then releases it.
- The latch holds through a node reset (needed for the reboot after an update) and has its own hardware time limit of about 70 minutes, so a crashed node can never flatten the battery.
- Node A has no free GPIO, so the latch is driven from a small I2C GPIO expander on Node A's existing I2C bus (GPIO 17/18, already through `I2cBus`). The schematic is its own hardware step, done together with the ignition sense input.
- Node C keeps its own supply (it must watch the car while parked).
- Load during a session: Node A with Wi-Fi about 0.5-1 W, the dash at full brightness about 1-2 W: under 0.5 Ah from the battery for an hour.

> **Update 2026-12-22 (James):** in the car the held rail (Nodes A, E and F; the dash is on the always-on buck it shares with Node C since 2026-12-25) follows James's **latched relay**: no timer relay, no MCP23008 latch and no CD4060B as described here; see [supply_board.md](supply_board.md). A garage session is: latch on, ignition and fuel off. Nothing cuts the rail automatically, so the firmware's own session limits are the only time limit. Ignition sense on GPIO 47 (the ignition switch) is still needed. The firmware's hold output stays until a later change.

### As built (step 3)

**Circuit (proposed, to build and check on the bench after the board self-test):**

*Only the ignition sense bullet below is still built for the car. The telemetry rail, hold relay drive and hardware time limit bullets are the earlier custom design, replaced by the latched-relay feed (update above).*

- **Ignition sense (GPIO 47):** switched ignition (+12 V with the key on, the same line that feeds the telemetry supply today) through 2.2 kΩ, a reverse diode (1N4148 across the LED) and the LED of a PC817-class optocoupler. The transistor side pulls GPIO 47 low against a 10 kΩ pull-up to 3.3 V: **low = key on**. Same circuit as Node C's ignition input, so a load-dump spike or reversed wire never reaches the ESP32. The firmware also enables the internal pull-up, so a board with nothing connected reads "key off".
- **Telemetry rail:** a diode-OR feeds the held 12 V rail (12V-T), which goes on a fused wire pair to a small automotive buck converter at each of Nodes A, B, E and F (see [supply_board.md](supply_board.md); no 5 V is carried between boxes): path 1 from switched ignition, path 2 from permanent battery +12 V (fused) through the contact of a small 12 V automotive relay, the **hold relay**. Key on powers the rail through path 1 whatever the firmware does. The path 1 diode also makes sure the held rail can **never feed back into the ignition line**, so the coil and the Ignitor stay unpowered with the key off (the reason sessions are key-off at all).
- **Hold relay drive:** the relay coil (flyback diode across it) is switched on its low side by a logic-level N-MOSFET (for example 2N7002 for a small relay), gate from **GP0 of an MCP23008** I2C GPIO expander through 1 kΩ, with a 100 kΩ pull-down. At power-up the MCP23008's pins are inputs, so the pull-down keeps the hold off until Node A turns it on. The MCP23008 sits on Node A's I2C bus (GPIO 17/18) at address **0x20** (A2..A0 to GND; the ADS1115 is 0x48). Its **RESET pin is tied high through 10 kΩ, not to the ESP32**, so a Node A restart (after an update) leaves the hold on. Spare GP1-GP7 are for later.
- **Hardware time limit:** a CD4060B counter, powered from the telemetry rail, with its RESET driven high from switched ignition (through a divider) so it is cleared while the key is on. At key-off it counts; its Q14 output goes high about 75 minutes later (RC oscillator near 1.8 Hz, to be trimmed on the bench so it is never under 65 minutes) and pulls the MOSFET gate low through a small-signal transistor, dropping the hold whatever Node A does. Q14 also stops the oscillator (diode to its input). When the rail drops, the counter loses power, so the next key-on starts fresh.

**Firmware:** `src/node_a/power_hold.*` (the `power` task, priority 2, 50 ms, on the task watchdog); rules in `lib/p914_power` (`power_rules.h`, native tests in `test/test_node_a_power`).

- Ignition sense is read every 50 ms and must read the same 4 times in a row (200 ms) to change.
- Rules: **key on** = hold on (so key-off never drops the rail before Node A decides) and the SD logger records. **Key off** = the logger writes what is queued, commits and closes its file (`logger::setRecording(false)`); the hold stays on until it has, at most 5 s. Then: a new firmware still confirming itself keeps the hold until it has (at most 150 s, above the update's own 60 s confirm and 120 s give-up); a garage session requested or open keeps it while it lasts (at most 62 minutes, once per key-off); otherwise the hold is released. Key on again starts a new log file.
- The expander is written latch first, then direction, and read back; it is re-checked every second and rewritten if it lost its setting. A missing expander is retried every 2 s and is never fatal: the supply then just follows the key (`[PWR] ... NOT answering`).
- The garage session now uses the key in every mode (`key_rule`), so it needs the key off for 5 s.
- The logger keeps the card mounted after key-off (state off, "stopped at key-off"), so the garage page can list and download every log, including the one just closed. With the key off at boot (bench, or a restart after an update) no log file is opened.
- I2C now starts even on a board that failed its boot check, so the log still closes cleanly at key-off.
- Console: `power` (key, rule state, hold, expander, last release); `wifi status` shows the key.
- No CAN change: with the key off the logger reports state 0 (off) in the 0x1F0 node health record, which already existed.

**Wokwi:** a key slide switch on GPIO 47 (left = key on, the default; right = key off) and an MCP23008 model (`wokwi/chips/mcp23008.chip.*`) whose GP0 lights a green "Supply held" LED. Wokwi cannot cut power, so after a release Node A keeps running and only the LED shows it.

Alternatives: power Node A from a USB charger in the garage (no hardware change in the car, but a cable to plug in each time and only Node A can be reached); or run sessions with the key on (not allowed: coil damage, see above).

## Log download

A small web page served by Node A (ESP-IDF's `esp_http_server`; see [As built](#as-built-step-1) for why not Arduino's `WebServer`):

- **Login:** the web password, set over USB (`wifi webpass set`, typed without echo) and stored only as a salted SHA-256 hash in NVS, reusing `lib/p914_auth` (the same salted records and lockout Node C uses). 5 wrong tries lock the page for 15 minutes. A login gives a random session token (cookie) valid for the session only.
- **List:** every `LOGnnnnn.LOG` in `/P914` with its `.TXT` note, size, boot number and reset reason, newest first, plus free card space. The current log is marked "recording".
- **Download:** one file per click, streamed from the card in 4 KiB pieces under the SD bus lock (`SpiBus::Lock`), so the logger keeps writing between pieces. The current log downloads up to its last commit (at most about 1 s old). Expected speed is limited by the SD card's SPI bus at about 1-2 MB/s: a 64 MiB file takes about a minute.
- **Delete:** delete one closed log (with its `.TXT`) after a confirmation. The current log cannot be deleted. Nothing is ever deleted without a click.
- **Status:** node versions (from the heartbeats and Node A's own build), logger state, card health.
- No file upload except firmware (below), no console over the web page, no settings changes over Wi-Fi in this version.

**HTTP inside an encrypted Wi-Fi, not HTTPS (recommended):** the Wi-Fi link itself is WPA2/WPA3 encrypted and only one device can join, so the password and logs are not readable on the air. HTTPS with a self-signed certificate would add browser warnings on every visit, use about 40 KB more RAM per connection and slow downloads, for little gain on a one-device private network. Firmware integrity never depends on the transport: it comes from the signature. HTTPS can be added later without changing anything else.

Heap: the Wi-Fi driver, network stack and web server allocate memory when a session starts, for each web request, and free it when the session ends. That is a new, limited exception to the CLAUDE.md "no heap after setup()" rule, of the same kind as the SD library's exception: allocation happens only at session start and end, never per CAN frame and never while the car can be driven. James approved it with the spec (2026-12-15); it goes in CLAUDE.md in the first build step.

## As built (step 1)

`src/node_a/garage_wifi.*` on Node A; the rules are pure code in `lib/p914_garage` (native tests in `test/test_node_a_garage`).

- **Tasks:** the `garage` task (priority 1, 100 ms, on the task watchdog) feeds `garage::Session` with Node A's own inputs every cycle and starts or stops the radio to match. The web page runs in ESP-IDF's HTTP server task (priority 1, created at session start and deleted at session end). ESP-IDF's `esp_http_server` was chosen over Arduino's `WebServer` because its socket timeouts are set per server (2 s here), so a slow or stalled browser can never hold a task long enough to trip the watchdog; `WebServer` waits up to 5 s inside the calling task.
- **Inputs:** RPM installed and turning from Node A's RPM sensor; Node C's 0x301 speed (fresh within 2 s, 2D/3D fix, 3 km/h or more) only refuses or ends a session; the boot check result (a failed board never starts the radio). Step 1 had no ignition sense, so live mode refused and bench mode skipped the key rule; step 3 replaced that (see [As built (step 3)](#as-built-step-3)).
- **Ending a session:** the web page stops sending at its next piece (it checks the session before each 4 KiB piece and each line of the page), the HTTP server is stopped, the hotspot or station is ended and Wi-Fi is switched off (`WiFi.mode(WIFI_OFF)`). The worst case is one 2 s socket timeout plus one card wait.
- **Network:** hotspot `P914-xxxx` (last two bytes of the soft-AP MAC), WPA2/WPA3 (`WIFI_AUTH_WPA2_WPA3_PSK`, CCMP only), one device, channel from NVS (default 6), address `http://192.168.4.1/`. `WiFi.persistent(false)`, so the password is never copied into the Wi-Fi driver's own NVS area. In bench mode only, `wifi on wokwi` joins `Wokwi-GUEST` instead; there a web request in the last 60 s counts as a connected device.
- **NVS** (namespace `garage`): `wifi_pass` (the hotspot needs it in clear), `web_rec` (salted SHA-256 record from `lib/p914_auth`), `channel`.
- **Web page:** `GET /` (login form, or the status and log list), `POST /login`, `POST /logout`, `GET /dl?f=LOGnnnnn.LOG|TXT`, `POST /delete` (form field `f`, closed logs only, the browser asks to confirm). A login sets a random 128-bit session token in an `HttpOnly; SameSite=Strict` cookie; only one token exists at a time and it is wiped when the session ends. File names are accepted only as `LOGnnnnn.LOG` or `.TXT` (no paths). 5 wrong passwords lock the login for 15 minutes (counted across sessions until a reboot). Responses carry `Cache-Control: no-store`.
- **Card access:** only through new logger functions (`logger::listLogs`, `openReader`, `readNext`, `closeReader`, `deleteLog`) that take the SD bus lock for at most 200 ms each, so the logger keeps recording during a download. Reads go in 512-byte sector pieces like the writes. The current log downloads up to its last commit and cannot be deleted. A card failure closes the reader and the download stops. The logger now allows 3 open files (log, its note, one download).
- **Console:** see [Console commands](#console-commands-node-a-usb); `wifi pass set` and `wifi webpass set` read the password on the next line without echoing it and wipe the line after use. `ota ...` commands come with step 2.
- **Wokwi:** a slide switch (`sw_engine`) between the RPM clock generator and GPIO 21 stops the "engine" (switch to the right = stopped, the pin is held low). `wokwi/node_a/wokwi.toml` forwards `http://localhost:8180` to port 80 of the simulated board (`[[net.forward]]`).

## Firmware updates (OTA)

### Signing

- James creates an ECDSA P-256 key pair once on his PC with Arduino-ESP32's `tools/bin_signing.py`. The **private key stays on his PC** (and a backup on a USB stick in a safe place), outside the repo folder. `.gitignore` also blocks `*.pem` and `*private*key*` as a safety net.
- The **public key** goes in the repo (`src/ota_public_key.h`); it is not a secret.
- A PlatformIO post-build script (`tools/sign_firmware.py`) signs each board build when the environment variable `P914_SIGNING_KEY` points to the private key file, producing `firmware_signed.bin` next to `firmware.bin`. Without the variable it prints a note and skips signing, so CI and other machines still build. CI never sees the private key.
- Nodes check the signature with the Arduino-ESP32 Update library's built-in verifier (`UpdaterECDSAVerifier`, enabled with the `UPDATE_SIGN` build flag; present in Arduino-ESP32 4.0.0). The image is written to the spare app slot while it arrives, and the signature is checked at the end, before the slot is ever made bootable. A bad signature leaves the running firmware in charge.

If the private key is ever lost or leaked: re-flash each node once over USB with a firmware that carries a new public key. Nothing is bricked.

### Checks before anything is written

The first 4 KiB of the upload carry the ESP-IDF app description. Node A refuses the upload before writing a byte unless:

- the project name matches the target node (`p914-node-a`, `p914-node-b`, `p914-node-e`), so Node E firmware can never land on Node A;
- the chip type matches;
- the build number is higher than the running one, or downgrade has been allowed over USB (`ota allow-downgrade`, valid for the next update only);
- the image fits the spare slot.

As built, the record is found while the file streams into the spare slot and checked at the end, before the slot is ever made bootable; see [As built (step 2)](#as-built-step-2).

### Install and rollback

1. Upload on the web page ("Update Node A", choose `firmware_signed.bin`). Progress shows on the page.
2. Signature checked at the end. On success the spare slot is marked to boot next; the page asks "Restart now?" and Node A reboots only after that click, and only while the session's rules still hold.
3. The new firmware starts in ESP-IDF's "pending verify" state (app rollback is enabled in the Arduino-ESP32 4.0.0 bootloader). Node A defers the confirmation (`verifyRollbackLater()` returns true) and confirms the image only after: the boot check passes, CAN starts (loopback self-test where used), every task has fed the watchdog, and 60 s of running without a reset.
4. A failed boot check marks the image invalid and rolls back at once. A crash, watchdog reset or power loss before the confirmation also rolls back: the bootloader starts the old slot at the next boot.
5. The result (new version kept, or rolled back and why) is shown on the web page when the browser reconnects, printed on the console and recorded in the log `.TXT` note.

Both boards already have two app slots: Node A's `default_16MB.csv` (2 x 6.5 MB) and Node C's `default.csv` (2 x 1.25 MB). Node B and Node E use the same partition table as Node A.

### As built (step 2)

- **Key:** PlatformIO sidebar > esp32-s3-devkitc-1 > Custom > **OTA: make signing key** (`tools/ota_tools.py`, target `ota_keygen`) makes an ECDSA P-256 key pair once, in `<home folder>/.p914/` (`ota_signing_key.pem`, private; `p914_ota_public_key.h`, public), never inside the project and never over an existing key. `P914_SIGNING_KEY` can point elsewhere. When the public header exists, the build adds that folder to the include path and `src/node_a/ota_update.cpp` picks it up with `__has_include`; a build without it (CI, another PC) refuses every update. `.gitignore` also blocks `*.pem`.
- **Signing:** after each build the same script writes `firmware_signed.bin` next to `firmware.bin` (`.pio/build/node_a/`): the firmware plus a 512-byte padded ECDSA/SHA-256 signature, the layout of Arduino-ESP32's `tools/bin_signing.py` and its `UpdaterECDSAVerifier`. The script installs the Python `cryptography` package into PlatformIO's Python the first time it is needed.
- **Build number:** the build time in Unix seconds, written by the script into a generated header (`p914_build_stamp.h` in the build folder) at every build. Node A's image record (`kImageRecord` in `src/node_a/main.cpp`) is `ota::makeRecord("p914-node-a", "esp32s3", build)`; `lib/p914_ota` finds a record in the upload stream (64 bytes: marker, node, chip, build, format; the scanner keeps the marker only XOR-scrambled so it never matches its own copy) and decides (native tests in `test/test_node_a_ota`). The bring-up and knock firmwares carry no Node A record, so they can never be installed on Node A over the air.
- **Upload:** `POST /ota` with the raw file (the page uses `XMLHttpRequest` to show progress). `ota_update::startUpload` installs the verifier and calls `Update.begin(size)` (the spare slot must hold it); each 4 KiB piece goes to the scanner and `Update.write`; the session ending mid-upload aborts it. At the end the record is checked first (one record, same node and chip, newer build unless `ota allow-downgrade`), then `Update.end()` checks the signature and the image and makes the spare slot bootable. Any failure calls `Update.abort()`; the running firmware is untouched. Flash erases during an upload can briefly delay other tasks; logged frames may drop (counted), which is acceptable while parked.
- **Restart:** only after an update is installed, by the page's **Restart now** button, and only while the session rules still hold: the garage task ends the session, then restarts.
- **Confirm and rollback:** `main.cpp` overrides Arduino-ESP32's weak `verifyRollbackLater()` (returns true), so the core does not confirm a new firmware at start. `ota_update::begin()` (in `setup()`, after the board check and CAN start) rolls back at once if the boot check failed. The garage task calls `ota_update::service()`: after 60 s of running with CAN started it calls `esp_ota_mark_app_valid_cancel_rollback()`; if CAN did not start, it rolls back at 120 s. A reset before the confirmation (crash, watchdog, power) makes the bootloader start the previous firmware. The page and `ota status` show the running build and slot, a pending confirmation, and whether an earlier update was rolled back (`esp_ota_get_last_invalid_partition`).
- **Console:** `ota status`, `ota allow-downgrade` (next update only; cleared after a successful install, or at a reboot).

### Updating Node B and Node E

**Recommended: Node A is the update hub.** James always connects to Node A only.

1. James uploads the signed image for Node B or Node E to Node A's page. Node A checks the node name, chip and version, and keeps the file on the SD card (`/P914/OTA/`).
2. Node A sends a CAN command "update available" to that node, with the image size and a short hash.
3. The target node turns on Wi-Fi as a client of Node A's hotspot only if Node A's garage session is open and its own local evidence agrees (Node E: no spark pulses on its own ignition input; Node B: no RPM or speed on the bus), downloads the file from Node A, **checks the signature itself** with the same public key, installs, reboots and confirms with the same rollback rules. So a compromised Node A still cannot install unsigned code on another node.
4. Each node turns its radio off afterwards and reports the result on CAN. Node A shows it on the page.

Alternative (not taken): every node runs its own hotspot and page. Simpler code per node, but four Wi-Fi networks to join one by one and more things listening on the air.

### As built (step 5)

Not yet run on a board or in Wokwi (one simulation cannot hold two of our nodes).

- **On Node A** (`src/node_a/node_updates.*`, rules in `lib/p914_ota` `update_hub.h`, native tests in `test/test_shared_update_hub`): the page has a file box for the dash and one for the knock node (`POST /ota?node=b|e`). The file waits in **PSRAM**, not on the SD card as the plan above said: that needs no card and no clean-up, and the buffer is freed when the session ends. Node A checks that the file is for the chosen node, then sends command 4 (0x601) until the node answers. The node fetches it from `GET /fw?node=b|e`, which works without a login but only while that node's update runs; the file holds no secret. The page shows how it goes and refreshes itself; while the node downloads, the page may take a few seconds to answer (one web server task).
- **On Node B and Node E** (`src/node_update/`, shared): the `update` task answers the offer. It turns its radio on only when its boot check passed and its own evidence says parked (Node B: no RPM on the bus, and no fresh GPS speed of 3 km/h or more; Node E: no sparks on its ignition input), checks that before every 4 KiB piece, and drops everything the moment it changes. Joining may take 20 s; 10 s without data ends the download. Installing, signature, node and version checks, and the 60 s confirmation with rollback are the same code as on Node A (`src/node_a/ota_update.*`).
- **Version and signature are the target's decision.** Node A never says a file is good; it only passes it on.
- **Hotspot password:** each target needs the same hotspot password as Node A, typed once over its own USB port with `wifi pass set`. It is stored in that node's NVS and never sent on CAN (the SD log records every CAN frame).
- **One device rule:** the hotspot now has two places. The second is for the node being updated; at any other time Node A disconnects a second device within 100 ms or so.
- **First time:** Node B and Node E need one more USB flash with a build that has the signing key in it. Their builds now also write `firmware_signed.bin`.
- **The dash during its own update:** the screen keeps running; the picture may flicker while flash is written.
- **Consoles:** `wifi status`, `wifi pass set`, `ota status`, `ota allow-downgrade` on both nodes.
- **CAN:** both boards must be on a real bus (live mode). Node E's bench loopback mode hears only itself.

## Node C: no Wi-Fi updates (choice W2)

**Recommended: Node C is updated over USB only, and its Wi-Fi and Bluetooth stay off in every build.**

- Node C decides the immobilizer. A remote path into it is the most valuable target in the car; USB needs physical access to a hidden board, which also defeats any immobilizer anyway.
- It updates rarely (bug fixes, the SMS step), and it sits on its own permanent supply, so a USB visit is no extra hardship.
- Node C's own spec already plans flash and NVS encryption before the car (C9). Hardware Secure Boot can be added to Node C at the same time, so even USB flashing needs the signing key.

Alternative if James wants Wi-Fi updates for Node C too: only through Node A's hub, only in mode Disarmed, only after a press of the hidden button within the last 2 minutes (physical presence), plus the same signature and rollback rules, and the relay held off during the whole update. More code in the safety-critical node; not recommended.

## CAN changes

Step 4 (protocol 12, layouts in [can_map.md](can_map.md)):

- **Command 3 "garage Wi-Fi"** from Node B (0x602) to Node A: off, on or query, answered on 0x681 with the session state, the reason and the hotspot's four hex digits. (The spec first called this command 2; that number went to "set fuel".) "On" is refused while the engine turns; otherwise it is exactly `wifi on`, so the key, engine, speed and password rules above still decide.
- **Wi-Fi state** in byte 7 of Node A's 0x1F0 node health record (state and reason), every 4 s.
- **Dash:** Settings > Wi-Fi, see [node_b_ui.md](node_b_ui.md#garage-wi-fi). The Wi-Fi icon on the other screens is not built.
- **Bench:** `dash wifi on|off` on Node A's console sends the dash's command through the self-test loopback.

Step 5 (protocol 13): **command 4 "update available"** from Node A (0x601) to Node B or Node E, answered with status replies on 0x682 / 0x685.

## Console commands (Node A, USB)

| Command | Does |
|---|---|
| `wifi status` | Session state and why it is refused or ended, connected device, time left |
| `wifi on` / `wifi off` | Request or end a session |
| `wifi on wokwi` | Bench mode only: join Wokwi's simulated network instead of the hotspot |
| `wifi pass set` | Set the Wi-Fi password (asked on the next line, not echoed; 12-63 characters) |
| `wifi webpass set` | Set the web page password (not echoed, stored as a salted hash) |
| `wifi channel <1-13>` | Hotspot channel |
| `ota status` | Running version and build number, spare slot state, last update result |
| `ota allow-downgrade` | Allow one older build at the next update |
| `power` | Key on/off, the supply hold rule state, the expander, the last release (step 3) |

The Wi-Fi password is stored in NVS (the access point needs it in clear, so it cannot be a hash). Neither password is ever printed.

## Testing

| What | Where |
|---|---|
| Session rules (start, refuse, end), login lockout, image header checks, version rule, upload state machine | `pio test -e native` (pure code in new `lib/p914_garage`) |
| Web page, log list and download, firmware upload, signature failure, rollback after a failed boot check | Wokwi: Wokwi cannot simulate a hotspot, so in bench mode in Wokwi Node A joins the simulated `Wokwi-GUEST` network as a client instead, and `wokwi/node_a/wokwi.toml` forwards `http://localhost:8180` to the page (`[[net.forward]]`). James opens that address in his PC browser while the simulation runs. The Wokwi RPM clock gets a switch so the engine can be "stopped" |
| Key-off rules (log close, update, garage, caps) | `pio test -e native` (`lib/p914_power`) and Wokwi (key switch, "Supply held" LED) |
| Hotspot, phone connection, WPA3, real download speed, the latched supply circuit and its 75-minute timer | Real board after its bring-up pass, then the car |

## Build order (one change each, after approval)

1. **Garage session and log download** on Node A: session rules, hotspot, login, log list, download and delete, console commands, Wokwi network test, CLAUDE.md heap exception.
2. **Node A firmware updates:** signing script, public key, upload, header and version checks, signature, rollback confirmation, key-pair instructions for James.
3. **Latched telemetry supply and ignition sense** (hardware design plus the logger's clean key-off): makes sessions work in the car with the key off.
4. **Dash Garage Wi-Fi switch** (CAN command, protocol 12).
5. **Node B and Node E updates through Node A.**

All five steps are built; steps 4 and 5 have not run on real boards yet. In the car they still wait for the supply board itself (built and checked on the bench after the board self-test).

## Later options

- HTTPS on the page (self-signed certificate).
- Hardware Secure Boot v2 and flash encryption for every node (one-way eFuse step per board; needs a custom bootloader, since the Arduino-ESP32 prebuilt bootloader does not enable it).
- ESP-IDF anti-rollback (secure version in eFuse) instead of the NVS build-number check.

## James's choices

Approved 2026-12-15: every recommendation taken.


- [x] **W1 Network.** Recommended: Node A is its own hotspot (`P914-xxxx`, WPA2/WPA3, one device). Alternative: join the home Wi-Fi.
- [x] **W2 Node C.** Recommended: USB updates only, Wi-Fi and Bluetooth off in every Node C build. Alternative: Wi-Fi updates through Node A with the extra protection above.
- [x] **W3 Power in the garage.** Recommended: latched telemetry supply for Nodes A, B and E, with the key off. Alternative: USB charger to Node A in the garage (Node A only).

Recommended defaults that come with approval unless James says otherwise: session started by console or dash and only with the key off; 15 minutes idle / 60 minutes maximum; HTTP inside the encrypted Wi-Fi; web login with lockout; delete only with a click; ECDSA P-256 signing on James's PC only; downgrades only after `ota allow-downgrade` over USB; Node A as the update hub for Nodes B and E; the limited heap exception for Wi-Fi sessions.
