# P914 telemetry architecture v1

Decentralized telemetry and control for a 1972 Porsche 914 (2.34 L Type 4 flat-four, 103 mm bore, PerTronix Ignitor). Five ESP32 nodes share one 500 kbit/s CAN bus. Each CAN ID has exactly one sender, and every node can run alone: losing a node only loses that node's signals.

The message map is in [can_map.md](can_map.md). Coding rules are in [../CLAUDE.md](../CLAUDE.md).

## Decisions (approved 2026-12-14)

| # | Decision | Choice |
|---|---|---|
| 1 | Remote kill behaviour | Immobilizer only: block a restart, or cut only when RPM is 0 and GPS speed is under 3 km/h for 10 s |
| 2 | If Node C fails | The car still runs (relay de-energized = normal) |
| 3 | Frame model | Sensors write signals to a SignalStore; a frame table packs frames from signals |
| 4 | Flag convention | 0 = OK, 2 status bits per signal, not-available sentinels instead of 0 |
| 5 | SD logging | On Node A, as a full-bus black box |
| 6 | Extra analog inputs | ADS1115 on I2C for slow channels (fuel level, oil temp); CAN stays on GPIO 4/5 |
| 7 | RPM input pin | GPIO 21, so every ADC1 pin stays analog |
| 8 | Node B board | Keep the Waveshare 2.8C. It exposes only reserved pins, so Node B has its own exception: CAN on GPIO 19/20, LED data on GPIO 0 (approved 2026-12-14, schematic check before the build). See [node_b_ui.md](node_b_ui.md) |
| 9 | Knock sensing | Its own node, Node E (approved 2026-12-14), not Node A (no free GPIOs left) and not Node D (suspension, much later). Monitor only: it never changes timing. See [Node E](#node-e-knock-monitor) |

## Nodes

| Node | Hardware | Role |
|---|---|---|
| A: Engine bay | ESP32-S3-N16R8 (16 MB flash, 8 MB Octal PSRAM) | Engine and chassis sensors, fault detection, full-bus SD black box |
| B: Dash | Waveshare ESP32-S3-Touch-LCD-2.8C | LVGL 9 gauges (pinned version), 16-LED WS2812B shift light via RMT and SN74AHCT125N, alarm thresholds, receiver timeouts. UI spec: [node_b_ui.md](node_b_ui.md) |
| C: Cellular / GPS | LILYGO T-SIM7000G (classic ESP32) | GPS, 1 Hz time sync, low-rate cloud upload, immobilizer |
| D: Chassis (future) | ESP32-S3 | Suspension travel (LCR-18P-0175-C5-1A) |
| E: Knock monitor | ESP32-S3-N16R8 (same board as Node A) | TPIC8101 knock interface, two piezo knock sensors, its own ignition input |

All nodes use the shared `lib/p914_can` library so each layout is defined once.

## Safety and security

- Remote kill never stops a moving car (decision 1). It is decided locally on Node C; CAN carries only its status.
- SMS sender IDs can be spoofed. Remote commands need a changing code (counter plus shared secret, HOTP-style), a confirmation reply, and a lockout after 3 bad codes.
- CAN has no authentication. Nothing received over CAN may cut ignition or fuel.

## Electrical notes

- Power: 200 A latching master disconnect, single-point star ground, automotive buck converters. Size the TVS for alternator load dump and add reverse-polarity protection.
- RPM: coil negative or PerTronix output, then optocoupler (6N137 needs a 5 V supply; its open-collector output pulls up to 3.3 V) and a Schmitt trigger, giving a clean 3.3 V edge.
- Analog 0-5 V senders: divider about 10k/11k so 0-5.5 V maps to about 0-2.9 V, inside the S3 ADC range at 12 dB attenuation (confirm in the S3 datasheet). This leaves room to detect a sender stuck at its rail. Add a Schottky clamp to 3.3 V and an RC anti-alias filter.
- Ratiometric senders (MAP, TPS, pressures) are corrected using the measured 5 V sensor supply.
- Thermocouples: ungrounded Type-K probes on MAX31855K converters (3.3 V, one per probe), ferrites on the leads, a 10 nF capacitor across T+/T- at the chip as the data sheet suggests, Type-K extension wire all the way to the chip (any copper joint adds error), and a 10k pull-up on the shared MISO line (the firmware also turns on the pin's internal pull-up). Grounded or exposed-junction probes defeat the short-to-GND and short-to-VCC detection.
- CAN: SN65HVD230 or isolated CA-IS3050G; split termination (60 ohm + 4.7 nF + 60 ohm) at the two bus ends.

## Node A firmware

Sensors never touch CAN. They write signals; a frame table decides what goes on the bus and when. That lets one frame mix sensors (0x100 = RPM + TPS + MAP), lets a frame go out before all its sensors exist (missing ones read "not fitted"), and lets the logger see everything.

### Data flow

1. **Sensor drivers** (`src/sensors/`) implement `ISensor`: `name()`, `init()`, `pollIntervalMs()`, `sample(now_us, SignalStore&)`, `faults()`. ISRs and bus access stay inside the driver; SPI goes through the `SpiBus` wrapper (`src/spi_bus.*`).
2. **SignalStore** (`src/signal_store.*`): one slot per `SignalId` holding value, state and timestamp. A slot not written within its max age reads as stale; a slot with no sensor reads as not fitted.
3. **Frame table** (`src/frame_table.*`): a constant list of {CAN ID, period, pack function}. The scheduler packs due frames from the store and adds the sequence byte.
4. **Frame sink fan-out:** every frame goes to `can_bus` and to the logger queue. `canRxTask` pushes received frames to the logger too, with a direction flag.
5. **Logger** (`src/logger.*`): drains its queue into a buffer and writes to SD in large chunks, candump text format, one file per boot.

The sensor registry, SignalStore and frame scheduler all run in the one sensor task, so they need no locks. The only cross-context sharing is ISR to driver (spinlock) and producers to the logger (queue).

### Tasks

| Task | Priority | Period | Job |
|---|---|---|---|
| can_rx | 5 | blocks, 100 ms timeout | Receive, decode, push to logger, rate-limited console summary |
| can_health | 4 | 50 ms | Bus-off recovery with backoff and cap, counters |
| sensors | 3 | 10 ms | Registry sample, then frame scheduler |
| logger | 1 | 100 ms or on queue fill | SD writes, flush every 1-2 s, file rotation |
| console | 1 | 50 ms | Serial commands: installed sensors, calibration (writes NVS) |

Every task subscribes to the task watchdog and feeds it once per loop. Producers never block on the logger: if its queue is full they drop the frame and count it.

### Pin map (DevKitC-1 N16R8)

| GPIO | Use | Notes |
|---|---|---|
| 1 | Oil pressure | ADC1 |
| 2 | Fuel pressure | ADC1 |
| 4 / 5 | CAN TX / RX | Existing, tested |
| 6 | Wideband AFR | ADC1 |
| 7 | MAP | ADC1 |
| 8 | TPS | ADC1 |
| 9 | Battery voltage | ADC1, divider |
| 10 | 5 V sensor supply monitor | ADC1, ratiometric correction |
| 11 / 12 / 13 | SPI2 MOSI / SCK / MISO | Thermocouple bus (MISO pulled up; MOSI unused by the MAX31855) |
| 14 / 15 / 16 | CS CHT1 / CHT2 / EGT1 | MAX31855K, one per probe |
| 17 / 18 | I2C SDA / SCL | ADS1115 (fuel level, oil temp, 2 spare), future baro or IMU |
| 21 | RPM input | Digital only |
| 39 / 40 / 41 / 42 | SPI3 SCK / MOSI / MISO / CS | SD card on its own bus |
| 47 | Ignition sense | Lets the logger close files at key-off |
| 38, 48 | Avoid | On-board RGB LED, depending on board revision |

Reserved, never assign: 0, 3, 45, 46 (strapping), 19/20 (USB), 26-32 (flash), 33-37 (Octal PSRAM), 43/44 (UART0 console). This plan uses every free S3 pin, so further inputs go on I2C or SPI expanders.

### Analog senders

Every 0-5 V sender uses the same `AnalogSensor` class (`src/sensors/analog_sensor.*`); the channels are rows in `src/analog_channels.cpp` and the sender curves are `cfg::k*Sender` in `config.h`. The maths is pure code in `lib/p914_analog`.

| Channel | GPIO | Default sender | Ratiometric | Rate | Frame |
|---|---|---|---|---|---|
| 5 V sensor supply | 10 | 10k/11k divider, 4.75-5.25 V | no | 20 Hz | none (internal) |
| TPS | 8 | 0.5-4.5 V = 0-100 % | yes | 50 Hz | 0x100 |
| MAP | 7 | 0.5-4.5 V = 10-105 kPa (1 bar) | yes | 50 Hz | 0x100 |
| Oil pressure | 1 | 0.5-4.5 V = 0-100 psi | yes | 20 Hz | 0x102 |
| Fuel pressure | 2 | 0.5-4.5 V = 0-15 psi (carburettors, 2.5-2.8 psi) | yes | 20 Hz | 0x102 |
| Wideband AFR | 6 | controller output 0-5 V = 10-20 AFR | no | 20 Hz | 0x102 |
| Battery | 9 | divider x6 | no | 5 Hz | 0x104 |

Each sample averages 4 ADC readings (11 dB attenuation, calibrated mV), takes off the divider, corrects ratiometric senders with the measured 5 V supply (nominal 5.000 V when that channel is not installed or faulty), applies the sender curve and the NVS calibration (value x scale + offset; scale 0.5-2, offset at most a quarter of the span), then checks:

- below the sender's floor: fault, open circuit (the wideband AFR reads not ready instead for the first 60 s after boot, while its controller holds 0 V);
- at the 5 V rail: fault, short circuit;
- calibrated value outside its plausible range: fault, out of range (value still sent);
- otherwise OK, clamped to the sender range and smoothed (EMA).

A fault resets the filter, so a recovered sender reads its true value at once.

### Thermocouples

CHT1, CHT2 and EGT1 each use a Type-K probe on its own MAX31855K, all on the thermocouple SPI bus (SPI2: SCK 12, MISO 13, MOSI 11 kept for the bus; chip selects 14, 15, 16). One `ThermocoupleSensor` class (`src/sensors/thermocouple_sensor.*`) runs per row of `src/thermo_channels.cpp`; limits are `cfg::kChtSensor` / `cfg::kEgtSensor`; the maths is pure code in `lib/p914_thermo`. The bus is used only through `SpiBus` (`src/spi_bus.*`), which holds a mutex with a 5 ms timeout. The SD card will get its own `SpiBus` on SPI3 (GPIO 39-42), so a slow card write never delays a temperature read.

Why the MAX31855K and not the MAX31856: it is read-only (one 32-bit read, nothing to configure, nothing to get wrong at boot), it reports open probe, short to GND and short to VCC as separate bits, and Type K is all we use. The MAX31856 would add other probe types and better filtering we do not need. MOSI stays assigned so a MAX31856 could still be fitted later with a driver change.

| Channel | CS GPIO | Plausible range | Rate | Frame |
|---|---|---|---|---|
| CHT1 | 14 | -40 to 350 C | 5 Hz | 0x103 |
| CHT2 | 15 | -40 to 350 C | 5 Hz | 0x103 |
| EGT1 | 16 | -40 to 1100 C | 5 Hz | 0x103 |

Each sample (5 Hz, because a read aborts the chip's 100 ms conversion) reads the 32-bit word, then:

- reserved bits set or a fault flag that disagrees with its fault bits (for example 0xFFFFFFFF, which a missing chip gives on the pulled-up MISO), or the bus busy for 5 ms: no response (comm error); an all-zero word for 5 s in a row (MISO stuck low) counts too;
- probe open: open circuit; probe shorted to GND or to VCC: short circuit;
- chip temperature outside -40 to 125 C: out of range (its cold-junction compensation is no longer trusted);
- calibrated value (x scale + offset, NVS; scale 0.8-1.2, offset at most 50 C) outside the plausible range: out of range, value still sent;
- otherwise OK, smoothed (EMA).

A bad read is reported only after 3 in a row (0.6 s); until then the last good value stays, so a single ignition spike never shows on the dash. Probe faults go on the bus as 0x7FFF with state fault, never as a temperature. Every bad read is counted, and the 0x1F0 thermocouple records carry the chip fault, the chip temperature and that count. A fault resets the filter, so a recovered probe reads its true value at once.

In Wokwi each chip is a custom chip model (`wokwi/chips/max31855.chip.*`, Wokwi has no MAX31855 part) with sliders for probe temperature, chip temperature and fault. Only the real board can check: the MAX31855's real timing on our SPI settings, accuracy against a reference thermometer (and the linearity error of the chip at EGT temperatures, which `cal` can trim), noise from the ignition on the probe leads (watch `bad_reads`), and whether the real chip detects shorts with our probes and wiring.

### Cross-cutting services

- **Watchdog and reset reason:** task watchdog on all tasks; `esp_reset_reason()` and a boot counter go in the heartbeat and the log header.
- **Settings** (`src/settings.*`): defaults stay in `config.h`; a versioned blob in NVS (Arduino `Preferences`, key `settings`) overrides them. Write NVS only when a value changes. It holds an installed flag per sensor channel (bits in [can_map.md](can_map.md), 0x1F0 index 0xFD) and an offset and scale per analog and thermocouple channel (settings version 2; a version 1 blob from before the thermocouples is migrated, keeping its installed flags and analog calibration). A channel that is not installed is sent as not fitted and never counts as a fault. A fresh board has only RPM installed. For now the serial console changes them (`install`, `cal`); later the dash Sensors screen will send the same change over CAN (see [node_b_ui.md](node_b_ui.md)). The console task writes, the sensor task reads, under a spinlock.
- **SD logging:** SPI mode, because Wokwi only simulates SPI SD cards and the data rate is a few KB/s. Use a bare 3.3 V socket, not a 5 V module with a level shifter.
- **Time:** wall-clock time comes from Node C's 0x050 frame once GPS has a fix; until then logs use uptime and the file header says so.
- **Key-off:** ignition sense plus a hold-up supply (supercap or latching regulator) so the logger can flush and close. Until then, flushing every 1-2 s limits the loss.
- **OTA:** Wi-Fi OTA in the garage later; keep a two-slot app partition table.
- **Board self-test (hardware gate):** see the next section.
- **Tests:** `[env:native]` unit tests for `lib/p914_can`, `lib/p914_rpm`, `lib/p914_selftest`, `lib/p914_analog`, `lib/p914_thermo`, `lib/p914_dash`, `lib/p914_knock` and other pure math (scaling, packing).
- **Console:** rate-limited summaries only.

### Board self-test (hardware gate)

Required by CLAUDE.md before any real board is used. Two parts share the checks in `src/board_checks.*`; every pass/fail rule is pure code in `lib/p914_selftest` with native tests.

1. **Bring-up firmware** (`src/bringup/`, PlatformIO env `bringup`). Flash it first on every new board, after any repair, and before moving a board to the car. Bare board: USB plus one GPIO4-GPIO5 jumper (or the CAN transceiver). It prints a PASS/FAIL line per check and writes the result to NVS (`bringup_ver`). `bringup_wokwi` is the same firmware for the simulator (`wokwi/bringup/`); it skips what Wokwi cannot model and never records a pass.
2. **Boot check** in the main firmware, every boot, before CAN and the sensors start (about a second in Wokwi, much less on hardware).

| Check | Bring-up | Boot | Wokwi | What it catches |
|---|---|---|---|---|
| chip | yes | yes | yes | Wrong chip, single-core part |
| efuse | yes | | yes (fail shown as warn) | eFuse block 0 coding errors, bad MAC CRC |
| flash_size | yes | yes | yes | Flash ID read fails or smaller than 16 MB (counterfeit or wrong module) |
| flash_rw | yes | | yes | Erase/write/read-back of 4 sectors at each end of the unused `spiffs` partition |
| psram_size | yes | yes | yes | PSRAM missing or under 8 MB |
| psram_rw | all free PSRAM, 4 patterns | 256 KiB, 2 patterns | 1 MiB | Stuck bits, address faults, bridged data lines |
| internal_ram | yes | yes | yes | Heap corruption, internal SRAM faults |
| nvs | write/read/erase | boot counter saved | yes | NVS partition or flash faults |
| gpio | yes | | no, real board only | Pins that do not follow their pulls, solder bridges between planned pins |
| adc | yes | | no, real board only | ADC1 inputs that do not read their own pull-down and pull-up |
| can_loopback | yes | yes | yes (jumper) | Controller, GPIO 4/5 and, when fitted, the transceiver: frames sent in self-test mode must echo back intact |
| can_bus | yes | | warns (no other node) | Our frame not acknowledged although other nodes are heard (broken TX path) |
| supply_batt, supply_5v | when installed | when installed | no | Run only while the battery or 5 V supply channel is installed (NVS settings). Battery outside 10.5-16 V warns (a weak battery or a cranking dip is not a board defect); 5 V rail outside 4.75-5.25 V or an open divider fails |
| reset_history | yes | yes | yes | 3 crash, watchdog or brownout resets in a row block live mode; 1-2 warn. The brownout detector stays on and NVS counts every brownout |
| bringup_record | written | live mode | bench: skipped | In live mode (`kCanSelfTestLoopback` false) the board must have a bring-up pass |

A failed boot check blocks live operation: no sensors start, only the heartbeat (`node_state` 3) and 0x1F0 are sent, with the board check record (index 0xFE) saying which checks failed, and the console repeats the reason every 5 s. If the CAN loopback failed the node stays off the bus. A warning sets `node_state` 2 (degraded) and the node runs.

Not covered yet: real-bus timing and EMI can only be judged in the car, through the CAN error counters, the reset history and the brownout count.

## Node E: knock monitor

Knock (detonation) makes the cylinder ring at its first circumferential resonance. A piezo knock sensor on the engine hears it; a TPIC8101 filters, rectifies and integrates the sensor signal inside a short window after each spark, and Node E compares each result with what that engine normally sounds like at that speed. Node E only reports: nothing on it, and nothing it sends, changes timing or cuts anything.

### Why its own node

Node A's pin plan uses every free GPIO, and knock needs at least two more (chip select and INT/HOLD) with exact timing from the ignition signal. A second DevKitC-1 N16R8 costs about $15, runs the same bring-up firmware and boot check unchanged, keeps the knock timing away from SD writes and other SPI traffic, and lets knock be built and tested on its own. Node D stays the future suspension node.

### Hardware

| Part | Choice | Notes |
|---|---|---|
| Board | ESP32-S3 DevKitC-1 N16R8 | Same as Node A, same `bringup` firmware first |
| Knock sensors | 2 x Bosch broadband piezo, 0 261 231 006 type | One per bank: bank 1 = cylinders 1-2, bank 2 = cylinders 3-4. M8 bolt to a flat, solid, bare-metal spot on the case near each pair (about 20 Nm, no washer). Shielded twisted pair, shield grounded at Node E only |
| Knock interface | TPIC8101 (5 V) | Use the data sheet's application circuit for the sensor inputs. The ESP32 drives its XIN with 8 MHz from LEDC, so no crystal |
| Level shifting | 74HCT245 (5 V) for SCK, SI, CS, INT/HOLD and XIN; 10k/20k divider on SO | The TPIC8101 is a 5 V part and the ESP32 is not 5 V tolerant |
| Ignition input | Optocoupler and Schmitt trigger, the same circuit as Node A's RPM input | Its own opto on the coil signal, so the two nodes share no ground through it |
| CAN | SN65HVD230 | Like every node |

Pins (`pins::knock_node` in `src/pins.h`), all from Node A's bring-up list so the same bring-up firmware tests a Node E board:

| GPIO | Use |
|---|---|
| 4 / 5 | CAN TX / RX |
| 21 | Ignition (spark) pulse |
| 11 / 12 / 13 | SPI2 MOSI (TPIC SI) / SCK / MISO (TPIC SO) |
| 14 | TPIC8101 CS |
| 15 | TPIC8101 INT/HOLD (high = listening window) |
| 16 | TPIC8101 XIN, 8 MHz |

### How it works

1. The ignition ISR (GPIO 21) records the spark time with the RPM edge logic from `lib/p914_rpm` (glitch rejection, stopped after 250 ms) and wakes the knock task. It does nothing else.
2. The knock task (priority 6) reads the previous window's 10-bit result from the TPIC8101 and, in the same SPI exchange, selects the sensor and integrator time constant for the next window. Banks alternate spark by spark (a bank that is not fitted is skipped).
3. It hands the result to `knock::Monitor` (`lib/p914_knock`, pure code, native tests), then arms the next window on INT/HOLD with the RMT peripheral: low until `start` crank degrees after the spark, high until `end` degrees. The degrees are converted with the current spark period, so the window follows the engine speed. A window that would open in under 100 us, or that is still open at the next spark, is skipped and counted.
4. Each bank learns its background noise separately in 500 rpm bins (8 readings to learn a bin, then a slow filter that knock readings never raise). A reading at or above `threshold x background` is a knock event. The knock level is: knock = any event in the last second; heavy = at least 3 events a second for 2 seconds, cleared after 1 second below that.
5. A frame task sends 0x110 (20 Hz: loudest ratio per bank in the last 50 ms, event counters, level, threshold, status), 0x111 (2 Hz: backgrounds, rpm, diagnostic bits) and the heartbeat 0x705. See [can_map.md](can_map.md).

| Setting | Default | Console | Why |
|---|---|---|---|
| Sensors fitted | both | `install 1 off` | |
| Window | 20-80 crank degrees after the spark | `window 20 80` | Knock happens after TDC; the spark leads TDC by roughly 10-35 degrees |
| Band-pass | 5.48 kHz | `filter 5.48` or `bore 103` | f = 1.841 x c / (pi x bore), c = 950 m/s: about 5.4 kHz for a 103 mm bore; 5.48 kHz is the nearest chip setting |
| Gain | 1.0 | `gain 1.0` | Raise it if quiet readings sit near zero, lower it if loud ones hit 1023 |
| Threshold | 2.0 x background | `threshold 2.0` | |
| Monitoring range | 1500-7000 rpm | `rpm 1500 7000` | Below 1500 there is little load; above 7000 the window gets very short |
| Integrator time constant | from the window length | automatic | TC = window / (2 x pi x 5 V) |

Settings are checked (window inside 0-170 degrees and at least 10 long, threshold 1.2-10, rpm 1000-9000, gain 0.111-2, filter 1.2-20 kHz), saved in NVS (key `knock`) and used at once.

### Faults

| Fault | How it is found | What is sent |
|---|---|---|
| Chip not answering | No 0x8E echo to the advanced-mode command at init and every second, or 3 bad reads in a row | Both banks fault, 0x111 bit 0. Retried every 2 s |
| Sensor silent (wire off, sensor dead) | 100 readings in a row below 4 counts | That bank fault, 0x111 bit 1 or 2 |
| Window missed | Task too late, or a window still open at the next spark | 0x111 bit 3, counted |
| Clock or RMT did not start | Driver start-up | Node degraded, 0x111 bit 6 |
| Board check failed | Boot check, as on Node A | Heartbeat state 3 only, knock monitor not started |

A bank that is fitted reads stale (not ready) while the engine is stopped, outside the rpm range or while its current rpm bin is still learning.

### Limits

- It reports which side knocked, not which cylinder: that needs a cylinder 1 (cam) reference.
- The window is placed from the spark, not from TDC, so it moves with ignition advance. 20-80 degrees after the spark covers the usual knock angles across the advance range.
- The filter frequency, gain, window and threshold are starting values: they get tuned in the car from logged 0x110/0x111 data.
- In Wokwi the TPIC8101 is a custom chip model (`wokwi/chips/tpic8101.chip.*`) whose results come from sliders. It checks the SPI protocol, the window timing, detection, levels, faults and frames, but not the filter, gain, real engine noise or sensor mounting.

## Implementation status

| Part | Status |
|---|---|
| esp_twai CAN driver, bus-off backoff, loopback self-test | Done (PR 1) |
| `lib/p914_can`, SignalStore, sensor registry (v1 interface), frame table, common heartbeat, 0x1F0 node health, task watchdog, boot counter, native tests, `docs/p914.dbc` | Done (foundation change, Prompt 2a) |
| RPM sensor on GPIO 21 (ISR period method, glitch rejection, stopped timeout, over-rev fault), pure math in `lib/p914_rpm` with native tests, Wokwi 100 Hz clock | Done (Prompt 2b) |
| Board self-test: bring-up firmware (`env:bringup`, `env:bringup_wokwi`) plus boot check that blocks live operation, `lib/p914_selftest` with native tests, 0x1F0 board check record (protocol 2) | Done (hardware gate). Supply checks run once the battery / 5 V channels are installed |
| Analog senders: one `AnalogSensor` class for oil and fuel pressure, MAP, TPS, wideband AFR, battery and the 5 V supply; maths in `lib/p914_analog` with native tests; NVS settings (installed flags, calibration); serial console; 0x102, 0x104 and the 0x1F0 sensor setup record (protocol 3); one Wokwi slider per channel | Done (analog sensors change) |
| Thermocouples: one `ThermocoupleSensor` class for CHT1, CHT2 and EGT1 on MAX31855K, `SpiBus` wrapper, maths in `lib/p914_thermo` with native tests, 0x103 on the bus, 0x1F0 thermocouple records (protocol 4), installed switches and calibration (settings version 2), Wokwi custom chip model | Done (thermocouples change). Real-board checks listed under Thermocouples |
| SD logger, ADS1115, CAN "set sensor installed" command (with Node B) | Later, one per change |
| Node B dash UI spec ([node_b_ui.md](node_b_ui.md)) | Approved 2026-12-14; five screens and security icon added the same day |
| Node B logic: `lib/p914_dash` (store, alerts, shift light, security icon, units) with native tests | Done; display code after the board self-test |
| Node E knock monitor: `env:knock` / `env:knock_wokwi`, TPIC8101 driver, ignition input, RMT window, `lib/p914_knock` with native tests, 0x110 / 0x111 / 0x705 (protocol 5), console settings in NVS, Wokwi chip model | Built (knock change, M9). Real-board and in-car tuning still to do |
| Dash: knock bars, KNOCK / HEAVY KNOCK alerts, peaks | Next (M9), in `lib/p914_dash` |
