# Node B cockpit display: UI spec

Approved by James on 2026-12-14. This is the design for Node B, the dash display. The CAN layouts it reads are in [can_map.md](can_map.md); the system design is in [architecture.md](architecture.md).

Node B is a read-only cockpit display. It listens to CAN, draws swipeable gauge screens on the 480x480 round touch screen, drives a 16-LED WS2812B shift light, and raises alerts. It never sends anything that can affect the engine.

Wokwi cannot simulate this board, so display code on hardware waits for the board self-test (CLAUDE.md hardware gate). The pure logic (`lib/p914_dash`: alert rules, shift-light pattern, unit conversion, staleness, peaks) is built and unit-tested on `native` first.

## Decisions (2026-12-14)

| Topic | Decision |
| --- | --- |
| Board | Keep the Waveshare ESP32-S3-Touch-LCD-2.8C |
| Node B pins | Node B exception to the reserved-pin rule: CAN TX/RX on GPIO 19/20, LED data on GPIO 0; schematic check before the build |
| GPS | BN-220 on Node C, which owns 0x300/0x301; MPH on the dash comes from 0x301 |
| Screens | Order below, Home = RPM; no auto-return |
| Units | MPH, psi, Fahrenheit by default; metric selectable in settings |
| Shift light | 16 LEDs, shift at 6000 RPM, over-rev at 6200 RPM |
| Fuel system | Carburettors, regulator 2.5-2.8 psi; fuel pressure sender must be low range (0-15 psi) |
| Critical alerts | Thick flashing red ring on the screen edge, buzzer, shift LEDs flash red; ring stays until the condition clears |
| Node lost | Warning only (analog gauges are the backup), shown as a persistent amber banner naming the node |
| Buzzer | Critical alerts only |
| Installed sensors | Each sensor has an installed flag, kept on Node A and switched from a Sensors screen on the dash. Not installed = hidden, no warning; installed and then lost = sensor-fault warning |

## Hardware and data sources

### Board

[Waveshare ESP32-S3-Touch-LCD-2.8C](https://docs.waveshare.com/ESP32-S3-Touch-LCD-2.8C): 480x480 round touch LCD on an RGB parallel bus, 16 MB flash, 8 MB PSRAM, TCA9554 I/O expander, TF card slot, QMI8658 IMU, PCF85063 RTC, buzzer, Li-ion charger. Touch, RTC, IMU and the expander share one I2C bus (GPIO 7/15).

**Pin problem (architecture decision 8):** the LCD and SD card use nearly every GPIO. Waveshare lists only these as user pins: GPIO 0, 19/20 and 43/44. All five are on our reserved list (strapping, USB, UART0 console). Node B needs at least 3 pins: CAN TX, CAN RX and LED data. The fix is CAN on 19/20 (giving up native USB, flashing and console through the board's USB-UART port on 43/44) and LED data on GPIO 0 through the SN74AHCT125N buffer, which does not pull GPIO 0 low at boot. James approved this Node B exception to the reserved-pin rule on 2026-12-14. Before the build, confirm on the schematic that 19/20 are free pads and that flashing and the console work through the USB-UART port. GPS pins are not available on this board.

### Data sources

Node B reads only what other nodes already send ([can_map.md](can_map.md)):

| Frame | Rate | Signals used on the dash |
| --- | --- | --- |
| 0x100 | 50 Hz | RPM, TPS, MAP |
| 0x101 | 10 Hz | Engine stopped, RPM glitches (diagnostics screen) |
| 0x102 | 20 Hz | Oil pressure, fuel pressure, AFR |
| 0x103 | 5 Hz | CHT1, CHT2, EGT1 |
| 0x104 | 2 Hz | Battery voltage, fuel level, oil temperature |
| 0x1F0 | 1 Hz | Node A sensor faults and health (diagnostics screen) |
| 0x301 | 5 Hz | GPS speed, heading, satellites, fix type |
| 0x050 | 1 Hz | GPS time (sets the on-board RTC) |
| 0x701, 0x703, 0x704 | 1 Hz | Heartbeats: node online, state, reset reason, protocol version |

Node B sends only its heartbeat 0x702 and, later, replies on 0x682. All values arrive in metric (kPa, psi x10, deg C, km/h x10); Node B converts for display.

### GPS and MPH

The BN-220 connects to Node C, not Node B, for three reasons: Node B has no free UART pins; can_map already gives 0x300/0x301 to Node C; and the immobilizer (decision 1) needs GPS speed locally on Node C, because nothing received over CAN may cut ignition. Node C re-sends the UBX setup (115200 baud, 10 Hz) on every boot, since the BN-220 keeps settings only in battery-backed RAM. Until Node C exists, MPH shows `--`.

## Screens and navigation

Eight screens in a loop, plus a settings screen reached only when the car is stopped. Swiping left or right moves to the next or previous screen; dots along the bottom of the circle show where you are. Home is screen 1.

| # | Screen | Main content | Small content | Frames |
| --- | --- | --- | --- | --- |
| 1 | Home: RPM | 270-degree RPM arc with shift zone, big digital RPM | MPH, oil pressure, hottest CHT | 0x100, 0x102, 0x103, 0x301 |
| 2 | Speed | Big MPH | RPM, heading, satellites, GPS fix | 0x301, 0x100 |
| 3 | Oil and fuel | Oil pressure arc, big number | Oil temp, fuel pressure, fuel level | 0x102, 0x104 |
| 4 | Temperatures | Bars for CHT1, CHT2, EGT1, oil temp, with warning marks | Peak of each this drive | 0x103, 0x104 |
| 5 | Mixture and load | Big AFR with a lean/rich bar | MAP, TPS, RPM | 0x102, 0x100 |
| 6 | Electrical and fuel | Battery volts, fuel level | Charging state (running vs not) | 0x104, 0x100 |
| 7 | Peaks | Max RPM, max CHT, max EGT, min oil pressure above 2000 RPM, max oil temp | Long-press 2 s to reset | All of the above |
| 8 | Diagnostics | Node A/B/C/D online, state, reset reason, protocol version | Sensor fault list from 0x1F0, CAN error and frame counters | 0x1F0, 0x101, 0x70x |
| S | Settings | Shift RPM, brightness, units, alert thresholds, Sensors screen (installed on/off) | Only when RPM is 0 and speed under 3 km/h | Node B NVS |

### Touch

- **Swipe left/right:** next or previous screen, with wrap-around.
- **Tap:** acknowledges an active alert. On screen 1, tap swaps the big number between RPM and MPH.
- **Long-press 2 s:** reset peaks (screen 7), or open settings (screen 8) when stopped.
- Targets are at least 80 px; nothing important sits in the outer 20 px of the circle.
- The last screen used is saved in NVS (only when it changes) and restored at the next start.
- No auto-return: the dash stays on the screen the driver picked.

## Shift light

The 16-LED WS2812B strip fills from the outside in as RPM rises, then flashes at the shift point. It runs in its own 100 Hz task straight from 0x100 (50 Hz), so it never waits on screen drawing.

| RPM band | LEDs |
| --- | --- |
| Below 4800 | Off |
| 4800 to 6000 | Fill progressively: green, then yellow, then red |
| 6000 (shift point) and above | All LEDs flash blue at 8 Hz |
| Above 6200 (over-rev) | All LEDs solid red |

- RPM stale, faulted, or engine stopped: LEDs off.
- At boot, one 1 s sweep shows every LED works.
- Two brightness levels (day, night), set in settings or by the RTC clock. Brightness is capped so the strip draws under 300 mA.
- The shift RPM is stored in Node B's NVS and set from the settings screen.

## Alerts and takeovers

Every critical alert in the table below (not only oil pressure) puts a thick red ring (48 px, about a fifth of the radius) around the edge of the screen, flashing at 2 Hz, with the alert name and live value in large type in the middle, and sounds the buzzer. A warning shows an amber banner across the top. Alerts are evaluated at 20 Hz on Node B, with a hold time before raising and hysteresis before clearing, so a single noisy reading never fires one.

### Thresholds

Starting values for the Type 4, adjustable in settings.

| Alert | Level | Raise when | Hold | Clear when |
| --- | --- | --- | --- | --- |
| Low oil pressure | Critical | Engine running over 3 s and oil under 7 psi, or under 25 psi above 3000 RPM | 1 s | 3 psi above the limit |
| High CHT (either head) | Warning / Critical | Over 450 F (232 C) / over 500 F (260 C) | 3 s | 20 F below |
| High oil temperature | Warning / Critical | Over 230 F (110 C) / over 250 F (121 C) | 5 s | 10 F below |
| Lean under load | Warning | AFR over 15.0 with MAP over 80 kPa | 0.5 s | AFR under 14.5 |
| High EGT | Warning | Over 1600 F (870 C); depends on probe position | 2 s | 50 F below |
| Not charging | Warning | Engine running and battery under 13.0 V | 30 s | Over 13.3 V |
| Overcharging | Critical | Battery over 15.0 V | 2 s | Under 14.7 V |
| Low fuel | Warning | Fuel level under 12 % | 10 s | Over 15 % |
| Low fuel pressure | Warning | Engine running and fuel pressure under 2.0 psi (carbs, regulator 2.5 to 2.8 psi); high warning over 3.5 psi, which can push past the float needles | 1 s | Back between 2.3 and 3.2 psi |
| Over-rev | Warning | RPM over 6200 or 0x100 RPM fault | none | Under 6100 |
| Node lost | Warning | No heartbeat from a fitted node for 3 s. Warning, not critical, because analog gauges back up everything critical. The amber banner names the node, e.g. "ENGINE NODE LOST", stays on screen until it returns, and the affected values show grey dashes | none | Heartbeat back |
| Sensor fault | Warning | A signal goes to fault state | 1 s | State OK |

### Behaviour

- **Priority:** critical beats warning; when several are active the newest critical shows, and a counter shows how many others are active.
- **Acknowledge:** a tap stops the flashing and the buzzer and brings back the normal screen inside the ring, but the thick red ring stays, steady, with the alert name and value on it, until the condition clears. It cannot be dismissed while the fault is still there. If the same alert clears and returns, the flashing ring and buzzer come back.
- **Buzzer:** critical only, 3 short beeps, repeated every 10 s until acknowledged. It uses the on-board buzzer through the I/O expander.
- **No false alarms on bad data:** an alert rule only runs on a signal whose state is OK. A stale or faulted sensor raises "sensor fault" instead of "low oil pressure".
- **Engine-off:** oil pressure, charging and fuel pressure alerts stay quiet while the engine is stopped (0x101 bit 0 or RPM 0), so key-on does not set them off.
- **Display only:** Node B never asks any node to cut ignition or fuel.
- **Shift light backup:** during a critical alert, all 16 LEDs flash red at 2 Hz (this takes priority over the shift pattern until acknowledged), so the alert is seen even when eyes are on the road.

## Sensor states and startup

Every value on screen shows its state, so a bad reading never looks like a real one.

| State (from the status byte) | How it shows |
| --- | --- |
| OK | Normal value in white, gauge needle live |
| Stale (no frame for 3 periods, or sender says stale) | `---` in grey, needle parked at zero |
| Fault | Last value in amber with a small `!`, plus a sensor-fault warning |
| Not fitted (switched off on the Sensors screen) | Tile hidden, no warning, no alert; a screen with nothing fitted is skipped when swiping |
| Sender node offline | Every value from that node goes stale, plus a node-lost warning |

A heartbeat with a different protocol version shows a permanent banner, "Node A protocol mismatch", and the dash keeps decoding only the frames it understands.

### Installed sensors

Sensors arrive one at a time, so a missing sensor is normal until it is installed. Each sensor channel has an **installed** flag:

- **Not installed:** Node A sends it as not fitted (status 3, not-available value). The dash hides it, raises no warning, and the logger does not count it as a fault.
- **Installed:** Node A reads it normally. If it then goes open circuit, out of range or silent, it reports fault or stale, and the dash raises a sensor-fault warning naming it.

The flags live on Node A, in its NVS settings, so the dash, the SD log and any future node agree on what is fitted. All channels start as not installed, except RPM. Node A sends the list in its diagnostics, so the dash always shows Node A's current list.

A **Sensors** screen, opened from Settings (so only when stopped), lists every channel with an on/off switch and its live value and state, which helps when wiring in a new sensor. Changing a switch asks to confirm, then Node B sends a "set sensor installed" command (0x602, target Node A) and Node A answers on 0x681. The command ID and the diagnostics field are added to `can_map.md`, `p914.dbc` and `lib/p914_can` with the Node A settings change (M5), in the same commit.

### Startup

1. **Boot check** (hardware gate): flash/PSRAM, display, touch, I2C devices, CAN transceiver, supply voltage, reset reason. On failure the dash shows a red failure screen with the reason and stays out of normal operation.
2. **Splash**, about 1.5 s: "914" and the firmware version; shift light sweep; RPM needle sweeps to the top and back.
3. **Waiting:** screens open at once, with values grey until Node A's first heartbeat and frames arrive. A line reads "Waiting for engine node" until then; MPH reads "No GPS fix" until 0x301 reports a fix.
4. The last-used screen opens. The RTC is set from 0x050 once GPS time arrives.

After an unexpected reset (watchdog, panic or brownout), the diagnostics screen records it and a warning shows for 10 s.

## Software structure

LVGL 9, pinned to one exact release: 9.6.0 is the newest on the [ESP Component Registry](https://components.espressif.com/components/lvgl/lvgl/versions/9.6.0~1/readme) today; re-check and check the docs with Context7 when the build starts. Same toolchain as Node A (espressif32 9.0.0, Arduino-ESP32 4.0, IDF 6.1).

### Layout in the repo

- `lib/p914_can`: shared, unchanged; Node B uses its decode functions.
- `lib/p914_dash` (new, no Arduino or IDF headers): receive-side signal store with staleness, alert rules with hold and hysteresis, shift-light pattern, unit conversion, peak tracking. **Native-tested, buildable now.**
- `node_b/` (new PlatformIO env): `pins.h`, `config.h`, display and touch drivers, `ui/` with one file per screen (`create()` once at boot, `update(model)` each frame), `ui/theme` for colours and fonts.

### Tasks

| Task | Priority | Period | Job |
| --- | --- | --- | --- |
| can_rx | 5 | blocks, 100 ms timeout | Decode frames into the dash store |
| shift_light | 4 | 10 ms | RMT output to the WS2812B |
| alerts | 4 | 50 ms | Evaluate rules, drive the buzzer |
| ui | 2 | 10 ms | Copy a snapshot of the store, update widgets, run the LVGL timer handler; the only task that touches LVGL |
| heartbeat | 1 | 1 s | Send 0x702 |

All tasks feed the watchdog and use `vTaskDelayUntil`. The store is shared through a spinlock; the UI copies a snapshot instead of holding the lock while drawing.

### Memory and drawing

- Two full 480x480 RGB565 frame buffers (450 KB each) in PSRAM, allocated once at boot, with bounce buffers in internal RAM to avoid flicker.
- All screens are created at boot; swiping only shows and hides them, so there is no heap allocation while driving. LVGL gets a fixed memory pool at boot.
- Big-digit fonts contain only the digits and a few symbols, to save flash.
- Target 30 fps for gauge updates. Touch, RTC, IMU and the I/O expander go through one I2C bus wrapper with a mutex.

### Before hardware

`lib/p914_dash` and its native tests can start right away. The screens can also be previewed on a PC with LVGL's desktop simulator, which needs a C compiler (MinGW-w64 on Windows).
