# Node B cockpit display: UI spec

Approved by James on 2026-12-14. This is the design for Node B, the dash display. The CAN layouts it reads are in [can_map.md](can_map.md); the system design is in [architecture.md](architecture.md).

Node B is a read-only cockpit display. It listens to CAN, draws swipeable gauge screens on the 480x480 round touch screen, controls the 28-LED shift light (Node C drives the strip), and raises alerts. It never sends anything that can affect the engine.

Wokwi cannot simulate this board, so display code on hardware waits for the board self-test (CLAUDE.md hardware gate). The pure logic (`lib/p914_dash`: alert rules, shift-light pattern, security icon, unit conversion, staleness) is built and unit-tested on `native` first.

## Decisions (2026-12-14)

| Topic | Decision |
| --- | --- |
| Board | Keep the Waveshare ESP32-S3-Touch-LCD-2.8C |
| Node B pins | Node B exception to the reserved-pin rule: CAN TX/RX on GPIO 19/20 (GPIO 0 is no longer used: its capacitor blocks LED data). Schematic check done 2026-12-15 (see "Board bring-up") |
| GPS | BN-220 on its own node, Node F, which sends 0x050, 0x300 and 0x301; MPH and satellites on the dash come from 0x301. The security shield reads Node C's 0x310 ([node_f_gps.md](node_f_gps.md)) |
| Screens | Five screens (James, 2026-12-14): Home (RPM, MPH, fuel level, electrical), Critical, Engine tuning, Peaks, Diagnostics; no auto-return |
| Units | MPH, psi, Fahrenheit by default; metric selectable in settings |
| Shift light | 28 LEDs (60 LEDs/m strip, about 18.4 in): bar graph 1000 to 7500 RPM (the distributor limiter is at 7500), 464 RPM per pair, green to 5000, yellow to 6500, red to 7500, next pair fades in; critical alerts always flash it (James 2026-12-17) |
| Fuel system | Carburettors, regulator 2.5-2.8 psi; fuel pressure sender must be low range (0-15 psi) |
| Critical alerts | Thick flashing red ring on the screen edge, buzzer, shift LEDs flash red; after a tap a thin ring stays until the condition clears |
| Node lost | Warning only (analog gauges are the backup), shown as a persistent amber banner naming the node |
| Buzzer | Critical alerts only |
| Security indicator | Small shield icon at the top of every screen showing whether the immobilizer on Node C is armed and working (James, 2026-12-14; states proposed below) |
| Installed sensors | Each sensor has an installed flag, kept on Node A and switched from a Sensors screen on the dash. Not installed = hidden, no warning; installed and then lost = sensor-fault warning |

## Hardware and data sources

### Board

[Waveshare ESP32-S3-Touch-LCD-2.8C](https://docs.waveshare.com/ESP32-S3-Touch-LCD-2.8C): 480x480 round touch LCD on an RGB parallel bus, 16 MB flash, 8 MB PSRAM, TCA9554 I/O expander, TF card slot, QMI8658 IMU, PCF85063 RTC, buzzer, Li-ion charger. Touch, RTC, IMU and the expander share one I2C bus (GPIO 7/15).

**Pin problem (architecture decision 8):** the LCD and SD card use nearly every GPIO. Waveshare lists only these as user pins: GPIO 0, 19/20 and 43/44. All five are on our reserved list (strapping, USB, UART0 console). Node B needs CAN TX and CAN RX. The fix is CAN on 19/20 (giving up native USB, flashing and console through the board's USB-UART port on 43/44). LED data was first planned on GPIO 0, but the schematic has a 1 uF capacitor (C23) from GPIO 0 to ground, which blocks a WS2812B signal, so Node C drives the strip (2026-12-24). James approved this Node B exception to the reserved-pin rule on 2026-12-14. The schematic check is done (2026-12-15, "Board bring-up" below): 19/20 are free for CAN as long as nothing is plugged into the native USB-C port, and flashing and the console go through the UART USB-C port. GPS pins are not available on this board.

### Data sources

Node B reads only what other nodes already send ([can_map.md](can_map.md)):

| Frame | Rate | Signals used on the dash |
| --- | --- | --- |
| 0x100 | 50 Hz | RPM, TPS, MAP |
| 0x101 | 10 Hz | Engine stopped, RPM glitches (diagnostics screen) |
| 0x102 | 20 Hz | Oil pressure, fuel pressure, AFR |
| 0x103 | 5 Hz | CHT1, CHT2, EGT1 |
| 0x105 | 5 Hz | EGT CYL 3-4, transmission temperature |
| 0x104 | 2 Hz | Battery voltage, fuel level, oil temperature |
| 0x1F0 | 1 Hz | Node A sensor faults and health (diagnostics screen) |
| 0x301 | 5 Hz | GPS speed, heading, satellites, fix type (Node F) |
| 0x310 | 5 Hz | Immobilizer state for the security icon (Node C) |
| 0x050 | 1 Hz | GPS time (sets the on-board RTC) |
| 0x701, 0x703, 0x704 | 1 Hz | Heartbeats: node online, state, reset reason, protocol version |

Node B sends only its heartbeat 0x702 and, later, replies on 0x682. All values arrive in metric (kPa, psi x10, deg C, km/h x10); Node B converts for display.

### GPS and MPH

The BN-220 is on its own GPS node, Node F ([node_f_gps.md](node_f_gps.md)): Node B has no free UART pins, and Node C and Node A have no room for it. MPH, satellites and fix come from Node F's 0x301. Until Node F is on the bus, MPH shows `--` and Diagnostics says NOT FITTED under GPS SATELLITES.

## Design references

James drew look-and-feel images on 2026-12-15: dark round face with a red tick ring, a title tab at the top, big white digits, and segmented bars that fade green to amber to red with a marker line. They were removed on 2026-12-27 at his request because the built screens replaced them (they are still in git history). The pictures in [`screens/`](screens/), drawn from the current code, are the reference now.

The look was redesigned to match those images (James, 2026-12-20; every screen shown on the contact sheet in [`screens/`](screens/) was approved in chat). Decisions that differ from the first spec:

- **Names:** real node names (ENGINE, DASH, SECURITY, GPS, KNOCK, CHASSIS), not "Node 01/02/03". CHT and EGT are named by cylinder pair: CHT CYL 1-2 / 3-4, EGT CYL 1-2 / 3-4 (a 4-cylinder engine with one EGT per bank of two). Every head or EGT reading names its pair: Home's CHT line reads CHT 1-2 or CHT 3-4 for the hotter head it shows, and the CHT and EGT alerts end with the pair (e.g. CHT HIGH 3-4).
- **Home:** RPM only on the face, 270-degree dial with 6500 RPM at 12 o'clock and a green to amber to red gradient fan; numbers turn black once the gradient has passed them. MPH sits in the red centre ring; the right column is Fuel, Oil temp, CHT and Battery. No tap-to-swap (a tap only acknowledges alerts). The speed scale is 140 MPH.
- **Critical:** oil pressure and oil temp, fuel pressure and trans temp side by side, CHT CYL 1-2 and 3-4 side by side, then the two EGTs.
- **Engine tuning:** AFR arc (rich 10.0, stoich 14.7, lean 18.0), MAP and throttle bars. Knock moved to Peaks.
- **Peaks:** knock peak and event count per cylinder pair at the top, then engine peaks on one line per pair: RPM | speed, CHT | EGT (x2), oil pressure min | max. The units are written once in the heading, and the speed line is named after its unit, so long numbers stay clear of their names. Max oil temperature was dropped for space.
- **Diagnostics:** online nodes, security, fault log, GPS satellites, node supply, CAN counters. NODE SUPPLY is the volts and amps of the 12 V feed of Nodes A, E and F, the dash and the strip (0x108, the optional INA226 on Node A): NOT FITTED until Node A finds the module, grey dashes when the frames stop, amber with "!" on a fault. It is information only: no alert, no fault log entry and no line in the startup check, so the store keeps it apart from `Sig`. Reset reason and node state words are left off. Counters from 100,000 up are shortened (100k, 1.2M) so the three never overlap.
- **Startup check (new, between the splash and Home):** pages through every node and sensor with a status pill (ON/OK green, WAIT grey, LOST/FAULT red, N/A grey for anything not fitted). It runs for 5 s in total (Settings > STARTUP CHECK TIME, 3 to 20 s, saved in NVS as `chk_s`) and then goes Home. A node LOST or a sensor FAULT keeps it on that page until a tap. It is not in the swipe loop (the loop is Home, Critical, Tuning, Peaks, Diagnostics). Touch stops the auto-run. Tap or swipe left = next page, swipe right = back, hold 2 s = skip to Home; the last page, and any problem page, say TAP TO CONTINUE, and the bottom line otherwise reads `1/3  TAP FOR NEXT`.
- **Trans temp and EGT CYL 3-4:** read from Node A's frame 0x105 (`dash::Sig::kTransTemp` and `kEgt2`), so they have their own rows in the Sensors list, the startup check and (EGT) the Peaks screen. Critical hides a tile while its sensor is not fitted. The EGT alert follows the hotter of the two EGTs and the hotter tile takes the alert colour. The transmission temperature warns at 250 F and turns critical at 275 F (see "Thresholds").
- **Startup picture:** fixed 3 s (`cfg::kSplashMs`). James's own picture (it has the Porsche crest) is never committed. Save it as `Graphics/porsche_splash.png` (the folder is gitignored); `tools/make_splash.py`, a pre-build script of `env:node_b`, scales it to 480x480 RGB565 into the gitignored `src/node_b/splash_image.c` (about 450 KB of flash, drawn straight from flash) and defines `P914_HAS_CUSTOM_SPLASH`. Without the file the build prints "Startup image: placeholder" and shows the plain "914" splash, which is what CI and the screen previews use.

The dial is kept as three 480x480 RGB565 pictures (450 KiB each) in the LVGL pool, which is 1792 KiB in PSRAM for that reason: the finished face with the whole gradient lit, the same face with the dark track, and the picture on screen. A `static_assert` in `screen_home.cpp` stops the build if the pool gets too small for them. Open item: Settings > Fuel keeps its first look.

## Screens and navigation

Five screens in a loop, plus a settings screen reached only when the car is stopped. Swiping left or right moves to the next or previous screen; dots along the bottom of the circle show where you are. Home is screen 1. James cut the original eight screens to five on 2026-12-14 so that all the basics are on the first screen.

| # | Screen | Main content | Small content | Frames |
| --- | --- | --- | --- | --- |
| 1 | Home | 270-degree RPM arc with shift zone | MPH, fuel level, oil temp, CHT, battery volts | 0x100, 0x104, 0x301 |
| 2 | Critical | Oil pressure, oil temp, fuel pressure, CHT, EGT (layout below) | Warning colours per tile | 0x102, 0x103, 0x104 |
| 3 | Engine tuning | Big AFR with a lean/rich bar | MAP, TPS, RPM | 0x102, 0x100 |
| 4 | Peaks | Max RPM, max CHT, max EGT, min oil pressure above 2000 RPM, max oil temp | Long-press 2 s to reset | All of the above |
| 5 | Diagnostics | Nodes A-F online, state, reset reason, protocol version, security state | Sensor fault list from 0x1F0, GPS satellites and fix, volts and amps of the node supply, CAN error and frame counters | 0x1F0, 0x101, 0x108, 0x301, 0x310, 0x70x |
| S | Settings | Screen brightness (built), shift light on/off and brightness (built), shift RPM, units, alert thresholds, Sensors screen (installed on/off), fitted nodes, Fuel screen (blend written into the logs, built), Wi-Fi screen (garage Wi-Fi switch, built) | Only when RPM is 0 and speed under 3 km/h | Node B NVS |

### Layout of the busy screens

The screen is a 480 px circle, about 71 mm across, and the outer 48 px is kept for the critical-alert ring, so the usable area is a circle about 380 px across (a square of about 270 px fits inside it).

- **Home (4 values):** the RPM arc runs round the edge just inside the ring, big RPM in the middle (110 px digits), MPH under it (about 64 px), then fuel level and battery as two small tiles side by side near the bottom (about 40 px digits). (Superseded by the 2026-12-20 redesign above: no swap.)
- **Critical (5 values, 6 readings):** a 2-3 layout. Top row, larger: oil pressure and oil temp (about 64 px digits, about 9 mm tall). Bottom row, smaller: fuel pressure, CHT and EGT (about 44 px digits, about 6.5 mm tall). CHT shows the hotter head with a small "1" or "2"; both heads are on the Peaks and Diagnostics screens. Each tile turns amber or red with its own alert, so a glance shows which value is the problem.
- **Layout concern:** 44 px digits are readable when parked but small at a glance while driving. If they turn out too small on the real screen, the fallback is to move fuel pressure to the Engine tuning screen (it only matters when it is wrong, and its alert still takes over any screen).
- Not-fitted sensors are hidden, so the tiles reflow; a screen with nothing fitted stays in the swipe loop and says NO SENSORS FITTED (issue #79).

The security icon sits at the top centre of every screen (see [Security indicator](#security-indicator)), and the amber warning banner sits beside it, inside the title tab (above the shield on Home), so it covers no values.

### Touch

- **Swipe left/right:** next or previous screen, with wrap-around.
- **Tap:** acknowledges an active alert. 
- **Long-press 2 s:** reset peaks (screen 4), or open settings (screen 5) when stopped.
- Targets are at least 80 px; nothing important sits in the outer 20 px of the circle.
- The last screen used is saved in NVS (only when it changes) and restored at the next start.
- No auto-return: the dash stays on the screen the driver picked.

### Fuel blend

Settings > Fuel (a FUEL button on Settings, so only when the car is stopped) sets the fuel blend that Node A writes into every log, so the log says which fuel the engine ran on (James, 2026-12-20: set it and log it, no other display; the dash does not show air pressure or temperature either).

- **Fuel 1 and fuel 2:** two fuels, each an octane number 80-120 with a - and + stepper (defaults 110 and 93). A slider sets fuel 1's share in 5 % steps (fuel 2 is the rest). The big line shows the blend as text, for example "75% 93 + 25% 110", and under it "ABOUT 97.3 OCTANE" (a straight-line estimate). 100 % 110 is the slider at 100 %.
- **Save** sends command 2 "set fuel" to Node A (0x602, answer on 0x681; `FuelSetter` in `lib/p914_dash`, resent after 0.5 s, up to 4 times) and the status line says SAVING..., then SAVED: GOES INTO THE LOGS, or why not (ENGINE RUNNING: NOT SAVED, ENGINE NODE REFUSED IT, ENGINE NODE DID NOT ANSWER). **Back** leaves without sending. Nothing is saved on the dash itself: Node A keeps the blend in its NVS and sends it in 0x107, which is how the screen opens on what is saved ("NOT SET YET: LOGS SAY SO" until the first save).
- Layout in `lib/p914_dash_ui/src/screen_fuel.cpp`; the picture is `docs/screens/16_settings_fuel.png`.

### Garage Wi-Fi

Settings > Wi-Fi (a WI-FI button on Settings, so only when the car is stopped) has one checkbox: ask Node A to open or close its garage Wi-Fi ([wifi_service.md](wifi_service.md)). The dash has no say in whether the radio starts; Node A's own rules decide.

- Ticking or clearing it sends command 3 "garage Wi-Fi" to Node A (`WifiLink` in `lib/p914_dash`, resent after 0.5 s, up to 4 times). While the screen is open the dash also asks once a second how things stand, so the screen follows the session by itself.
- The words come from `dash::wifiView()` (native tests): WAITING with what to do (TURN THE IGNITION OFF), WI-FI ON with the network name to join and the address to open, DEVICE CONNECTED, UPDATING, WI-FI OFF with the reason it closed or cannot start (for example SET THE PASSWORDS OVER USB), or NO ANSWER when Node A is not heard for 5 s.
- The passwords are never shown and never sent on CAN. The dash does not save the checkbox: every session is asked for by hand.
- **Icon:** every screen shows a small Wi-Fi symbol right of the security shield while Node A's Wi-Fi is not off: amber = waiting for the ignition or engine, white = open with nobody connected, green = a device connected or an update running (`dash::WifiLink::icon()`). It follows the Wi-Fi byte in 0x1F0, sent every 4 s, so it can lag by that much; it hides after 12 s without one. Pictures `24_wifi_icon_home.png` and `25_wifi_icon_tab.png`.
- Layout in `lib/p914_dash_ui/src/screen_wifi.cpp`; pictures `docs/screens/21_wifi_waiting.png` and `22_wifi_on.png`.

## Screen brightness

Settings has a "SCREEN BRIGHTNESS" slider for the backlight, 10 % to 100 % (default 80 %), at the top of the screen and apart from the shift light's controls (James, 2026-12-25). It applies as the finger moves and is saved in Node B's NVS (`lcd_pct`) when the finger lifts. The minimum keeps a dimmed dash readable. While a critical alert is flashing (not yet acknowledged) the screen is never dimmer than 80 %, the same idea as the shift light flashing at full brightness. A failed boot check is shown at 80 %. There is no automatic day/night dimming.

## Shift light

The 28-LED WS2812B strip (BTF-Lighting 60 LEDs/m, IP30, cut to 28 LEDs, about 18.4 in) is a bar graph that fills from both ends towards the middle as RPM rises. **Node C drives it** (see [node_c.md](node_c.md) "Shift light" for the wiring): it takes the RPM straight from 0x100 (50 Hz), and the dash sends the switch, brightness and alert flash in 0x400 at 20 Hz.

| RPM band | LEDs |
| --- | --- |
| Below 1000 | Off |
| 1000 to 7500 | One pair (one LED from each end) per 464 RPM, 14 pairs, meeting in the middle at 7500. Pairs that start below 5000 RPM are green (9 pairs), below 6500 yellow (3 pairs), from 6500 red (2 pairs) |
| Between steps | The next pair glows in proportion to how far the RPM is through its 464 RPM step, so the bar moves smoothly |
| 7500 and above | Strip full, no flash |

- RPM stale or engine stopped: LEDs off. An RPM sent as fault with its value (over Node A's plausible limit, 8500) still drives the strip, so it stays full on an over-rev.
- When the dash starts talking (power-on), one 1 s sweep shows every LED works.
- Settings screen: a "SHIFT LIGHT" checkbox (unticked = no RPM fill; tap the box or the words) and a "SHIFT LIGHT BRIGHTNESS" slider from 5 % to 100 % (100 % = the full brightness the 2 A strip supply allows). Both apply live and are saved in Node B's NVS (`led_on`, `led_pct`) when the finger comes off the slider or the box is tapped.
- A critical alert always flashes the strip red at full brightness, even when the box is unticked.

## Alerts and takeovers

Every critical alert in the table below (not only oil pressure) puts a thick red ring (48 px, about a fifth of the radius) around the edge of the screen, flashing at 2 Hz, with the alert name and live value in large type in the middle, and sounds the buzzer. A warning shows an amber banner at the top, on two short lines: inside the title tab in place of the screen name, or above the shield on Home. Alerts are evaluated at 20 Hz on Node B, with a hold time before raising and hysteresis before clearing, so a single noisy reading never fires one.

### Thresholds

Starting values for the Type 4, adjustable in settings.

| Alert | Level | Raise when | Hold | Clear when |
| --- | --- | --- | --- | --- |
| Low oil pressure | Critical | Engine running over 3 s and oil under 7 psi, or under 25 psi above 3000 RPM | 1 s | 3 psi above the limit |
| High CHT (either head) | Warning / Critical | Over 450 F (232 C) / over 500 F (260 C) | 3 s | 20 F below |
| High oil temperature | Warning / Critical | Over 230 F (110 C) / over 250 F (121 C) | 5 s | 10 F below |
| High transmission temperature | Warning / Critical | Over 250 F (121 C), where the fluid starts to degrade / over 275 F (135 C), where it breaks down and damages the seals (James, 2026-12-25) | 5 s | 10 F below |
| Lean under load | Warning | AFR over 15.0 with MAP over 80 kPa | 0.5 s | AFR under 14.5, or MAP back to 80 kPa or less |
| High EGT | Warning | Over 1600 F (870 C); depends on probe position | 2 s | 50 F below |
| Not charging | Warning | Engine running and battery under 13.0 V | 30 s | Over 13.3 V |
| Overcharging | Critical | Battery over 15.0 V | 2 s | Under 14.7 V |
| Low fuel | Warning | Fuel level under 12 % | 10 s | Over 15 % |
| Low fuel pressure | Warning | Engine running and fuel pressure under 2.0 psi (carbs, regulator 2.5 to 2.8 psi); high warning over 3.5 psi, which can push past the float needles | 1 s | Back between 2.3 and 3.2 psi |
| Over-rev | Warning | RPM over 7600 (the distributor limiter holds the engine at 7500, so only a failed limiter gets here) or 0x100 RPM fault | none | Under 7500 |
| Knock | Warning | 0x110 `level` = 1 (a knock event in the last second). The banner names the side: "KNOCK CYL 1-2", "KNOCK CYL 3-4" or "KNOCK" when both | none (Node E already debounces) | `level` back to 0 |
| Heavy knock | Critical | 0x110 `level` = 2 (3 or more events a second for 2 s). The ring shows "HEAVY KNOCK" and the side | none | `level` below 2 |
| Node lost | Warning | No heartbeat from a fitted node for 3 s. Warning, not critical, because analog gauges back up everything critical. The amber banner names the node, e.g. "ENGINE NODE LOST", stays on screen until it returns, and the affected values show grey dashes | none | Heartbeat back |
| Sensor fault | Warning | A fitted signal goes to fault state or goes silent (stale). Not raised while its node is lost (the node-lost banner covers it) | 1 s | State OK |

### Knock display

Agreed 2026-12-14 with the knock node (Node E, [architecture.md](architecture.md#node-e-knock-monitor)); built in the dash knock change, after Node E.

- **Tuning screen:** one bar per bank (cyl 1-2, cyl 3-4), 0 to 2x the threshold, from 0x110 `ratioN_x10` / `threshold_x10`, so the threshold sits in the middle of the bar. The bar holds its peak for 1 s. Under 75 % of the threshold it is green (under 1.5x at the default 2.0x threshold; James, 2026-12-15, so a healthy engine at about 1.0x reads green), up to the threshold amber, above it red. The split is `KnockBarConfig::amber_from`. A bank that is not fitted is hidden; stale shows grey dashes.
  - Drawn as a segmented bar like the MAP and TPS bars in James's Engine tuning design: lit segments up to the live reading, each segment coloured by where it sits on the scale (green, amber, red, as above), and a marker line at the held peak. The number shown beside it is the held peak (for example "1.4x").
  - A bank that reads OK with no value (0xFF: listening, but no spark on that bank in the last 50 ms, common at idle) counts as 0, so the held peak still drops back after 1 s.
  - The bar needs a valid threshold from Node E; without one it shows dashes.
- **Alerts:** as in the table above. Node E lost is a node-lost warning ("KNOCK NODE LOST"); a bank in fault is a sensor fault ("SENSOR FAULT KNOCK 1-2"). 0x110 stopping while Node E's heartbeat continues is also a sensor fault. A bank that Node E reports stale (not ready: engine stopped, outside the rpm range, still learning) is normal and raises nothing.
  - **Side:** 0x110 has one `level` for both banks, so the dash names the side from the event counters: a bank whose counter rose in the last 2 s (`knock_side_window_ms`) counts. One bank: "KNOCK CYL 1-2" or "KNOCK CYL 3-4"; both or neither: "KNOCK". HEAVY KNOCK names the side the same way.
  - HEAVY KNOCK replaces the KNOCK banner while it is active (like CHT CRITICAL replaces CHT HIGH). An unknown `level` (0xFF, frame missing, Node E lost) clears both; no hold time, because Node E already debounces.
  - The alert value is the louder bank's live ratio.
- **Peaks screen:** the highest ratio per bank and the number of knock events per bank since the last peak reset (counted from the wrapping 0x110 counters). The dash adds up the counter differences frame by frame; after a gap longer than the stale time (Node E restarting) it starts again from the new counter value instead of counting the jump. Only OK readings count towards the highest ratio.
- **Log:** nothing extra: the SD black box on Node A records 0x110 and 0x111 like every frame.

### Behaviour

- **Priority:** critical beats warning. When several criticals are active, low oil pressure shows first, even if another was raised later (James, 2026-12-25); without it the newest critical shows. A new critical still restarts the flashing and beeping, and a counter shows how many others are active.
- **Acknowledge:** a tap stops the flashing and the buzzer and brings back the normal screen inside the ring, but a red ring stays, steady and thin (10 px, so it covers no readings), with the alert name and value on it, until the condition clears. It cannot be dismissed while the fault is still there. If the same alert clears and returns, the flashing ring and buzzer come back.
- **Buzzer:** critical only, 3 short beeps, repeated every 10 s until acknowledged. It uses the on-board buzzer through the I/O expander.
- **No false alarms on bad data:** an alert rule only runs on a signal whose state is OK. A stale or faulted sensor raises "sensor fault" instead of "low oil pressure".
- **Engine-off:** oil pressure, charging and fuel pressure alerts stay quiet while the engine is stopped (0x101 bit 0 or RPM 0), so key-on does not set them off.
- **Display only:** Node B never asks any node to cut ignition or fuel.
- **Shift light backup:** during a critical alert, all 28 LEDs flash red at 2 Hz (this takes priority over the shift pattern until acknowledged), so the alert is seen even when eyes are on the road.

## Security indicator

James asked on 2026-12-14 for a small, simple symbol showing that security is active and working. It is a shield icon, about 32 px, at the top centre of every screen, just inside the critical-alert ring so it stays visible during an alert. The amber warning banner sits beside it in the title tab (above it on Home).

It reads only Node C's heartbeat (0x703) and the `immobilizer_state` byte in 0x310 ([can_map.md](can_map.md)). It is status only: the dash has no way to arm, disarm or trigger the immobilizer, and nothing on CAN can cut the engine (decision 1).

| Icon | Meaning | When |
| --- | --- | --- |
| None | Security not fitted | Node C is not marked fitted in settings (same rule as not-installed sensors: hidden, no warning) |
| Dim grey shield | Starting | Node C fitted but not heard yet (first 3 s), or still booting |
| Green shield with tick | Armed and working | Armed, Node C running normally, cellular link up |
| Grey outline shield | Disarmed | Security switched off |
| Red shield with lock | Restart blocked | The immobilizer is holding the engine off |
| Red shield with lock and "!" | Block pending | A stop command was accepted while the car was running or moving; the next safe restart will be blocked (0x310 mode 4) |
| Amber shield with "!" | Not confirmed working | Node C lost, faulted or degraded, protocol mismatch, no 0x310 for 3 periods, immobilizer fault, or armed with no cellular link |

Diagnostics also shows Node C's cellular signal as four small bars in the SECURITY panel (`dash::cellBars()`, from the heartbeat's `node specific` byte): 1 bar (amber) under 10 of 31, 2 from 10, 3 from 15, 4 from 20; all dark with no network; hidden when unknown.

The Diagnostics screen shows the reason in words (for example "NO LINK" or "NODE LOST"). Losing Node C also raises the usual amber banner, "SECURITY NODE LOST". The dash names Node C "SECURITY" and Node F "GPS" (James, 2026-12-25). The icon never flashes and never sounds the buzzer: it is a glanceable status, not an alert.

## Sensor states and startup

Every value on screen shows its state, so a bad reading never looks like a real one.

| State (from the status byte) | How it shows |
| --- | --- |
| OK | Normal value in white, gauge needle live |
| Stale (no frame for 3 periods, or sender says stale) | `---` in grey, needle parked at zero |
| Fault | Last value in amber with a small `!`, plus a sensor-fault warning |
| Not fitted (switched off on the Sensors screen) | Tile hidden, no warning, no alert; a screen with nothing fitted stays in the swipe loop and says NO SENSORS FITTED (issue #79) |
| Sender node offline | Every value from that node goes stale, plus a node-lost warning |

A heartbeat with a different protocol version shows a permanent banner, "Node A protocol mismatch", and the dash keeps decoding only the frames it understands.

### Installed sensors

Sensors arrive one at a time, so a missing sensor is normal until it is installed. Each sensor channel has an **installed** flag:

- **Not installed:** Node A sends it as not fitted (status 3, not-available value). The dash hides it, raises no warning, and the logger does not count it as a fault.
- **Installed:** Node A reads it normally. If it then goes open circuit, out of range or silent, it reports fault or stale, and the dash raises a sensor-fault warning naming it.

The flags live on Node A, in its NVS settings, so the dash, the SD log and any future node agree on what is fitted. All channels start as not installed, except RPM. Node A sends the list in its diagnostics, so the dash always shows Node A's current list.

A **Sensors** screen, opened from Settings (so only when stopped), lists every channel with an on/off switch and its live value and state, which helps when wiring in a new sensor. The switches open on Node A's own list, which it repeats every few seconds in 0x1F0; until the first one is heard the heading says WAITING FOR ENGINE NODE and Save sends nothing. Changing switches and tapping Save sends one "set installed" command (0x602, command 1, target Node A) with every channel that differs from that list, and Node A answers on 0x681 ([can_map.md](can_map.md#commands)). `dash::InstalledSetter` in `lib/p914_dash` does the sending: it repeats the command after 0.5 s without an answer (or after "busy"), gives up after 4 tries, and ignores answers meant for another request. The heading line shows how it went, as on the Fuel screen: SAVING..., SAVED, ENGINE RUNNING: NOT SAVED, ENGINE NODE REFUSED IT or ENGINE NODE DID NOT ANSWER; the next tap on a switch brings the heading back. Node A refuses the change while the engine turns, and the switches then go back to Node A's list, which comes back in every answer. The 5 V supply monitor has no switch here and is never changed from the dash. **Back** leaves without sending. Save also stores the Nodes switches on the dash itself (see "Dash firmware").

### Startup

1. **Boot check** (hardware gate): flash/PSRAM, display, touch, I2C devices, CAN transceiver, supply voltage, reset reason. On failure the dash shows a red failure screen with the reason and stays out of normal operation.
2. **Splash**, fixed 3 s: the local startup picture, or "914" and the firmware version; shift light sweep.
   **Startup check**, 5 s by default: nodes and sensors with a status each, then Home (see Design references).
3. **Waiting:** screens open at once, with values grey until Node A's first heartbeat and frames arrive. A line reads "Waiting for engine node" until then; MPH reads "No GPS fix" until 0x301 reports a fix.
4. The last-used screen opens. The RTC is set from 0x050 once GPS time arrives.

After an unexpected reset (watchdog, panic or brownout), the diagnostics screen records it and a warning shows for 10 s.

## Software structure

LVGL 9, pinned to one exact release: 9.6.0 is the newest on the [ESP Component Registry](https://components.espressif.com/components/lvgl/lvgl/versions/9.6.0~1/readme) today; re-check and check the docs with Context7 when the build starts. Same toolchain as Node A (espressif32 9.0.0, Arduino-ESP32 4.0, IDF 6.1).

### Layout in the repo

- `lib/p914_can`: shared, unchanged; Node B uses its decode functions.
- `lib/p914_dash` (no Arduino or IDF headers), native-tested:
  - `dash_store`: receive-side store. Decodes 0x100-0x105, 0x110, 0x301, 0x310 and heartbeats with `lib/p914_can`, marks values stale after 3 missed periods, tracks fitted nodes and node loss (3 s, with a 3 s start-up grace), protocol mismatch and engine running (an RPM over Node A's plausible limit, sent as a fault with its value, still counts as running).
  - `alerts`: every rule in the thresholds table with hold and hysteresis, engine-off gating, sensor-fault and node-lost warnings, acknowledge, ring state, 2 Hz flash, buzzer pattern and the shift-light override. Thresholds live in `AlertConfig` (metric) so settings can change them.
  - `shift_light`: LED colours for the RPM pattern, the critical override, the boot sweep and the 300 mA current cap.
  - `security`: the security icon state.
  - `units`: C to F, km/h to MPH, kPa to psi.
  - `knock_view`: the two knock bars (scale, colours, 1 s peak hold, segment colours) and the knock part of the Peaks screen. The store decodes 0x110 into the knock banks and counts events; the alert engine raises KNOCK / HEAVY KNOCK and KNOCK NODE LOST.
  - `peaks`: max RPM, CHT per head, EGT and oil temp, and min oil pressure above 2000 RPM, from OK readings only, except that an RPM sent as fault with its value (over 8500) counts for max RPM and for the above-2000 condition; reset by the long-press.
  - `dash_view`: the display model. `buildView()` turns the store, alerts, knock bars and peaks into what each screen draws: text in display units, tone (white, amber, red, amber "!" on fault, grey dashes when stale), hidden when not fitted, gauge fractions, alert ring and banner text. Every rule about how a value looks lives here, so it is unit tested.
- `lib/p914_dash_ui` (LVGL 9.6.0, no Arduino or IDF headers): the screens. `DashUi::create()` builds every screen once; `update(DashView)` changes only what changed; touches come back as events (tap, long-press, screen changed, Sensors switches). One file per screen (`screen_home.cpp`, `screen_critical.cpp`, `screen_tuning.cpp`, `screen_peaks.cpp`, `screen_diag.cpp`, `screen_sensors.cpp`), `overlay.cpp` for the tab, shield, banner, dots and alert ring, `widgets.*` for the drawn segmented arcs and bars, `theme.*` for colours. `conf/lv_conf.h` is the LVGL configuration. Fonts are Chakra Petch (SIL Open Font License), generated by `tools/fonts/gen_fonts.sh` into `src/fonts/`: digits only at 110 and 44 px, digits and capitals at 64 px, full text at 32, 24 and 18 px.
- `src/node_b/`: `pins.h`, `config.h`, `dash_hw.*` (I/O expander, ST7701 display on the RGB bus, backlight, GT911 touch, buzzer), its own part of the board self-test (`board_checks.*`), the bring-up firmware in `bringup/` (env `node_b_bringup`, see "Board bring-up"), and the dash firmware (env `node_b`, see "Dash firmware"): `main.cpp` and `lvgl_port.*` (LVGL display and touch on the board; the touch input sets a 2 s long-press time). The CAN driver, boot info and the checks every board shares are in `src/shared/`.

### Tasks

| Task | Priority | Period | Job |
| --- | --- | --- | --- |
| can_rx | 5 | blocks, 100 ms timeout | Decode frames into the dash store |
| shift_light | 4 | 10 ms | RMT output to the WS2812B |
| alerts | 4 | 50 ms | Evaluate rules, drive the buzzer |
| ui | 2 | 10 ms | Copy a snapshot of the store, update widgets, run the LVGL timer handler; the only task that touches LVGL |
| heartbeat | 1 | 1 s | Send 0x702 |

Fitted nodes: Node A always counts as fitted. The other nodes come from Sensors > Nodes, saved in the dash's NVS (key `nodes`), so a fitted node that never starts shows as LOST. A node that is not switched on there still counts as fitted from its first heartbeat until power-off, so a new node (Node F, for example) appears by itself; switching off a node that is still talking has no effect until it is unplugged. All tasks feed the watchdog and use `vTaskDelayUntil`. The store is shared through a spinlock; the UI copies a snapshot instead of holding the lock while drawing.

### Memory and drawing

- Two full 480x480 RGB565 frame buffers (450 KB each) in PSRAM, allocated once at boot, with bounce buffers in internal RAM to avoid flicker.
- All screens are created at boot; swiping only shows and hides them, so there is no heap allocation while driving. LVGL gets a fixed memory pool at boot.
- Big-digit fonts contain only the digits and a few symbols, to save flash.
- Target 30 fps for gauge updates. Touch, RTC, IMU and the I/O expander go through one I2C bus wrapper with a mutex.

### Board bring-up

Hardware gate (CLAUDE.md): flash `env:node_b_bringup` (`src/node_b/bringup/`) first on every new 2.8C board, after any repair, and before the car. There is no Wokwi build; Wokwi has no model of this board.

**Schematic check (2026-12-15)**, from Waveshare's board page and its demo code:

- The board has two USB-C ports. "UART" goes through a CH343P USB-serial chip to UART0 (GPIO 43/44) with automatic download, so it flashes and carries the console (Windows: "USB-Enhanced-SERIAL CH343"). The other port is the ESP32-S3's native USB on GPIO 19/20, the same two pins as D-/D+ on the 12-pin header. Node B uses 19/20 for CAN, so the native port is never used and nothing may be plugged into it in the car. Builds set `ARDUINO_USB_CDC_ON_BOOT=0`.
- GPIO 0 is on the header ("IO0") and on the BOOT button, with 1 uF (C23) to ground and the auto-program transistor on it. Leave it unwired.
- The LCD bus uses board-fixed pins that are on our general reserved list: 3, 45 and 46 (strapping) and 38 and 48. That is the board's wiring, not our choice; `src/node_b/pins.h` lists them all.
- I/O expander TCA9554 (0x20): EXIO1 LCD reset, EXIO2 touch reset, EXIO3 LCD chip select, EXIO4 TF card D3, EXIO8 buzzer. Touch GT911 (0x5D, INT on GPIO 16), RTC PCF85063 (0x51), IMU QMI8658 (0x6B), all on I2C GPIO 15/7. Battery ADC on GPIO 4 through a 1/3 divider. The ST7701 set-up link (3-wire, 9-bit) shares GPIO 1/2 with the TF card and is used only at boot.

**Set-up:** bare board, USB-C in the UART port, one jumper wire D- (GPIO 19) to D+ (GPIO 20) on the 12-pin header.

**What it checks:** the same chip, flash, PSRAM, RAM, NVS, CAN loopback (through the jumper), CAN bus and reset-history checks as Node A; GPIO 19 and 20 following each other through the jumper both ways and GPIO 0 (the BOOT button) reading high; the battery ADC giving a reading below the rail. Then the dash parts, which are not among the 16 CAN board-check bits: all four I2C chips answer, the display starts, the backlight fades in over red, green, blue and white bands (look), the buzzer beeps twice (listen), the GT911 gives its product ID, and a tap on a yellow square in the middle of the screen (30 s; no tap is a warning). The result goes to NVS (`bringup_ver`). Afterwards the screen stays green for a pass or red for a fail, and draws a dot wherever it is touched; the summary line repeats every 10 s.

Backlight and buzzer cannot be measured by the board: their PASS line says what to look or listen for, and the person running it judges.

### Dash firmware

Env `node_b` (`src/node_b/main.cpp`). Step 1 (2026-12-15) runs the screens of `lib/p914_dash_ui` on the board, fed from CAN through `lib/p914_dash`.

- **Boot check** at every start (hardware gate): `board_checks::runBootCheck()` (chip, flash and PSRAM size, a 128 KiB PSRAM pattern, internal RAM, NVS, CAN loopback, reset history, and a bring-up pass v1 or later recorded on this board), then the I2C chips, display, backlight and touch. Any failure: the screen shows "BOOT CHECK FAILED" and the failed checks, no values are drawn, only the heartbeat (state 3, fault) is sent, and the console repeats the reason every 5 s. If CAN loopback failed, the dash stays off the bus.
- **Drawing:** LVGL renders into a 40-line partial buffer in internal RAM; the flush copies it into the RGB panel's single PSRAM frame buffer (with the bounce buffers from bring-up). LVGL's 1792 KiB pool is allocated once in PSRAM by `lv_init()` through `LV_MEM_POOL_ALLOC` (`lib/p914_dash_ui/conf/lv_pool.h`). The two-frame-buffer, tear-free set-up in "Memory and drawing" is a later step.
- **Redraw cost:** letting LVGL draw every part of the Home dial took about 230 ms for the whole face and 22-28 ms for a slice. The two finished faces are painted at boot (and when the scale or shift point changes); when the needle moves, `HomePage::compose()` picks the lit or unlit face on each side of the needle and draws the needle, only between the old and new positions, and LVGL copies that slice to the screen: 4-6 ms of LVGL drawing in the bench sweep (2026-12-23), about 5-8 ms more for `compose()`, 65 frames a second. `node_b_render` checks on every PR that these partial redraws match a full redraw pixel for pixel. Setting an LVGL style redraws the object even if the value is the same, so per-update code must compare first. The status line has a `[DRAW] N frames in 5 s, avg, max` line in front of it to spot a slow screen.
- **Needle:** moves once per picture of the panel (vsync, about 65 Hz) to the newest 0x100 in the store, smoothed by `dash::NeedleGlide` (60 ms time constant, `cfg::kNeedleGlideMs`). Only the needle is smoothed; alerts, peaks and the shift light use the raw reading.
- **Tasks:** `ui` (priority 2, woken by the panel's vsync through `dash_hw::notifyOnVsync()`, not by `vTaskDelayUntil`, so every picture gets one even needle step; without a vsync it runs every `cfg::kVsyncTimeoutMs`. Each pass moves the needle, runs the LVGL timers and draws at once; every 50 ms on average (`dash::Periodic`: on the third or fourth vsync, so lateness does not add up) it copies the store under its spinlock, runs the alerts, knock bars and peaks, builds the view, updates the screens and drives the buzzer), `can_rx` (5, decodes frames into the store), `can_health` (3, 50 ms: bus-off recovery with backoff and a cap, status line every 5 s), `heartbeat` (1, 0x702 at 1 Hz), `update` (1, firmware updates through Node A, [wifi_service.md](wifi_service.md#as-built-step-5); the radio is off otherwise), `console` (1, USB commands for them). Step 1 folds the alerts task into the UI task.
- **Touch:** swipe changes screen, tap acknowledges alerts (on Home it also swaps RPM / MPH when no critical alert is showing), hold 2 s on Peaks resets the peaks, hold 2 s on Diagnostics opens Settings (refused while the engine runs), whose SENSORS button opens Settings > Sensors. Diagnostics says so along its bottom ("HOLD 2 s: SENSOR SETUP"). Buttons and touch hints are yellow (`colour::kNav`, James 2026-12-25) so they stand apart from readings; amber stays for warnings.
- **Shift light:** the dash sends 0x400 to Node C with every view update (20 Hz): switch, brightness and alert flash. It drives no LEDs itself.
- **Motion sensor:** the `motion` task (priority 4, 50 Hz) reads the board's QMI8658 accelerometer and gyro through the I2C wrapper and sends 0x401 and 0x402 ([can_map.md](can_map.md#field-details)); Node A's logger records them like every received frame. `src/node_b/motion_sensor.*` is the driver; register values (QST data sheet 13-52-25), conversions and fault rules are in `lib/p914_motion` with native tests. The chip measures at 897 Hz with its own 24 Hz filter, so engine vibration does not alias into the 50 Hz log. The driver sets the chip up again after 3 missed readings, and a chip that restarted by itself is noticed because it stops flagging new data. A reading is given up after 10 ms if the touch panel holds the bus. The two bytes of a value are not locked while they are read, so a rare single sample can be off by 0.06 g or 4 deg/s. Axes are the sensor's own; mapping them to the car waits for the dash's mounting angle.
- **Not yet:** automatic day/night brightness, shift RPM, units and alert limits from settings, the last screen in NVS (the dash always opens on Home, RPM big), RTC, the needle sweep at start-up.

**On the bench with no other node** (and the GPIO19-GPIO20 jumper, which the CAN loopback check needs until a transceiver is fitted): every value is grey dashes, the amber banner reads "ENGINE NODE LOST" (after the 3 s start-up grace), Diagnostics shows ENGINE LOST and DASH RUNNING, and Critical and Engine tuning say NO SENSORS FITTED; all five screens can still be swiped to. The heartbeat gets no acknowledgement, so the status line shows CAN in error-passive with TX failures counting up: normal without another node.

**Flashing:** VS Code, PlatformIO env `node_b`, USB-C in the UART port, Upload (the arrow), then Monitor at 115200. Expected console: the board check lines all `[PASS]` (except `can_bus` which is not run at boot), "Dash running", then a `[DRAW] ...` line, a `[MEM] ...` line (free memory, as on Node A), a `[MOTION] g x=... y=... z=... (ok) | deg/s ...` line and a `[DASH] screen=Home engine node=not heard | CAN ...` line every 5 s.

### Before hardware

`lib/p914_dash` and its native tests run on the PC. The screens are previewed without hardware as below.

### Screen previews

Wokwi cannot simulate this board, so `env:node_b_render` (native) draws every screen to a PNG: `src/node_b/render/main.cpp` builds the real `lib/p914_dash_ui` screens on an in-memory 480x480 RGB565 LVGL display, feeds made-up car data through the real CAN decode, alert and view code (the native test bench, `test/node_b_dash_bench.h`), and writes one PNG per screen and state, with the round edge, plus `contact_sheet.png`.

- CI job **Dash screens** runs it on every PR and uploads the PNGs as the `dash-screens` artifact. It also notes when they differ from the copies in `docs/screens/`.
- `docs/screens/` holds the current pictures, so the PR and the wiki can show them. Refresh them when the look changes: `pio run -e node_b_render`, then `.pio/build/node_b_render/program docs/screens` (needs a C compiler), or copy them from the CI artifact.
- The pictures are close to the real panel (same LVGL, fonts, colour depth and size) but not identical: brightness, colour and viewing angle are tuned on the board.
