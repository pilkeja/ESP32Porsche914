# P914 telemetry architecture v1

Decentralized telemetry and control for a 1972 Porsche 914 (2.34 L Type 4 flat-four, 103 mm bore, PerTronix Ignitor). Six ESP32 nodes share one 500 kbit/s CAN bus. Each CAN ID has exactly one sender, and every node can run alone: losing a node only loses that node's signals.

The message map is in [can_map.md](can_map.md). Coding rules are in [../CLAUDE.md](../CLAUDE.md).

## Decisions (approved 2026-12-14)

| # | Decision | Choice |
|---|---|---|
| 1 | Remote kill behaviour | Immobilizer only: block a restart at a fresh key-on. Since 2026-12-16 the car counts as stationary after the key has been off for 2 minutes (Node C's own input, no GPS, no CAN) |
| 2 | If Node C fails | The car still runs (relay de-energized = normal) |
| 3 | Frame model | Sensors write signals to a SignalStore; a frame table packs frames from signals |
| 4 | Flag convention | 0 = OK, 2 status bits per signal, not-available sentinels instead of 0 |
| 5 | SD logging | On Node A, as a full-bus black box |
| 6 | Extra analog inputs | ADS1115 on I2C for slow channels (fuel level, oil temp); CAN stays on GPIO 4/5 |
| 7 | RPM input pin | GPIO 21, so every ADC1 pin stays analog |
| 8 | Node B board | Keep the Waveshare 2.8C. It exposes only reserved pins, so Node B has its own exception: CAN on GPIO 19/20 (approved 2026-12-14). Its GPIO 0 cannot drive the shift LEDs (capacitor on the pin), so Node C does (2026-12-24). See [node_b_ui.md](node_b_ui.md) |
| 9 | Knock sensing | Its own node, Node E (approved 2026-12-14), not Node A (no free GPIOs left) and not Node D (suspension, much later). Monitor only: it never changes timing. See [Node E](#node-e-knock-monitor) |
| 10 | Security board | LILYGO T-SIM7080G (ESP32-S3, LTE-M / NB-IoT, own GNSS) in its own hidden module (James, 2026-12-16). Its GNSS is used only for `LOCATE` and the parked position. See [node_c.md](node_c.md#the-2026-12-16-rework) |
| 11 | Telemetry GPS | BN-220 on its own small node, Node F (James, 2026-12-16), not on Node C, A, B or E. See [node_f_gps.md](node_f_gps.md) |

## Nodes

| Node | Hardware | Role |
|---|---|---|
| A: Engine | ESP32-S3-N16R8 (16 MB flash, 8 MB Octal PSRAM) | Engine and chassis sensors, fault detection, full-bus SD black box |
| B: Dash | Waveshare ESP32-S3-Touch-LCD-2.8C | LVGL 9 gauges (pinned version), shift light settings (the strip is on Node C), alarm thresholds, receiver timeouts. UI spec: [node_b_ui.md](node_b_ui.md) |
| C: Security | LILYGO T-SIM7080G (ESP32-S3, SIM7080G modem with GNSS); steps 1-3 were built on the T-SIM7000G (classic ESP32) | Cellular SMS, remote immobilizer, `LOCATE`, low-rate cloud upload. Spec (approved 2026-12-14, reworked 2026-12-16): [node_c.md](node_c.md) |
| D: Chassis (future) | ESP32-S3 | Suspension travel (LCR-18P-0175-C5-1A) |
| E: Knock monitor | ESP32-S3-N16R8 (same board as Node A) | TPIC8101 knock interface, two piezo knock sensors, its own ignition input |
| F: GPS | ESP32-S3-N16R8 (same board as Node A) | BN-220 GPS: 0x050 time, 0x300 position, 0x301 speed. Spec: [node_f_gps.md](node_f_gps.md) |

All nodes use the shared `lib/p914_can` library so each layout is defined once.

**Where the nodes are fitted (James, 2026-12-26).** Nodes A, E and F go inside the cabin, on the firewall; the dash (Node B) is under the dash, about 4 ft (1.2 m) of cable from the 5 V block on the firewall. From there the runs to the engine sensors are shorter than from the trunk, there is room, the fused 12 V is within reach and the star ground already runs through the cabin to the dash. The GPS antenna is inside the cabin too, which is much easier than in the trunk, and every board is easy to reach and test. Consequences: the runs between A, E and F are short, and the dash gets a 4 ft run of CAN and 5 V; the long wires are the sensor wires, which go through the firewall to the boards (thermocouple extension wire, the senders and the knock cable); the boards are out of the engine bay's heat. See [supply_board.md](supply_board.md#where-the-nodes-sit).

## Safety and security

- Remote kill never stops a moving car (decision 1). It is decided locally on Node C; CAN carries only its status.
- SMS sender IDs can be spoofed. Remote commands need allow-listed numbers, a passphrase (James's choice 2026-12-14, stored only as a salted hash on Node C), a confirmation reply carrying a fresh random number, and a lockout after 3 bad tries. See [node_c.md](node_c.md#authentication).
- CAN has no authentication. Nothing received over CAN may cut ignition or fuel.

## Electrical notes

- Power: 200 A latching master disconnect, single-point star ground, automotive buck converters. Size the TVS for alternator load dump and add reverse-polarity protection.
- RPM: coil negative or PerTronix output, then optocoupler (6N137 needs a 5 V supply; its open-collector output pulls up to 3.3 V) and a Schmitt trigger, giving a clean 3.3 V edge.
- Analog 0-5 V senders: divider about 10k/11k so 0-5.5 V maps to about 0-2.9 V, inside the S3 ADC range at 12 dB attenuation (confirm in the S3 datasheet). This leaves room to detect a sender stuck at its rail. Add a Schottky clamp to 3.3 V and an RC anti-alias filter.
- Ratiometric senders (MAP, TPS, pressures) are corrected using the measured 5 V sensor supply.
- Thermocouples (the probe wire now runs through the firewall to the board in the cabin): ungrounded Type-K probes on MAX31855K converters (3.3 V, one per probe), ferrites on the leads, a 10 nF capacitor across T+/T- at the chip as the data sheet suggests, Type-K extension wire all the way to the chip (any copper joint adds error), and a 10k pull-up on the shared MISO line (the firmware also turns on the pin's internal pull-up). Grounded or exposed-junction probes defeat the short-to-GND and short-to-VCC detection.
- CAN: SN65HVD230 or isolated CA-IS3050G; split termination (60 ohm + 4.7 nF + 60 ohm) at the two bus ends.

## Node A firmware

Sensors never touch CAN. They write signals; a frame table decides what goes on the bus and when. That lets one frame mix sensors (0x100 = RPM + TPS + MAP), lets a frame go out before all its sensors exist (missing ones read "not fitted"), and lets the logger see everything.

### Data flow

1. **Sensor drivers** (`src/node_a/sensors/`) implement `ISensor`: `name()`, `init()`, `pollIntervalMs()`, `sample(now_us, SignalStore&)`, `faults()`. ISRs and bus access stay inside the driver; SPI goes through the `SpiBus` wrapper (`src/node_a/spi_bus.*`), I2C through `I2cBus` (`src/node_a/i2c_bus.*`).
2. **SignalStore** (`src/node_a/signal_store.*`): one slot per `SignalId` holding value, state and timestamp. A slot not written within its max age reads as stale; a slot with no sensor reads as not fitted.
3. **Frame table** (`src/node_a/frame_table.*`): a constant list of {CAN ID, period, pack function}. The scheduler packs due frames from the store and adds the sequence byte.
4. **Frame sink fan-out:** every frame goes to `can_bus` and to the logger queue. `canRxTask` pushes received frames to the logger too, with a direction flag.
5. **Logger** (`src/node_a/logger.*`): drains its queue into a buffer and writes to SD in large chunks, candump text format, one file per boot. See "SD card logger" below.

The sensor registry, SignalStore and frame scheduler all run in the one sensor task, so they need no locks. The only cross-context sharing is ISR to driver (spinlock) and producers to the logger (queue).

### Tasks

| Task | Priority | Period | Job |
|---|---|---|---|
| can_rx | 5 | blocks, 100 ms timeout | Receive, decode, push to logger, queue commands for Node A, rate-limited console summary |
| can_health | 4 | 50 ms | Bus-off recovery with backoff and cap, counters |
| sensors | 3 | 10 ms | Registry sample, then frame scheduler |
| logger | 1 | 100 ms | SD writes in 4 KiB chunks, fsync every 1 s, file rotation, card retry |
| console | 1 | 50 ms | Serial commands: installed sensors, calibration (writes NVS); carries out queued CAN commands (dash "set installed") and replies on 0x681 |
| garage | 1 | 100 ms | Garage Wi-Fi session rules; starts and stops the radio and the web page ([wifi_service.md](wifi_service.md)). The web page itself runs in ESP-IDF's HTTP server task (priority 1) only while a session is open |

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
| 12 / 13 | SPI2 SCK / MISO | Thermocouple bus (MISO pulled up; no MOSI pin, the MAX31855 only sends) |
| 14 / 15 / 16 / 11 | CS CHT1 / CHT2 / EGT1 / EGT2 | MAX31855K, one per probe. EGT2 (cylinders 3&4) uses GPIO 11, the old unused MOSI pin |
| 17 / 18 | I2C SDA / SCL | ADS1115 at 0x48 (fuel level, oil temp, transmission temp, pull-up rail), BME280 at 0x76 (air pressure, temperature, humidity; found by itself, see "Air sensor and fuel blend"), INA226 at 0x40 (12 V feed volts and amps; found by itself, see "Supply monitor (INA226)"), future IMU |
| 21 | RPM input | Digital only |
| 39 / 40 / 41 / 42 | SPI3 SCK / MOSI / MISO / CS | SD card on its own bus |
| 47 | Ignition sense | Opto output, low = key on: closes the log at key-off, garage key rule |
| 38, 48 | Avoid | On-board RGB LED, depending on board revision |

Reserved, never assign: 0, 3, 45, 46 (strapping), 19/20 (USB), 26-32 (flash), 33-37 (Octal PSRAM), 43/44 (UART0 console). This plan uses every free S3 pin, so further inputs go on I2C or SPI expanders.

### The physical board (Node A and Node E)

<img src="graphics/node-a-board.jpeg" alt="ESP32-S3-N16R8 dev board, top side" width="300">

A DevKitC-1 clone with the ESP32-S3-N16R8 module (16 MB flash, 8 MB Octal PSRAM), two USB-C sockets, RST and BOOT buttons, a 1117-type 3.3 V LDO and a WS2812 RGB LED. Clones differ by batch, so check these on each new board before the bring-up firmware:

- **USB sockets.** One goes through the on-board USB-to-serial chip to UART0 (GPIO 43/44); the other is the S3's native USB (GPIO 19/20). The labels (COM/UART and USB/OTG) are usually on the underside. With `ARDUINO_USB_CDC_ON_BOOT=0` (all our S3 envs) the console prints only on UART0, so flash and monitor through the **UART** socket. The native socket can flash, but shows no console.
- **RGB LED.** Data on GPIO 48 or 38 depending on the revision, often through an "RGB" solder jumper that must be bridged before it lights. We never use the LED, so leave the jumper open; GPIO 38 and 48 stay avoided either way.
- **IN-OUT jumper.** Bridging it lets the native USB socket supply 5 V (USB host/OTG). We don't use host mode: leave it open.
- **3.3 V regulator.** The 1117 LDO powers the module and everything on the 3V3 pins. Wi-Fi peaks can draw several hundred mA, so in the car, feed 5 V into 5Vin from the automotive buck converter (Electrical notes) and keep 3V3 loads (sensor chips, transceiver) small.
- **Stuck board.** If a flash fails or the board boot-loops: hold BOOT, tap RST, release BOOT. The S3 then waits in download mode on either socket.
- **Strapping and PSRAM pins.** 0, 3, 45, 46 and 35-37 come out on the headers but are on the reserved list above. Nothing may be wired to them.

### Analog senders

Every 0-5 V sender uses the same `AnalogSensor` class (`src/node_a/sensors/analog_sensor.*`); the channels are rows in `src/node_a/analog_channels.cpp` and the sender curves are `cfg::k*Sender` in `config.h`. The maths is pure code in `lib/p914_analog`.

| Channel | GPIO | Default sender | Ratiometric | Rate | Frame |
|---|---|---|---|---|---|
| 5 V sensor supply | 10 | 10k/11k divider, 4.75-5.25 V | no | 20 Hz | none (internal) |
| TPS | 8 | 0.5-4.5 V = 0-100 % | yes | 50 Hz | 0x100 |
| MAP | 7 | 0.5-4.5 V = 10-105 kPa (1 bar) | yes | 50 Hz | 0x100 |
| Oil pressure | 1 | 0.5-4.5 V = 0-100 psi | yes | 20 Hz | 0x102 |
| Fuel pressure | 2 | 0.5-4.5 V = 0-15 psi (carburettors, 2.5-2.8 psi) | yes | 20 Hz | 0x102 |
| Wideband AFR | 6 | controller output 0-5 V = 10-20 AFR | no | 20 Hz | 0x102 |
| Battery | 9 | divider x6 | no | 5 Hz | 0x104 |

In Wokwi the slider defaults in `wokwi/node_a/diagram.json` are set from readings measured in the simulator, not from value/1023 x 3.3 V: Wokwi's ESP32-S3 ADC, through the core's calibrated `analogReadMilliVolts()`, reads about 12-18 % above that line (roughly pin mV = 3.6 x slider value + 40). The first defaults assumed the straight line, so every channel read high and the 5 V supply (about 5.6 V) sat in fault, which also switched the ratiometric correction off; the values were the same on every restart because nobody had moved a slider. The firmware was right; only the diagram changed. Real hardware uses its own eFuse ADC calibration and is not affected.

Each sample averages 4 ADC readings (11 dB attenuation, calibrated mV), takes off the divider, corrects ratiometric senders with the measured 5 V supply (nominal 5.000 V when that channel is not installed or faulty), applies the sender curve and the NVS calibration (value x scale + offset; scale 0.5-2, offset at most a quarter of the span), then checks:

- below the sender's floor: fault, open circuit (the wideband AFR reads not ready instead for the first 60 s after boot, while its controller holds 0 V);
- at the 5 V rail: fault, short circuit;
- calibrated value outside its plausible range: fault, out of range (value still sent);
- otherwise OK, clamped to the sender range and smoothed (EMA).

A fault resets the filter, so a recovered sender reads its true value at once.

### Thermocouples

CHT1, CHT2, EGT1 (exhaust, cylinders 1&2) and EGT2 (exhaust, cylinders 3&4) each use a Type-K probe on its own MAX31855K, all on the thermocouple SPI bus (SPI2: SCK 12, MISO 13, no MOSI; chip selects 14, 15, 16 and 11). One `ThermocoupleSensor` class (`src/node_a/sensors/thermocouple_sensor.*`) runs per row of `src/node_a/thermo_channels.cpp`; limits are `cfg::kChtSensor` / `cfg::kEgtSensor`; the maths is pure code in `lib/p914_thermo`. The bus is used only through `SpiBus` (`src/node_a/spi_bus.*`), which holds a mutex with a 5 ms timeout. The SD card has its own `SpiBus` on SPI3 (GPIO 39-42), so a slow card write never delays a temperature read.

Why the MAX31855K and not the MAX31856: it is read-only (one 32-bit read, nothing to configure, nothing to get wrong at boot), it reports open probe, short to GND and short to VCC as separate bits, and Type K is all we use. The MAX31856 would add other probe types and better filtering we do not need.  The bus has no MOSI pin (James approved using GPIO 11 for the fourth chip select, 2026-12-21, because this plan uses every free S3 pin), so a MAX31856 or any other SPI part that needs MOSI could no longer join this bus.

| Channel | CS GPIO | Plausible range | Rate | Frame |
|---|---|---|---|---|
| CHT1 | 14 | -40 to 350 C | 5 Hz | 0x103 |
| CHT2 | 15 | -40 to 350 C | 5 Hz | 0x103 |
| EGT1 | 16 | -40 to 1100 C | 5 Hz | 0x103 |
| EGT2 | 11 | -40 to 1100 C | 5 Hz | 0x105 |

Each sample (5 Hz, because a read aborts the chip's 100 ms conversion) reads the 32-bit word, then:

- reserved bits set or a fault flag that disagrees with its fault bits (for example 0xFFFFFFFF, which a missing chip gives on the pulled-up MISO), or the bus busy for 5 ms: no response (comm error); an all-zero word for 5 s in a row (MISO stuck low) counts too;
- probe open: open circuit; probe shorted to GND or to VCC: short circuit;
- chip temperature outside -40 to 125 C: out of range (its cold-junction compensation is no longer trusted);
- calibrated value (x scale + offset, NVS; scale 0.8-1.2, offset at most 50 C) outside the plausible range: out of range, value still sent;
- otherwise OK, smoothed (EMA).

A bad read is reported only after 3 in a row (0.6 s); until then the last good value stays, so a single ignition spike never shows on the dash. Probe faults go on the bus as 0x7FFF with state fault, never as a temperature. Every bad read is counted, and the 0x1F0 thermocouple records carry the chip fault, the chip temperature and that count. A fault resets the filter, so a recovered probe reads its true value at once.

In Wokwi each chip is a custom chip model (`wokwi/chips/max31855.chip.*`, Wokwi has no MAX31855 part) with sliders for probe temperature, chip temperature and fault. Only the real board can check: the MAX31855's real timing on our SPI settings, accuracy against a reference thermometer (and the linearity error of the chip at EGT temperatures, which `cal` can trim), noise from the ignition on the probe leads (watch `bad_reads`), and whether the real chip detects shorts with our probes and wiring.

### Slow resistive senders (oil temperature, fuel level, transmission temperature)

Oil temperature, fuel level and transmission temperature use plain resistive senders (a resistor to chassis ground that changes with temperature or float position), so they need no 5 V supply and no ADC1 pin. They are read by an **ADS1115** 16-bit ADC on the I2C bus (GPIO 17 SDA, 18 SCL, 400 kHz, address 0x48, 3.3 V), through the `I2cBus` wrapper (`src/node_a/i2c_bus.*`, mutex with a 5 ms timeout, 10 ms bus timeout). One `ResistiveSensor` (`src/node_a/sensors/resistive_sensor.*`) drives the chip for all three rows of `src/node_a/resistive_channels.cpp`; the sender tables are `cfg::kOilTempSender` / `cfg::kFuelLevelSender`; the maths and the ADS1115 register maths are pure code in `lib/p914_resistive`.

Wiring: a 1 k 1 % pull-up from the 3.3 V rail to each sender. ADS1115 inputs: AIN0 oil temperature sender, AIN1 fuel level sender, AIN2 the 3.3 V pull-up rail itself (so the result is ratiometric: R = 1 k x V / (Vref - V)), AIN3 transmission temperature sender. Gain +-4.096 V (0.125 mV per count), single-shot at 128 samples/s. Use **dedicated** senders: a sender that also drives a dash gauge already carries the gauge's current, and our pull-up would shift both readings. Run the sender ground back to Node A's ground point if the reading is noisy or offset (a few tens of mV of ground shift matters at 11 ohms).

The driver never waits: each 50 ms poll reads back the conversion it started last time (the config register must show it finished on the right input and gain, which also catches a chip that reset), then starts the next input: reference, oil temperature, fuel level, transmission temperature in turn, so each is read every 200 ms. When no channel is installed the chip is left alone.

| Channel | Input | Default sender | Table | Plausible range | Frame |
|---|---|---|---|---|---|
| Channel | Input | Sender presets (`sender` console command; first = default) | Plausible range | Frame |
|---|---|---|---|---|
| Oil temperature | AIN0 | `bosch` 2-wire NTC (2.5 k at 20 C, 186 ohm at 100 C); `gm` 2-wire NTC (3.5 k at 20 C, 177 ohm at 100 C); `vdo150` single-wire VDO 150 C (291.5 ohm at 40 C, 38.5 ohm at 100 C); `beta` any NTC from its data-sheet R25 and B | -30 to 160 C | 0x104 |
| Fuel level | AIN1 | `240-33` aftermarket (240 ohm empty, 33 ohm full); `0-90` GM (0 ohm empty, 90 ohm full); `10-180` VDO / European | -10 to 110 %, clamped 0-100 % | 0x104 |
| Transmission temperature | AIN3 | `gm` 2-wire NTC (3.5 k at 20 C, 177 ohm at 100 C); `bosch` 2-wire NTC; `beta` any NTC from its R25 and B | -30 to 160 C | 0x105 |

James fits a GM-style 2-wire coolant-temperature sender (GM 12146312 / ACDelco 213-928, 3/8 NPT) in the gearbox oil for the transmission temperature (2026-12-21), on the same 1 k pull-up; it shares the oil `gm` table, and the table values should be checked with three real points (ice water, room, hot water) and trimmed with `cal`. James fits a 2-wire NTC for oil temperature (so `bosch` is the default; its second wire returns to Node A's ground, so no engine ground offset adds to it) and a 240-33 or 0-90 ohm fuel sender, not decided yet (so `240-33`, which keeps short detection, is the default). The oil tables are interpolated in log(ohms) and extrapolated beyond their ends; the `beta` preset builds a 13-point table from -40 to 200 C with R(T) = R25 x exp(B x (1/T - 1/298.15 K)) (R25 100 ohm-100 k, B 2000-6000), which the log interpolation follows to within 1 C. Fuel tables are linear (add points in `config.h` for an oddly shaped tank). Table points marked in `config.h` as following the curve are approximate.

Each preset has its own open and short limits: open above about twice its coldest or emptiest resistance (oil `bosch` 100 k, `gm` 150 k, `vdo150` 20 k, `beta` twice R(-40 C); fuel 400 ohm, or 200 ohm for `0-90`), short below a resistance the sender never reaches (oil 10 ohm, `vdo150` 3 ohm, `beta` half R(200 C); fuel 10 ohm for `240-33`, 3 ohm for `10-180`). The `0-90` fuel sender reads 0 ohm when empty, so a wire shorted to ground cannot be told from an empty tank: its short check is off and a short reads empty.

Range check with the 1 k pull-up and the ADS1115 at +-4.096 V (0.125 mV per count): every preset stays between 0 and about 3.27 V. The smallest span is `0-90`: 0-272 mV, about 2200 counts from empty to full (0.05 % per count); `240-33` gives 105-639 mV. The coldest open limit (`gm`, 150 k) still sits 22 mV (175 counts) below the 3.3 V rail, so an open wire is told apart from a -40 C sender.

The preset choice, an NTC's R25 and B, and the calibration live in the settings (version 4; versions 1-3 migrate, a version 3 blob drops its oil and fuel calibration because that was made for the VDO curves). Changing a channel's sender resets that channel's calibration and takes effect at its next reading. Check the real sender with an ohmmeter (oil sender in water at a known temperature, fuel sender at empty and full), then trim small errors with `cal` (value x scale + offset; scale 0.5-2, offset at most a quarter of the sender's span).

Each reading then:

- ADS1115 not answering, or the conversion read-back wrong: comm error;
- reference rail outside 3.0-3.6 V (pull-up supply lost): out of range;
- sender above its open limit (oil 20 k, colder than -30 C; fuel 400 ohm): open circuit;
- sender below 3 ohm: short to ground;
- calibrated value outside the plausible range: out of range, value still sent;
- otherwise OK, clamped and smoothed (oil EMA 0.3; fuel EMA 0.03, a time constant of about 5 s, because the float sloshes).

A bad read is reported only after 3 in a row (0.45 s); until then the last good value stays. A fault resets the filter, so a recovered sender reads its true value at once. Open and short faults go on the bus as the not-available value with state fault.

In Wokwi the ADS1115 is a custom chip model (`wokwi/chips/ads1115.chip.*`; Wokwi has no ADS1115 part, and its potentiometers cannot act as a resistive sender) with sliders for the two sender resistances and a fault selector. Only the real board can check: the real sender curves, ground offsets in the car, and noise.

### SD card logger

A black box for the whole bus: every frame Node A sends and every frame it receives goes to a microSD card with a timestamp. It runs even when the board check blocks live operation, so a failed board's diagnostics are recorded too.

- **Hardware:** bare 3.3 V microSD socket on its own SPI bus (SPI3: SCK 39, MOSI 40, MISO 41 with pull-up, CS 42), through `SpiBus`. The SD library runs its own SPI transactions, so the logger holds the bus lock (`SpiBus::Lock`) around every call into it. The socket's card-detect switch is not wired; a missing card shows as a failed mount. SPI clock 20 MHz (the card starts at 400 kHz).
- **Producers never wait:** the frame sink (sensor task, frames accepted by the CAN driver) and `canRxTask` call `logger::push()`, which puts {timestamp, frame, direction} on a 1024-entry queue with zero wait. A full queue drops the frame and counts it. While the logger is not logging (no card, error) `push()` refuses at once and nothing is queued.
- **Logger task** (priority 1, 100 ms): drains the queue into a 16 KiB text buffer (PSRAM, allocated once at boot), writes it in 4 KiB chunks or after 0.5 s (handed to the file 512 bytes at a time, so the SD library only does single-block writes: the Wokwi card fails its multi-block write, and single blocks easily keep up with a few KB/s), and commits the file (`fflush` + `fsync`: data and file size reach the card) every 1 s. A power cut loses at most about the last second; the file reads correctly up to the last commit. At key-off (ignition sense, see below) the logger writes what is queued, commits and closes the file (the latched relay keeps Node A powered), and opens a new file at the next key-on.
- **Format:** Linux can-utils `candump -L` text, one line per frame with its direction: `(0000000012.345678) can0 100#B80B640190011203 T`. Seconds since boot (no wall-clock time until 0x050 is used), `T` = sent by Node A, `R` = received. In bench loopback every sent frame also comes back as `R`. Read it with `candump`/`canplayer`, python-can (`can.LogReader`), cantools or SavvyCAN, and decode it with `docs/p914.dbc`. Formatting and file rules are pure code in `lib/p914_log` with native tests.
- **Files:** directory `/P914`, one `LOGnnnnn.LOG` per boot (8.3 names, numbered after the highest on the card, 1-99999), a new number after 64 MiB (or a quarter of a smaller card) inside one boot. Each log has a `LOGnnnnn.TXT` beside it: boot number, reset reason, protocol version, bench or live, what the timestamps mean, the fuel blend and the air at the start (kept out of the `.LOG` so tools read it unchanged). Below the readable lines is a `[p914_log_info]` block of `key=value` lines for scripts and AI analysis (`fuel_set`, `fuel1_pct`, `fuel1_octane`, `fuel2_pct`, `fuel2_octane`, `fuel_est_octane`, `fuel_changes_since_log_start`, `air_valid`, `baro_hpa`, `air_temp_c`, `humidity_pct`). The note is rewritten (same name) when the fuel blend changes or when the first air reading arrives after the file opened; see "Air sensor and fuel blend".
- **Card check at mount:** the console prints the card layout as FatFs sees it (FAT type, cluster size, free clusters), then writes a scratch file `/P914/CHECK.TMP` of two clusters plus a sector (at most 64 KiB) in 512-byte pieces, reads it back, deletes it and prints `card check: OK` or where it failed with the errno. Logging starts either way; it only names a card that cannot grow a file or returns wrong data.
- **Full card:** the free space is checked at mount and every 1 MiB written. Below the reserve (4 MiB, or an eighth of a smaller card) free the oldest log (and its `.TXT`) is deleted, never the current one; with nothing left to delete, logging stops with state error ("card full"). A cleanup works for about 0.5 s per logger cycle (`cfg::kLogCleanupStepMs`) and goes on in the next one: at start the new file waits until the reserve is free, during logging the current file carries on. The folder scan reads names only (opening every file took longer than the 5 s task watchdog on a card with about 60 logs in Wokwi) and feeds the watchdog per entry.
- **No card or card error:** a failed mount where no card answers is state "not fitted". If the card answers and its first block reads back, the format is the problem (exFAT, or a damaged or unusual FAT32 layout): state error, and the console says to reformat it as FAT32. A failed write or file creation is state error. Either way the logger unmounts, drops what was pending (counted), stops taking frames and retries the card after 1 s, doubling to every 30 s. A card put back in later is picked up with a new file. Nothing else on the node waits for the card.
- **Reporting:** `logger_state` in the 0x1F0 node health record (0 off = not started yet, 1 logging, 2 error, 0xFF not fitted = no card). An error sets `node_state` 2 (degraded); a missing card does not. The console prints a `[LOG]` line every 5 s and the `log` command shows the reason, file, frame and drop counts, bytes written and free space. A `[MEM]` line follows it with the free internal heap and PSRAM, the lowest free since boot and the largest free internal block (and the smallest value of that seen), so a long bench run shows whether log rotation fragments memory: the free numbers and the largest block should settle and stay level as files roll over.
- **Heap:** the queue and buffer are allocated once at boot. Opening a file, scanning the directory and mounting allocate inside the SD and FAT libraries, so they happen only at mount, at file rotation and when the info note is rewritten (a fuel change, or the first air reading after boot), never per frame.
- **Load:** about 355 frames/s on the bus with every node fitted (about 17 KB/s, so a new 64 MB file roughly every hour), far below what an SPI card sustains; the queue covers about 2.9 s of card stall at that rate.

In Wokwi the card is a `wokwi-microsd-card` part (SPI only). `wokwi.toml` loads `wokwi/sdcard/` onto an 8 MB card (Wokwi's default) at start and writes the card back there when the simulation stops, so the logs can be opened in VS Code (`wokwi/sdcard/P914/`, ignored by git). Keep it at 8 MB: with a 64 MB simulated card a file could not grow past 4 KiB (the first write needing a second cluster failed), while 8 MB works; the mount-time card check shows this at once.

### Cross-cutting services

- **Watchdog and reset reason:** task watchdog on all tasks; `esp_reset_reason()` and a boot counter go in the heartbeat and the log header.
- **Settings** (`src/node_a/settings.*`): defaults stay in `config.h`; a versioned blob in NVS (Arduino `Preferences`, key `settings`) overrides them. Write NVS only when a value changes. It holds an installed flag per sensor channel (bits in [can_map.md](can_map.md), 0x1F0 index 0xFD) and an offset and scale per analog, thermocouple and resistive channel (settings version 3; version 1 and 2 blobs are migrated, keeping what they hold). A channel that is not installed is sent as not fitted and never counts as a fault. A fresh board has only RPM installed. The serial console changes them (`install`, `cal`), and the dash Sensors screen switches the installed flags over CAN with the "set installed" command (0x602 to Node A, answered on 0x681; rules in [can_map.md](can_map.md#commands)). The can_rx task only queues that command (`src/node_a/can_commands.*`, 4 deep, a full queue drops and counts); the console task carries it out, so it stays the only settings writer. The sensor task reads, under a spinlock. Node A refuses the command while the engine turns (RPM installed and turning), so a stray command can never hide a sensor on the move.
- **SD logging:** SPI mode, because Wokwi only simulates SPI SD cards and the data rate is a few KB/s. Use a bare 3.3 V socket, not a 5 V module with a level shifter. Details in "SD card logger" above.
- **Time:** wall-clock time comes from the 0x050 frame once GPS has a fix. Node F sends it (firmware built 2026-12-25, no board yet). Until then logs use uptime and the file header says so.
- **Key-off:** ignition sense on GPIO 47 tells the logger to close its file. Node A's power comes from the latched relay, not the key ([supply_board.md](supply_board.md)), so it stays on while the file closes. See [wifi_service.md](wifi_service.md#as-built-step-3). The 1 s commit still limits the loss if power is cut another way.
- **Garage Wi-Fi (log download and OTA):** approved 2026-12-15, see [wifi_service.md](wifi_service.md). Steps 1 and 2 (session rules and log download; signed updates for Node A) are built: `src/node_a/garage_wifi.*`, `src/node_a/ota_update.*`, rules in `lib/p914_garage` and `lib/p914_ota`. Wi-Fi only in a garage session (key off, engine stopped, judged by Node A's own inputs), signed firmware with automatic rollback, Node C updated over USB only. Keep the two-slot app partition tables.
- **Board self-test (hardware gate):** see the next section.
- **Tests:** `[env:native]` unit tests for `lib/p914_can`, `lib/p914_rpm`, `lib/p914_selftest`, `lib/p914_analog`, `lib/p914_thermo`, `lib/p914_resistive`, `lib/p914_log`, `lib/p914_dash`, `lib/p914_knock`, `lib/p914_garage`, `lib/p914_ota`, `lib/p914_baro`, `lib/p914_supply`, `lib/p914_fuel`, `lib/p914_rpmgen` (the [bench RPM generator](bench_rpm_generator.md)) and other pure math (scaling, packing). Every test in `test/` is native-only; the board envs set `test_ignore = *` so `pio test` and the VS Code Testing panel never try to run them on a board. They need a host C++ compiler (MinGW-w64 on Windows); GitHub CI runs them on every PR and is the source of truth.
- **Console:** rate-limited summaries only.

### Board self-test (hardware gate)

Required by CLAUDE.md before any real board is used. Two parts share the checks: `src/shared/shared_checks.*` holds those that are the same on every board, and each node's own `board_checks.*` holds the rest (GPIO, ADC, supply). Every pass/fail rule is pure code in `lib/p914_selftest` with native tests.

1. **Bring-up firmware** (`src/node_a/bringup/`, PlatformIO env `node_a_bringup`). Flash it first on every new board, after any repair, and before moving a board to the car. Bare board: USB plus one GPIO4-GPIO5 jumper (or the CAN transceiver). It prints a PASS/FAIL line per check and writes the result to NVS (`bringup_ver`). If `can_loopback` fails on a real board, it then drives GPIO 4 and 5 as plain GPIO both ways and prints a `can_pins` line: pins that follow each other point at the CAN controller path, pins that do not point at the jumper, transceiver or header solder joints. `node_a_bringup_wokwi` is the same firmware for the simulator (`wokwi/node_a_bringup/`); it skips what Wokwi cannot model and never records a pass.
   Node B (dash) and Node C have their own bring-up firmware for their boards: `env:node_b_bringup` (docs/node_b_ui.md "Board bring-up") and `env:node_c_bringup` (docs/node_c.md).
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
| can_loopback | yes | yes | yes (jumper) | Controller, GPIO 4/5 and, when fitted, the transceiver: frames sent in self-test mode must echo back intact (other nodes' frames on a live bus are skipped) |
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
| Board | ESP32-S3 DevKitC-1 N16R8 | Same as Node A, same `node_a_bringup` firmware first |
| Knock sensors | 2 x Bosch broadband piezo, 0 261 231 006 type | One per bank: bank 1 = cylinders 1-2, bank 2 = cylinders 3-4. M8 bolt to a flat, solid, bare-metal spot on the case near each pair (about 20 Nm, no washer). Shielded twisted pair, shield grounded at Node E only. With Node E in the cabin the cable runs through the firewall (a few metres); keep it clear of the HT leads and check the knock signal noise on the engine |
| Knock interface | TPIC8101 (5 V) | Use the data sheet's application circuit for the sensor inputs. The ESP32 drives its XIN with 8 MHz from LEDC, so no crystal |
| Level shifting | 74HCT245 (5 V) for SCK, SI, CS, INT/HOLD and XIN; 10k/20k divider on SO | The TPIC8101 is a 5 V part and the ESP32 is not 5 V tolerant |
| Ignition input | Optocoupler and Schmitt trigger, the same circuit as Node A's RPM input | Its own opto on the coil signal, so the two nodes share no ground through it |
| CAN | SN65HVD230 | Like every node |

Pins (`pins::knock_node` in `src/node_a/pins.h`), all from Node A's bring-up list so the same bring-up firmware tests a Node E board:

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

## Air sensor and fuel blend

Two things the log needs for tuning a carburettor: the air the engine breathes, and the fuel it runs on. Both are logged, neither is a control input. Design agreed with James 2026-12-20 (air is logged only and is not shown on the dash).

- **Air sensor** (`src/node_a/sensors/air_sensor.*`, maths in `lib/p914_baro`): a Bosch BME280 module (3.3 V) on Node A's I2C bus (GPIO 17/18, `I2cBus` wrapper) at 0x76, or 0x77 if its SDO pin is high. It has no installed switch: at boot, and then every 10 s until it answers, the driver reads the chip ID (0x60 BME280, 0x56-0x58 BMP280; many cheap "BME280" boards are really BMP280, which has no humidity and is then sent as not fitted). A chip that was never found is "not fitted", never a fault. The chip runs in normal mode (temperature x2, pressure x4, humidity x1, IIR filter 4, 1 s between measurements); Node A polls it every 2 s. Three failed reads in a row are a comm fault (last values kept, flagged) and the driver sets the chip up again when it answers; readings outside 300-1100 hPa or -40..85 C are out of range. The pressure is the sensor's own (station) pressure, not corrected to sea level, which is what density calculations want.
- **Where to mount it:** the chip is rated for -40 to 85 C, so not in the hot engine compartment: in shade, in moving air, away from the heads, exhaust and the regulator, never in a sealed box (it needs an air path) and not in the cabin (the heater fan changes the pressure). Keep the I2C cable under about 1 m (twisted pair). With Node A now in the cabin (2026-12-26) the spot must be both within that 1 m of Node A and outside the cabin air (for example just through the firewall, in the shade away from the heads and exhaust). Still to be chosen (James decides).
- **CAN:** 0x106 air every 10 s (the weather drifts slowly), 0x107 fuel blend on change and every 30 s, so every log file, including one started by a size rotation, carries both ([can_map.md](can_map.md)). Node A frame table: `packAir`, `packFuel`; `FrameScheduler::requestNow` sends 0x107 at once when `settings::fuelRevision()` changes.
- **Fuel blend:** two fuels (octane numbers 80-120, defaults 110 and 93 on the dash) and fuel 1's share in percent (0-100, the dash slider moves in 5 % steps). Entered on the dash Settings > Fuel screen ([node_b_ui.md](node_b_ui.md#fuel-blend)), which sends command 2 "set fuel" to Node A (engine stopped only, like the other settings). The serial console does the same: `fuel`, `fuel <pct1> <oct1> <oct2>`. Node A keeps it in NVS under its own key `fuel` (`settings::fuelSet/fuelBlend/setFuel`; written only when it changes) and remembers it between starts without asking again. Until a blend was set, the log says "not set". The estimated octane is the straight-line mix and is labelled an estimate (`lib/p914_fuel`, native tests).
- **In the log:** the `.TXT` note (see SD card logger) and the 0x106 / 0x107 frames in the `.LOG`. A blend changed while logging is marked by `fuel_changes_since_log_start` in the note and by the 0x107 frames, which carry the time.
- **Console:** `air` shows the chip, address, readings and error counts.
- **Tests:** `lib/p914_baro` (Bosch datasheet example, register parsing), `lib/p914_fuel`, the CAN codecs and the dash `FuelSetter` all have native tests. Wokwi has a BME280 model (`wokwi/chips/bme280.chip.*`, sliders for temperature, pressure and humidity, fault 1 = no answer, 2 = BMP280).
- **Not checked yet:** the real chip on the real bus, the sensor's reading in the car, and the mounting spot. The bring-up firmware does not probe the BME280 (GPIO 17/18 are already tested as plain pins and the sensor is optional); `air` on the console says whether it is found.

## Supply monitor (INA226)

Volts and amps of the 12 V feed that powers Nodes A, E and F, the dash and the shift-light strip (all on the one 5 V converter behind the DROK, 2026-12-26). Agreed with James 2026-12-25; wiring in [supply_board.md](supply_board.md#supply-monitor-ina226). Information only: no alert, and nothing acts on it. The battery divider on GPIO 9 stays, and with it the battery value in 0x104 and its alerts.

- **Driver** (`src/node_a/sensors/supply_sensor.*`, register maths and fault rules in `lib/p914_supply`): an INA226 with a 10 mOhm shunt at I2C address 0x40, through the `I2cBus` wrapper. Optional and found by itself like the BME280: at boot, and then every 10 s until it answers, the driver reads the manufacturer ID (0x5449) and the die ID (0x226x; the data sheet lists revisions 0 and 1). Never found is "not fitted", never a fault, and the boot check does not look at it.
- **Settings** (TI data sheet SBOS547C): continuous measuring, 1.1 ms per conversion, average of 64, so a new result every 141 ms; Node A polls every 250 ms and sends 0x108 at 2 Hz. The averages smooth out the converters' switching, so short peaks do not show.
- **Current** is worked out from the shunt voltage register (2.5 uV per count through 10 mOhm = 0.25 mA per count). The chip's own current register is not used: it reads 0 until a calibration value is written, so a chip that restarted would report 0 A without an error.
- **First reading:** the data registers hold 0 until the first measurement is finished. The driver waits for the chip's conversion-ready flag, so that never looks like 0 V.
- **Faults:** amps at the end of the range (+-8.19 A) fault the amps only; more than 36 V faults the volts only; 3 failed reads in a row fault both and keep the last values until the chip answers again (retried at every poll). A chip that restarted (its configuration reads wrong) is set up again. 0 V is a good reading: Node A may be on USB with the latch off.
- **On the dash:** Diagnostics, "NODE SUPPLY". The dash keeps 0x108 apart from its sensor list on purpose, because every entry there raises SENSOR FAULT alerts.
- **Console:** `ina` shows the chip, volts, amps, watts and read counts. (`supply` is already the name of the 5 V sensor supply channel, and `power` is the key-off logic.)
- **Tests:** native tests for the IDs, conversions, clipping, "never found is not fitted", loss and recovery, the CAN codec, and that the dash raises no alert from it. Wokwi has an INA226 model (`wokwi/chips/ina226.chip.*`) with volt and amp sliders.
- **Not checked yet:** the real module, its accuracy against a meter, and noise from the DROK. The bring-up firmware does not probe it, because it is optional; GPIO 17/18 are already tested as plain pins.

## Future enhancements

Not planned and not in any milestone. Recorded so they are not lost; each needs its own spec before work starts.

### Battery charging current

The dash judges "charging" from the battery voltage. Measuring the alternator's current would need its own high-current sensor (a large external shunt or a hall sensor) in the alternator's output lead, never in the starter path. The INA226 module James has cannot do it: its 10 mOhm shunt ends at about 8.2 A. It measures the telemetry feed instead (see "Supply monitor (INA226)").

## Implementation status

| Part | Status |
|---|---|
| esp_twai CAN driver, bus-off backoff, loopback self-test | Done (PR 1) |
| `lib/p914_can`, SignalStore, sensor registry (v1 interface), frame table, common heartbeat, 0x1F0 node health, task watchdog, boot counter, native tests, `docs/p914.dbc` | Done (foundation change, Prompt 2a) |
| RPM sensor on GPIO 21 (ISR period method, glitch rejection, stopped timeout, over-rev fault), pure math in `lib/p914_rpm` with native tests, Wokwi 100 Hz clock | Done (Prompt 2b) |
| Board self-test: bring-up firmware (`env:node_a_bringup`, `env:node_a_bringup_wokwi`) plus boot check that blocks live operation, `lib/p914_selftest` with native tests, 0x1F0 board check record (protocol 2) | Done (hardware gate). Supply checks run once the battery / 5 V channels are installed |
| Analog senders: one `AnalogSensor` class for oil and fuel pressure, MAP, TPS, wideband AFR, battery and the 5 V supply; maths in `lib/p914_analog` with native tests; NVS settings (installed flags, calibration); serial console; 0x102, 0x104 and the 0x1F0 sensor setup record (protocol 3); one Wokwi slider per channel | Done (analog sensors change) |
| Thermocouples: one `ThermocoupleSensor` class for CHT1, CHT2 and EGT1 on MAX31855K, `SpiBus` wrapper, maths in `lib/p914_thermo` with native tests, 0x103 on the bus, 0x1F0 thermocouple records (protocol 4), installed switches and calibration (settings version 2), Wokwi custom chip model | Done (thermocouples change). Real-board checks listed under Thermocouples |
| Oil temperature and fuel level: ADS1115 on I2C through the `I2cBus` wrapper, one `ResistiveSensor` for both, sender tables and ADS1115 maths in `lib/p914_resistive` with native tests, installed switches and calibration (settings version 3), Wokwi custom chip model. No CAN layout change (0x104 already carried them) | Done (slow channels change, M5). Real-sender checks listed under Slow resistive senders |
| SD card logger: every frame sent and received, candump text, one file per boot, 1 s fsync, oldest-log cleanup, card retry with backoff, `logger_state` in 0x1F0 node health, console `log`; logic in `lib/p914_log` with native tests; Wokwi microSD card | Done (SD logger change). Real card checks: write speed and stalls (watch `dropped`), power-cut test, card swap |
| CAN "set installed" command: Node A carries it out (`src/node_a/can_commands.*`, NVS, reply 0x681, refused while the engine turns), dash side `InstalledSetter` in `lib/p914_dash` (resend and answer matching), codecs in `lib/p914_can`, protocol 7, console `dash install` bench test in Wokwi | Done (settings change, M5). The dash calls it from the Sensors screen once the Node B board runs |
| Ignition sense for a clean key-off, key-off rules in `lib/p914_power` with native tests, `power` task and console command (M11 step 3, [wifi_service.md](wifi_service.md#as-built-step-3)) | Built in firmware and Wokwi. The MCP23008 supply hold it first had was removed 2026-12-25: the latched relay replaced it |
| Garage Wi-Fi step 1: session rules in `lib/p914_garage` with native tests, Node A hotspot (Wokwi: Wokwi-GUEST plus port forward), web login, log list, download and delete through the logger's card-access functions, console `wifi` commands ([wifi_service.md](wifi_service.md)) | Built (M11 step 1); key rule from the ignition sense since step 3 |
| Garage Wi-Fi step 2: signed firmware updates for Node A (ECDSA P-256, key outside the repo, `lib/p914_ota` image record with native tests, upload page, ESP-IDF app rollback confirmed after 60 s) ([wifi_service.md](wifi_service.md#as-built-step-2)) | Built (M11 step 2) |
| Node B dash UI spec ([node_b_ui.md](node_b_ui.md)) | Approved 2026-12-14; five screens and security icon added the same day |
| Node B logic: `lib/p914_dash` (store, alerts, shift light, security icon, units) with native tests | Done; display code after the board self-test |
| Node B screens: `lib/p914_dash_ui` (LVGL 9.6.0: Home, Critical, Engine tuning, Peaks, Diagnostics, Settings > Sensors, alert ring and banner, security shield, splash, boot failure), `dash_view` display model and `peaks` in `lib/p914_dash` with native tests, `env:node_b_render` PNG previews in CI ([node_b_ui.md](node_b_ui.md#screen-previews)) | Built (dash screens change, M7); display and touch drivers wait for the Node B board self-test |
| Air pressure / temperature / humidity (BME280 on I2C, 0x106) and fuel blend (0x107, dash Settings > Fuel, command 2 "set fuel", NVS key `fuel`) logged in the `.TXT` note and the `.LOG`; protocol 8 | Built (air and fuel change); real sensor, mounting spot and the dash on the real board to test |
| Supply monitor: optional INA226 on I2C (`supply_sensor`, `lib/p914_supply`), 0x108 at 2 Hz, NODE SUPPLY on the dash Diagnostics screen, console `ina`, Wokwi model; protocol 14 | Built 2026-12-25. Real module found by Node A and reading volts on the bench 2026-12-26 (13.39 V); current and accuracy still to test |
| G-forces and turn rates: QMI8658 on the dash board (`src/node_b/motion_sensor.*`, `lib/p914_motion`), 0x401 / 0x402 at 50 Hz, recorded by Node A's logger; protocol 15 ([node_b_ui.md](node_b_ui.md#dash-firmware)) | Built 2026-12-28, not yet run on the board; axes not yet matched to the car |
| EGT cylinders 3&4 (fourth MAX31855K, chip select GPIO 11, no MOSI pin) and transmission temperature (GM-style NTC on ADS1115 AIN3), frame 0x105, installed flags 13 and 14, settings version 5, dash feeds and EGT alert on the hotter bank; protocol 9 | Built (sensors change); real MAX31855K, probe, trans sender and gearbox port to test |
| Node C spec ([node_c.md](node_c.md)): GPS, SMS remote immobilizer, pin plan | Approved 2026-12-14 |
| Node C step 1: `node_c` envs, pins, bring-up firmware and boot check, heartbeat 0x703, relay held off | Built (PR #16) |
| Node C step 2: BN-220 GPS driver (UBX NAV-PVT, 115200 baud, 10 Hz), 0x050 time, 0x300 position, 0x301 speed, Wokwi GPS model | Built (step 2 change) |
| Node C step 3: immobilizer logic in `lib/p914_immob` (modes, relay rule, relay feedback faults, tap code) and `lib/p914_auth` (SHA-256, salted secret records, lockout), relay / ignition / feedback / hidden button driver, USB console, NVS mode, 0x301 mode 4 "block pending" (protocol 6), dash icon; Wokwi key switch, relay and button | Built (step 3 change); modem and SMS follow |
| Node E knock monitor: `env:node_e` / `env:node_e_wokwi`, TPIC8101 driver, ignition input, RMT window, `lib/p914_knock` with native tests, 0x110 / 0x111 / 0x705 (protocol 5), console settings in NVS, Wokwi chip model | Built (knock change, M9). Real-board and in-car tuning still to do |
| Rework (2026-12-16): security board becomes the T-SIM7080G, BN-220 moves to a new GPS node (Node F), key-off timer stationary rule ([node_c.md](node_c.md#the-2026-12-16-rework), [node_f_gps.md](node_f_gps.md)) | Spec (docs change); code follows in the order listed in node_c.md |
| GPS node (Node F): `node_f` envs, BN-220 driver, 0x050 / 0x300 / 0x301, heartbeat 0x706; Node C's state in 0x310; dash node list, satellites and "GPS NODE LOST" follow Node F; protocol 11; Wokwi `wokwi/node_f/` | Built 2026-12-25, not yet run on a board |
| Dash garage Wi-Fi switch: command 3 (0x602 to Node A), Wi-Fi state in 0x1F0, Settings > Wi-Fi; protocol 12 ([wifi_service.md](wifi_service.md#can-changes)) | Built 2026-12-25; switched Wi-Fi on from the real dash 2026-12-26 (as a slider; the checkbox that replaced it is not tried yet) |
| Firmware updates for Node B and Node E through Node A: `src/node_update/`, `src/node_a/node_updates.*`, `lib/p914_ota` `update_hub`, command 4 on 0x601, protocol 13 ([wifi_service.md](wifi_service.md#as-built-step-5)) | Built 2026-12-25; a wireless update of Node B worked on the real boards 2026-12-26. Node E not tried |
| Node C steps 5 and 7: key-off timer rule, SMS commands and alerts, modem driver, parked position and `LOCATE` | Built 2026-12-25; not tried on a network (no SIM yet) |
| Node C power while parked, tracking (`TRACK`, `STOP`), saved block from the first key-on: `lib/p914_standby`, `src/node_c/node_sleep.*` | Built 2026-12-25; sleep, wake, switch-off and the cell to test on the board, texts once there is a SIM |
| Dash: knock bars, KNOCK / HEAVY KNOCK alerts, KNOCK NODE LOST, knock peaks (`lib/p914_dash` `knock_view`, alerts and store) with native tests | Done (dash knock change, M9); drawn on screen with the rest of the Node B UI after its board self-test |
