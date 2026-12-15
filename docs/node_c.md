# Node C: GPS, cellular and remote immobilizer (spec)

**Status: approved by James on 2026-12-14.** C1 and C5 are his own picks; every other choice takes the recommendation below. Two items are information still to come, not design: C6 (the allowed phone numbers, entered on the device) and C12 (SIM and carrier, needed before step 4). This file is the source of truth for Node C, the same way [node_b_ui.md](node_b_ui.md) is for the dash.

Node C is a stand-alone node on the shared CAN bus. It owns the GPS (speed, position, clock), the cellular modem, and the remote immobilizer. The system design is in [architecture.md](architecture.md); the CAN layouts are in [can_map.md](can_map.md); the coding rules are in [../CLAUDE.md](../CLAUDE.md).

## What is already decided

| Topic | Decision | Where |
|---|---|---|
| Kill behaviour | Immobilizer only: block a restart, or cut only when RPM is 0 and GPS speed is under 3 km/h for 10 s. Never stop a moving car | architecture.md decision 1 |
| Node C failure | The car still runs: relay de-energized = normal | architecture.md decision 2 |
| Who decides | The immobilizer is decided locally on Node C. Nothing received over CAN may cut ignition or fuel | architecture.md, CLAUDE.md |
| SMS security | Sender numbers can be spoofed, so commands need a changing code, a confirmation reply, and a lockout after 3 bad codes. James chose a fixed passphrase (C5, 2026-12-14), so the changing element is the confirmation number Node C sends back | architecture.md, C5 below |
| GPS | Beitian BN-220 on Node C, re-configured to 115200 baud / 10 Hz on every boot | node_b_ui.md |
| CAN frames | 0x050 time, 0x300 position, 0x301 speed and immobilizer state, 0x703 heartbeat | can_map.md |
| Dash | Shows the immobilizer as a shield icon; it can never arm, disarm or trigger it | node_b_ui.md |

## Hardware

### Board: LILYGO T-SIM7000G (version 20200415)

- ESP32-WROVER-B module: **classic ESP32** (dual-core Xtensa LX6), not the S3 used by Nodes A and B. It has PSRAM; the bring-up firmware confirms the real flash and PSRAM sizes.
- SIMCom SIM7000G modem: LTE Cat-M1 and NB-IoT, with 2G fallback. **No 4G LTE (Cat-1 or faster).** The SIM card and carrier must support SMS on Cat-M1 (or 2G where it still exists). See choice C12.
- microSD socket, 18650 battery holder with charger, solar input, blue LED on GPIO 12.
- Modem wiring on the board (from the [LILYGO README](https://github.com/Xinyuan-LilyGO/LilyGO-T-SIM7000G)): modem UART on GPIO 26 (ESP RX) / 27 (ESP TX), PWRKEY on GPIO 4, DTR on GPIO 25. SD card on GPIO 2 / 15 / 14 / 13 (MISO / MOSI / SCK / CS). Battery ADC on 35, solar ADC on 36.
- The README contradicts itself on the SD chip-select pin (its table says 13, a note says GPIO 2). **Schematic check before the build.**

### GPS: Beitian BN-220

u-blox M8-class receiver, 3.3-5 V supply, 3.3 V UART, default 9600 baud, 1 Hz NMEA. Its settings live in battery-backed RAM, not flash, so Node C sends the full setup on every boot (see [GPS driver](#gps-driver)). Mount it face-up with a clear view of the sky, away from the ignition coil and HT leads. Check the TX/RX silkscreen before power-up.

### Relay and inputs (to build, all opto-isolated from the 12 V side)

- **Kill relay:** automotive changeover relay (30/40 A class). The circuit to interrupt goes through its **normally-closed** contact (30 to 87a), so with the coil off the car runs normally. Node C switches the coil through an optocoupler and a low-side MOSFET, with a flyback diode across the coil. The coil is fed from the **switched ignition** line (choice C2), so it can draw current only while the key is on.
- **Relay feedback:** an opto senses voltage on the load side of the relay contact. With the key on, it tells Node C whether the circuit is actually live, so a welded contact, a broken coil wire or a blown fuse shows up as an immobilizer fault.
- **Ignition sense:** opto on the switched ignition line (key on / key off). This is what triggers the block, and it wakes Node C from sleep.
- **Car 12 V monitor:** divider plus clamp into an ADC1 pin, for the low-battery rule (choice C13).
- **Hidden release button** (choice C10): a momentary button, hidden in the cabin, for releasing the block without phone signal.
- **CAN transceiver:** SN65HVD230 (3.3 V), same as the other nodes.

### Power

Node C must be powered while the car is parked, or it can't receive a text. It runs from a permanent, fused 12 V feed through an automotive buck converter with the same load-dump and reverse-polarity protection as the other nodes. The modem draws short current peaks (up to about 2 A on 2G), so the supply path must be checked on the schematic before the build (choice C14: whether the board is fed at its 5 V input or at its battery terminals). We do **not** recommend keeping an 18650 lithium cell in the car: cabin temperatures in summer are outside what those cells tolerate.

### Pin plan (proposed)

Classic ESP32 rules for Node C's own `pins.h` (they replace the S3 list in CLAUDE.md for this node only):

- Never assign: 6-11 (SPI flash), 16-17 (PSRAM on WROVER), 1 / 3 (UART0 console).
- Strapping, avoid: 0, 2, 5, 12, 15 (2, 12 and 15 are already used on the board by the SD card and LED).
- 34-39 are input-only and have no internal pull-ups or pull-downs: external resistors required.
- ADC2 pins are avoided; analog inputs use ADC1 (32-39).

| GPIO | Use | Notes |
|---|---|---|
| 4 | Modem PWRKEY | Board wiring |
| 12 | Blue status LED | Board wiring, strapping pin (must stay low at reset) |
| 13 / 14 / 15 / 2 | SD card | Board wiring; unused for now (choice C16) |
| 18 | Hidden release button | Internal pull-up, active low |
| 19 | GPS RX (from BN-220 TX) | UART2 |
| 21 / 22 | CAN RX / TX | SN65HVD230. Bring-up jumper 21-22, like GPIO 4-5 on Node A |
| 23 | Kill relay drive | 10k external pull-down, so the relay is off during reset and boot. Not a strapping pin and quiet at boot |
| 25 | Modem DTR | Board wiring (modem sleep control) |
| 26 / 27 | Modem UART RX / TX | Board wiring, UART1 |
| 32 | GPS TX (to BN-220 RX) | UART2, sends the UBX setup |
| 33 | Ignition sense | Opto output, external pull-up, active low |
| 34 | Relay feedback | Input-only, opto output, external 10k pull-up |
| 35 | Board battery ADC | Board wiring, unused without an 18650 |
| 36 | Solar ADC | Board wiring, unused |
| 39 | Car 12 V monitor | ADC1, divider about 47k/10k with clamp |

Free for later: 5 (strapping, output only after boot), plus what is freed if the SD card stays unused. Every new GPIO goes in Node C's `kBringUpGpioPins` (and `kBringUpAdcPins` for 39) so bring-up tests it.

## How the immobilizer works

### Modes

| Mode | What it means | 0x301 `immobilizer_state` | Dash shield |
|---|---|---|---|
| Disarmed | Security off (workshop, valet, development). KILL is refused. The relay never energizes | 0 | Grey outline |
| Armed | Security on. A confirmed KILL from an allowed phone with the passphrase can block the car | 1 | Green tick (amber "!" if no cell link) |
| Block pending (new) | A KILL was accepted, but the car is running or moving. Nothing happens to the engine. The block starts at the next safe moment | 4 (protocol 6, see [CAN changes](#can-changes)) | Red lock with "!" |
| Immobilized | The restart is blocked: the relay opens the ignition circuit whenever the key is on | 2 | Red lock |
| Fault | Relay feedback disagrees with the command, or the board check failed. The relay is held off, so the car runs | 3 | Amber "!" |

The mode is saved in NVS whenever it changes, so a reset or power cut does not lose it. After a reboot, the saved mode is restored, and an Immobilized car stays immobilized.

### The one rule that matters: when the relay may energize

The relay energizes only when **all** of these are true:

1. The mode is Immobilized (or Block pending, and the next two conditions have just become true).
2. **The engine cannot be running, judged locally on Node C:** the key went from off to on (a fresh key-on). With the key off, a carburetted engine with a PerTronix ignition cannot run, so a fresh key-on means the engine is stopped. This needs no CAN data at all.
3. **The car is stationary, judged locally on Node C:** a fresh GPS fix shows under 3 km/h for 10 s, **or** there is no fresh fix (indoors, parked) and the key has been off for at least 2 minutes and the last good fix before the key went off was under 3 km/h (choice C4).

The block then holds for as long as the key stays on. The relay drops out when the key goes off (its coil is fed from the key), and Node C energizes it again at the next fresh key-on. Node C has 100 ms from key-on to open the circuit, well before a person can turn the key on to the start position.

What the relay never does:

- It never energizes while the key is on and was already on when the block was accepted. **A running engine is never cut**, whatever the GPS says. Block pending waits for the key to go off.
- It never energizes because of anything on CAN. RPM from Node A is not needed for the rule above. (Choice C3 offers an optional extra case that uses it only as an extra condition, never as a trigger.)
- It never energizes in Disarmed or Fault mode, or while the boot check has failed.

### Releasing the block

Release always makes the car drivable, so it is always allowed at once, whatever the speed: the relay de-energizes and the mode returns to Armed. Ways to release:

- **SMS** `RELEASE <passphrase>` from an allowed number, then the YES reply.
- **Hidden button** (choice C10): with the key on, press a short tap code (for example 4 digits as groups of taps). 3 wrong codes lock the button out for 15 minutes and send an SMS alert.
- **USB console** on the bench (`immob release`), for development.

### As built (step 3)

The rule above lives in `lib/p914_immob` (native tests in `test/test_immob`); `src/node_c/immobilizer_task.*` runs it every 10 ms and drives the relay. Details the build settled:

- **Inputs:** ignition sense GPIO 33 and relay feedback GPIO 34 are opto outputs, low = voltage present. The button on GPIO 18 is low when pressed. The ignition input is debounced for 20 ms, so the relay is on about 30 ms after key-on.
- **Boot:** the key state counts only after a steady 20 ms reading, and a key that is on then is never a fresh key-on. So a Node C reset while the engine runs never blocks it. The other side of this: a reset during cranking (for example a brownout) releases the block for that key cycle. Fixing that needs a local "engine turning" input (choice C3), not a guess.
- **Stationary:** "trusted" speed is `gps::speedTrusted` (2D/3D fix, at most 0.5 s old, accuracy better than 1 m/s). The no-fix rule uses the last trusted fix seen at any time, including after key-off, so a car towed with the key off is not blocked on an old reading. A trusted "moving" reading in the last 10 s always prevents a block.
- **KILL:** with the key off and the car safe to block (rule 3), KILL goes straight to Immobilized; otherwise Block pending. Block pending becomes Immobilized as soon as rule 3 holds with the key off, or at a fresh key-on that meets it.
- **Immobilized:** blocks at every fresh key-on, also without GPS, unless a trusted reading in the last 10 s shows the car moving (being towed or rolling). That cycle is skipped and reported.
- **Relay feedback:** expected "live" exactly when the key is on and the relay off. After 300 ms of settling, a disagreement lasting 500 ms is a fault: relay off, 0x301 mode 3, heartbeat degraded. Three kinds are reported: relay on but circuit live (welded contact, coil wire), key on but circuit dead (fuse, wiring), live with the key off (ignition sense or feedback wiring). The fault stays until `immob clear` or a reboot; after `clear` the relay waits for the next fresh key-on. The saved mode is kept through a fault.
- **NVS:** the mode (`immob_mode`) is written on every change, after the relay has been driven. An empty NVS starts Disarmed. The NVS handle is opened once at boot and stays open.
- **Hidden button tap code:** 4 digits, each 1 to 9 taps; a pause of 1 s ends a digit, a pause of 6 s throws away an unfinished entry, more than 9 taps makes the digit wrong. It works only with the key on. A right code releases the block (mode Armed). 3 wrong codes lock the button for 15 minutes. The code is set on USB with `button set` (asked on the next line, not echoed) and kept only as a salted SHA-256 hash (`btn_code`: 16 random salt bytes from `esp_fill_random` plus the hash); `button clear` removes it. No code set = the button does nothing.
- **USB console:** `help`, `immob status | arm | disarm | kill | release | clear`, `button set | clear`. Anyone with USB access can also re-flash the board, so the console needs no passphrase.
- **Alerts** (choice C11) print on the console as `[IMMOB] ALERT: ...` for now: restart blocked, key on while Armed (at most every 10 minutes), fault, button lockout, boot after a power loss while not Disarmed. Step 4 sends them as SMS.
- **0x301:** mode bits from the immobilizer (fault overrides as 3); bit 7 (cellular link) stays 0 until step 4, so the dash shows Armed as amber "no link" for now.
- `lib/p914_auth` already holds what the SMS step reuses: SHA-256, salted secret records with a constant-time check, and the lockout counter.

### What happens when things fail

| Failure | Effect | Why that is safe |
|---|---|---|
| Node C loses power, or its fuse is pulled | Relay off, car runs | Decision 2. (It also means a thief who finds Node C's fuse can defeat it. See choice C15 for tamper alerts.) |
| Node C crashes or resets | GPIO 23 goes high-impedance, the 10k pull-down turns the relay off. After boot the saved mode is restored | Never a stuck-on relay during a reset |
| Watchdog or brownout resets in a row | Board check blocks live operation after 3 in a row; relay held off, heartbeat state 3 | Same hardware gate as Node A |
| GPS lost or no fix | Block pending stays pending until rule 3 is met (2 minutes key-off with a stationary last fix). An Immobilized car stays immobilized | The engine was off at key-on anyway |
| Modem lost, no signal | Mode unchanged. Remote commands can't arrive; the hidden button still releases. Shield goes amber ("no link") | Nothing is triggered by losing the link |
| Relay feedback disagrees | Mode goes to Fault, relay off, SMS alert, amber shield | Fail to "car runs" |
| CAN bus down or Node A missing | No effect on the immobilizer | It uses only local inputs |
| Car battery low (choice C13) | Modem switched off to save the battery; ESP32 sleeps but still wakes on ignition, so an Immobilized car stays blocked | Car still starts if not immobilized |

### Authentication

SMS sender numbers can be faked, so a command needs all of these:

1. **Allowed number:** the sender must be on a short list (up to 3 numbers) kept in NVS. Texts from other numbers are ignored silently: no reply (no hint to an attacker, no SMS cost), only a counter.
2. **The passphrase** (choice C5, James's decision): a fixed passphrase that James chooses, in the text after the command word. Matching ignores case and extra spaces.
3. **Confirmation for every command that changes something:** Node C replies "Confirm KILL: reply YES 4821 within 5 min", with a fresh random number, **to the allowed number**. Only that reply, from that number, within 5 minutes, carries the command out. A faked sender never sees the reply (it goes to the real phone), so knowing the passphrase alone is not enough. This also catches typos and texts sent to the wrong person.
4. **Lockout:** 3 wrong passphrases or wrong YES numbers in a row lock out all remote commands for 1 hour, and every allowed number gets an alert. The hidden button still works during a lockout.

**The passphrase is a secret.** It is never written in the repo, the docs, the wiki, a PR, a log, the serial console output or on CAN. It is set on the device over USB (`secret set`, typed without echo), and Node C stores only a salted hash (SHA-256 with a random per-board salt) in NVS, never the passphrase itself. Choice C9 covers encrypting NVS before the car.

**Trade-off of a fixed passphrase:** unlike a one-time code, a passphrase that someone sees (on your phone screen, in your sent messages, or intercepted from the cellular network, where SMS is not strongly encrypted) can be reused. The allowed numbers, the YES confirmation to your real phone and the lockout make that much harder to exploit, because an attacker would also need to receive texts sent to your number. Delete the command texts from your phone after use. One-time codes from an authenticator app can be added later without changing anything else (choice C5b).

### SMS commands (proposed)

| Text | Needs passphrase | Reply |
|---|---|---|
| `STATUS` | No (allowed numbers only, choice C8) | Mode, GPS fix and speed, battery volts, signal strength |
| `LOCATE <passphrase>` | Yes | A map link with the last position and its age |
| `ARM <passphrase>` | Yes, plus YES reply | "Armed" |
| `DISARM <passphrase>` | Yes, plus YES reply | "Disarmed" (also releases a block) |
| `KILL <passphrase>` | Yes, plus YES reply | "Block pending: will block the next restart once the key is off and the car is stopped" or "Immobilized" |
| `RELEASE <passphrase>` | Yes, plus YES reply | "Released, car can start" |

Commands are not case-sensitive. Node C also sends alerts (choice C11): key turned on while Armed or Immobilized, a restart blocked, a fault, a lockout, and a boot after a power loss.

## GPS driver

- At boot, Node C tries 115200 baud first (the BN-220 may still be configured after an ESP32-only reset), then 9600. At whichever answers, it sends the UBX setup: port 115200, rate 100 ms (10 Hz), the binary UBX-NAV-PVT message on, NMEA off. Each message must be acknowledged (UBX-ACK); missing acks are retried 3 times, then the GPS is marked faulty and reported as such.
- **UBX-NAV-PVT**, not NMEA, because one checksummed message carries the fix type, satellites, position, speed, heading, UTC time and accuracy estimates. If the receiver turns out not to support NAV-PVT, the fallback is NMEA RMC + GGA at the same rate.
- Speed for the immobilizer is trusted only with a 2D or 3D fix, a reading under 0.5 s old and a speed accuracy better than about 1 m/s.
- Time: 0x050 is sent once the fix has valid UTC date and time.
- Parsing and all checks are pure code in `lib/p914_gps`, with native tests fed from UBX byte sequences.
- If the GPS stops sending for 2 s, the link goes back to probing (115200, then 9600) and sends the full setup again; after 3 silent probe rounds it reports "no GPS" and retries every 10 s. Lost links and checksum errors are counted and printed on the console every 5 s (`[GPS] ...`).
- When the GPS has no fix or no data: 0x300 sends 0x7FFFFFFF for latitude and longitude, 0x301 sends 0xFFFF speed and heading, with the satellite count and fix type 0 while the GPS talks but has no fix, or 0xFF for both when no GPS data arrives at all, and 0x050 sends time source 0 with 0xFFFFFFFF seconds. A GPS fault makes Node C's heartbeat state "degraded".

## CAN on Node C

| ID | Rate | Content |
|---|---|---|
| 0x050 | 1 Hz | GPS time (time source 1), or none (0) before a fix |
| 0x300 | 10 Hz | Latitude, longitude (unchanged layout) |
| 0x301 | 5 Hz | Speed, heading, satellites, fix type, immobilizer state (unchanged layout; new mode value 4 proposed) |
| 0x3F0 (new, proposed) | 1 Hz, rotating | Node C diagnostics, same shape as Node A's 0x1F0: modem state and signal, SMS counters (accepted, ignored, bad passphrases), GPS setup result, relay feedback, 12 V supply, board check |
| 0x703 | 1 Hz | Heartbeat. `node specific` = cellular signal strength (0-31, 0xFF unknown), proposed |

In this phase Node C receives only heartbeats, to know which nodes are online. It sends no commands.

### CAN changes

The layouts of 0x300 and 0x301 stay as they are. Mode value 4 (Block pending) in `immobilizer_state` came with step 3 (protocol 6), together with the dash's Block pending icon in `lib/p914_dash`. The 0x3F0 diagnostics frame and the meaning of 0x703's `node specific` byte come with step 4 and bump the protocol again. Each protocol change updates `docs/can_map.md`, `docs/p914.dbc` and `lib/p914_can` in one commit.

## Firmware layout

- PlatformIO envs: `node_c` (classic ESP32, board `esp32dev` with PSRAM flags, same pinned `espressif32 @ 9.0.0` platform, 4 MB `default.csv` partitions), `node_c_wokwi` (the main firmware for Wokwi, `-DP914_NODE_C_WOKWI`), `node_c_bringup` and `node_c_bringup_wokwi`. All four are in the CI matrix. In the two Wokwi builds `cfg::kSimulator` is true: checks of hardware the simulator only partly models (eFuse, flash ID, ADC, CAN loopback) report a failure as a warning, so the rest of the firmware can be tried; a `static_assert` keeps a Wokwi build out of live mode. `merge_wokwi.py` puts the classic ESP32 bootloader at 0x1000 for the Wokwi image.
- Sources in `src/node_c/` (own `pins.h` with `static_assert`s against the classic ESP32 reserved list, `config.h` with `namespace cfg`), selected per env with `build_src_filter`; Node A's envs exclude `node_c/`. `can_bus.*` and `boot_info.*` are copies of Node A's files built against Node C's `config.h` and `pins.h`; they move into a shared library once the Node A work in progress has settled.
- Shared code: `lib/p914_can` (frames), `lib/p914_selftest` (pass/fail rules, with classic ESP32 limits added). New pure libraries with native tests: `lib/p914_gps` (UBX parse and setup), `lib/p914_immob` (the mode state machine and the relay rule above, fed with key, speed and time), `lib/p914_auth` (salted passphrase check, YES confirmation numbers, lockout, SMS command parsing).
- Tasks follow the Node A rules: `vTaskDelayUntil`, every task on the task watchdog, no heap after setup, rate-limited serial, CAN bus-off backoff with a cap. The modem talks over AT commands on UART1 in its own task; a fault there never touches the immobilizer task.
- Hardware gate: Node C is a new board type, so it has its own bring-up firmware and boot check (`src/node_c/board_checks.*`, rules in `lib/p914_selftest`). A failed boot check keeps the node out of live operation: relay held off, heartbeat state 3.

### Node C board self-test

**Bring-up set-up** (env `node_c_bringup`): bare T-SIM7000G, USB only (no SIM, no 18650, nothing on the pins), plus three jumper wires: GPIO22 to GPIO21 (CAN), GPIO23 to GPIO34 (relay drive to relay feedback), GPIO32 to GPIO39 (GPS TX to the 12 V monitor ADC). Input-only pins 34 and 39 have no internal pulls, so the jumpers are how bring-up tests them.

| Check | Bring-up | Boot | Wokwi bring-up | What it catches |
|---|---|---|---|---|
| chip | yes | yes | yes | Not a dual-core classic ESP32 (prints the chip revision) |
| efuse | yes | | yes (fail shown as warn) | eFuse coding errors, bad MAC CRC |
| flash_size | yes | yes | yes | Under 4 MB |
| flash_rw | yes | | yes | Erase/write/read-back at both ends of the unused `spiffs` partition |
| psram_size, psram_rw | all free PSRAM, 4 patterns | 128 KiB, 2 patterns | 512 KiB | PSRAM missing, under 4 MB mapped, stuck bits, address faults |
| internal_ram, nvs | yes | yes | yes | Heap or SRAM faults, NVS faults |
| gpio | pulls and shorts on 18, 19, 23, 32, 33; jumper 23-34 | | skipped | Dead pulls, solder bridges, a broken relay drive or feedback pin |
| adc | GPIO 39 follows GPIO 32 | | yes (fail shown as warn) | A dead 12 V monitor input |
| can_loopback | yes | yes | yes (jumper) | Controller, GPIO 21/22, transceiver when fitted |
| can_bus | yes | | warns (no other node) | Our frame not acknowledged although other nodes are heard |
| modem | `AT` answered on GPIO 26/27 (power-key pulse if needed) | step 4 | skipped (no SIM7000G) | Dead modem, broken UART. Not one of the 16 board-check bits; printed on its own line, and a fail fails the bring-up |
| reset_history | yes | yes | yes | 3 crash, watchdog or brownout resets in a row block live mode |
| bringup_record | written | live mode | bench: skipped | Live mode needs a bring-up pass on this board |
| supply | | | | The car 12 V check arrives with the 12 V monitor and the low-battery rule (C13) in step 4 |

Bring-up pass is stored in Node C's NVS namespace `p914c` (`bringup_ver`).

### Build order (one change each, after approval)

1. **Step 1: bring-up and skeleton (built, PR #16):** envs, pins, bring-up firmware, boot check, heartbeat 0x703 (`node specific` 0xFF until step 4), relay held off, CI matrix.
2. **Step 2: GPS (built):** BN-220 driver (`src/node_c/gps_receiver.*`, pure logic in `lib/p914_gps`), 0x050 / 0x300 / 0x301, Wokwi GPS model `wokwi/chips/bn220.chip.*`. 0x301 sends `immobilizer_state` 0xFF (not available) until step 3.
3. **Step 3: immobilizer logic (built):** `lib/p914_immob`, relay output, ignition sense, relay feedback, hidden button, console commands, block pending on CAN (protocol 6). Tested in Wokwi and native with no modem. See [As built](#as-built-step-3).
4. **Step 4: modem and SMS:** SIM7000G power-up, registration, SMS receive and send, the passphrase (`secret set`) and SMS parts of `lib/p914_auth`, alerts as SMS, the car 12 V monitor and low-battery rule, 0x3F0 and the 0x703 signal byte (protocol bump).
5. **Later:** cloud upload, SD card use, any passive arming (choice C17).

## Testing: what Wokwi can and can't do

| Part | Wokwi | How we test it |
|---|---|---|
| Classic ESP32 | Yes (ESP32 DevKit board) | Wokwi |
| BN-220 GPS | No part exists | A custom chip model (like the MAX31855 one) that plays UBX messages, with sliders for speed and fix, and checks our setup messages |
| SIM7000G modem | **No** | Not simulated. In Wokwi a "fake modem" build reads SMS lines typed in the serial monitor (for example `sms +44... KILL 123456`) and prints replies, so the command and authentication flow can be tested end to end. The real modem is tested only on the bench, after the bring-up has passed |
| Ignition, relay, feedback, button | Yes | Slide switch (key) on GPIO 33 and the relay's COM, relay module (`pnp`: IN high = energized) on GPIO 23 whose NC contact feeds GPIO 34 (10k pull-up) and an orange "coil fed" LED, push button on GPIO 18 |
| CAN | Wokwi lists TWAI as partly supported on the classic ESP32, as on the S3. The GPIO 22-21 jumper runs the same self-test loopback as Node A, but James's first run (2026-12-15) echoed 0 of 4 frames, so `node_c_wokwi` reports it as a warning; the console line says whether the transmit was refused, never completed, or completed with nothing received | Wokwi where it works, then the bench (strict) |
| Passphrase check, confirmation, lockout, state machine, GPS parsing | n/a | `pio test -e native` |

Bench and car tests that only real hardware can do: modem registration and SMS on James's SIM and carrier, current draw while parked, relay timing at key-on (must open within 100 ms), GPS reception in the car, and EMI from the ignition.

## James's choices

Approved 2026-12-14: ticked items are decided (recommendation taken unless the line says otherwise).

**Relay and wiring**

- [x] **C1 What the relay interrupts.** Decided by James (2026-12-14): the ignition coil feed (coil +, which also powers the PerTronix Ignitor).
- [x] **C2 Relay coil supply.** Recommended: from the switched ignition line, so no battery drain while parked and no way for the relay to be on with the key off. Alternative: permanent 12 V.
- [x] **C3 Also block after a stall?** Recommended: no, block only at a fresh key-on. Alternative: also block when the key is on, the engine has stopped (local RPM sense on Node C, plus Node A's RPM as an extra condition) and the car is stationary for 10 s. Needs a second ignition input on Node C.
- [x] **C4 No GPS fix at key-on.** Recommended: block if the key was off for at least 2 minutes and the last good fix was stationary. Stricter alternative: only block with a fresh stationary fix (a car parked indoors without a fix could then still be started; the block stays pending).

**Authentication and commands**

- [x] **C5 Code type.** Decided by James (2026-12-14): a fixed passphrase that he chooses, set on the device over USB and stored only as a salted hash. Kept with it: allowed numbers, YES confirmation for every change, lockout. See the trade-off under Authentication.
- [x] **C5b One-time codes later?** Recommended: optional later change, adding authenticator-app codes on top of the passphrase.
- [ ] **C6 Allowed numbers.** Which phone numbers (up to 3)? They are stored on Node C only, entered over USB, never in the repo.
- [x] **C7 Lockout.** Recommended: 3 wrong passphrases or YES numbers lock remote commands for 1 hour, with an alert.
- [x] **C8 STATUS without the passphrase?** Recommended: yes, from allowed numbers only (it reveals the mode but not the location).
- [x] **C9 Protecting the secret.** Recommended: plain NVS during development; turn on ESP32 flash and NVS encryption before the car (one-way eFuse step, done once per board, separate PR).

**Alerts and local release**

- [x] **C10 Hidden release button with tap code.** Recommended: yes, so you are never stranded without signal (underground garage). Alternative: SMS and USB only.
- [x] **C11 Alerts.** Recommended: key turned on while Armed or Immobilized (at most one per 10 minutes), restart blocked, fault, lockout, boot after a power loss.

**Power and service**

- [ ] **C12 SIM and carrier.** To be decided by James (2026-12-14: not chosen yet; needed before step 4). Which country and carrier? The SIM must support Cat-M1 (or 2G) and SMS. Many IoT-only SIMs do not support SMS.
- [x] **C13 Low-battery rule.** Recommended: below 11.8 V for 5 minutes with the key off, the modem switches off (no remote commands) but the block still works at key-on. Back on above 12.6 V.
- [x] **C14 Board supply.** Recommended: no 18650 in the car; feed from an automotive buck converter, with the exact entry point (5 V input or battery terminals) chosen after the schematic check.
- [x] **C15 Tamper hint.** Recommended: an SMS after a boot that followed a power loss while Armed ("Node C lost power"), so a pulled fuse is noticed later. A backup battery for a real-time alert is out of scope.
- [x] **C16 SD card on Node C.** Recommended: unused for now (Node A is the black box).

**Scope**

- [x] **C17 Passive arming** (block every start unless your phone or a tag is present). Recommended: not now; possible later with Bluetooth.
- [x] **C18 Cloud upload.** Recommended: a later change, after SMS works.
- [x] **C19 Block pending on the dash.** Recommended: new mode 4 shown as a red lock with "!", so you can see a block is waiting.
- [x] **C20 Build order:** steps 1 to 4 as listed above.
