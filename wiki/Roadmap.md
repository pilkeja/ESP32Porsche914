# Roadmap

Work is grouped into GitHub [milestones](https://github.com/pilkeja/ESP32Porsche914/milestones). A milestone is closed when everything in it is merged.

| Milestone | What it delivers | Status |
|---|---|---|
| **M1 Foundation and RPM** | CAN driver with error recovery, architecture and CAN map, shared message library, SignalStore and frame table, heartbeat, RPM sensor | Done |
| **M2 Board self-test** | A bring-up program flashed first on every new board, plus a quick check at every boot. A board that fails never runs live. | Done (PR 5, PR 6) |
| **M3 Analog sensors** | Oil and fuel pressure, MAP, throttle, air/fuel ratio, battery and 5 V supply, with an installed switch and calibration per sensor | Done (PR 10) |
| **M4 SD card logging** | Full-bus black box on Node A, one file per drive ([[SD Card Logging\|SD-Card-Logging]]) | Done (PR 15) |
| **M5 Settings and slow channels** | Saved settings (the installed switches and calibration arrive early, in M3), fuel level and oil temperature via the ADS1115, and the dash's Sensors screen switching sensors on and off over CAN | Done (PR 13, PR 17, PR 26) |
| **M6 Thermocouples** | Cylinder head and exhaust temperatures | Done (PR 12) |
| **M7 Dash display (Node B)** | Round touch display with gauges, shift light and alerts | In progress: the screens were redesigned to James's pictures and run on the real board, listening on CAN ([[Dash Display|Dash-Display]]). The RPM dial and the 28-LED shift light (driven by the security board) work on the bench with test pulses; the shift light was run at a low current limit, so the full limit and the alert flash are still to be tested. Settings has screen brightness, the shift light, the fuel blend and which sensors are fitted. Next: shift RPM, units and alert limits, and trying the newest changes on the real screen |
| **M8 GPS and cellular (Node C)** | GPS speed and position, clock sync, cloud upload, immobilizer | In progress: steps 1-3 built on the first board. Reworked 16 Dec 2026: the security board becomes the T-SIM7080G and the BN-220 gets its own [[GPS Node\|GPS-Node]]. The new board passed its self-test on 24 Dec 2026 and shares the CAN bus with the engine node and the dash on the bench. The immobilizer and the board's sleep and wake were tried on the bench on 25 Dec 2026. The GPS node's firmware is built and waits for its board. The key-off timer rule, texting, the parked position, tracking and sleeping on its own battery are built; texting waits for a SIM card to be tried ([[Security and GPS\|Security-and-GPS]]) |
| **M9 Knock sensing** | Node E listens for knock with two sensors and a TPIC8101 chip, and the dash shows it ([[Knock Sensing|Knock-Sensing]]). Near term | In progress: knock node firmware and the dash's knock bars and alerts built and tested on the PC; real-board and in-car tuning next |
| **M11 Garage Wi-Fi** | Download the SD card logs to a phone or PC over Wi-Fi, and install signed firmware updates without a USB cable, only while the car is parked with the key off ([[Wi-Fi and Updates|Wi-Fi-and-Updates]]) | In progress: log download, signed updates for Node A and the key-off handling are built and testable in Wokwi. The car's power supply is designed (no custom board) but not built. The dash's Wi-Fi switch and updates for the dash and knock boards are built. On 26 Dec 2026 the hotspot, the page and a wireless dash update worked on the real boards. Next: wireless updates of Node A and the knock node, and downloading a real log |
| **M12 Tuning data (air and fuel)** | Air pressure, temperature, humidity and the fuel blend in every log | Built (PR 58); the real sensor and its mounting spot are still to be tried |
| **M13 More engine sensors** | Exhaust temperature for cylinders 3&4 and transmission temperature | Built (PR 66), with a transmission temperature alert on the dash (warning at 250 F, critical at 275 F); the parts and the gearbox port are still open |
| **M14 Supply monitor** | Volts and amps feeding the telemetry boards, shown on the dash's Diagnostics screen ([[Sensors]]) | Built. The real module reads voltage on the bench (26 Dec 2026); its current reading still has to be checked |
| **M15 G-forces and turn rate** | The dash board's own motion sensor recorded in every log, for tuning and handling ([[Sensors]]) | Built, not yet tried on the board. Matching its directions to the car waits until the dash is mounted |
| **M10 Chassis node (Node D)** | Suspension travel | Future, much later |

## Future ideas

These are ideas we'd like to come back to. They aren't part of the current plan or any milestone yet, and nothing is built for them.

- **Battery charging current.** Today the dash judges charging from the battery voltage. Measuring the alternator's current would need its own high-current sensor in the alternator wire. The INA226 module James has can't do it: it stops at about 8 A, so it measures the supply to the nodes instead (M14). See the [architecture notes](https://github.com/pilkeja/ESP32Porsche914/blob/main/docs/architecture.md#future-enhancements).

## The hardware gate

Nothing goes onto a real board, or into the car, until that board has passed the self-test from M2. Until then everything is tested in Wokwi and with the PC unit tests.

## Done so far

- **PR 1:** moved CAN to the current ESP-IDF driver and added safe bus-off recovery.
- **PR 2:** wrote down the architecture and CAN map.
- **PR 3:** built the foundation: shared CAN library, SignalStore, frame table, heartbeat, watchdog.
- **PR 4:** RPM sensor on GPIO 21.
- **PR 5:** made the board self-test a rule before any real hardware.
- **PR 6:** built the board self-test: bring-up firmware plus a check at every boot.
- **PR 7:** started this wiki and the labels and milestones.
- **PR 8 and 9:** wrote the dash display design and built its alert, shift-light and security logic.
- **PR 10:** analog sensors (oil and fuel pressure, MAP, throttle, air/fuel, battery, 5 V supply) with installed switches and calibration.
- **PR 11:** automatic build and test checks on every PR.
- **PR 12:** cylinder head and exhaust temperatures (thermocouples).
- **PR 13:** oil temperature and fuel level through the ADS1115.
- **PR 15:** SD card black box that records every CAN frame.
- **PR 16:** Node C step 1: its own board self-test and heartbeat.
- **PR 17:** choose your oil temperature and fuel sender type from a list.
- **PR 22:** the dash shows knock: a bar per side, KNOCK and HEAVY KNOCK alerts, and knock on the Peaks screen.
- **PR 24:** Node C step 3: the immobilizer logic: relay, key sense, relay check, hidden button and USB commands.
- **PR 25:** all the dash screens built and drawn as pictures on every PR.
- **PR 26:** the dash can switch sensors on and off on Node A over CAN (only with the engine stopped).
- **PR 32:** the dash board gets its self-test: screen, touch, backlight, buzzer, memory and the CAN pins, run on the real board.
- **PR 33:** the dash screens run on the real board, fed from CAN, with a start-up check every time.
- **PR 27:** the plan for garage Wi-Fi: log download and safe firmware updates.
- **PR 71 to 74:** the first bench test of RPM from pulse to dash. A spare board makes the engine pulses ([[Bench RPM Test|Bench-RPM-Test]]), and the dash's RPM dial now moves smoothly and shows its colour gradient.
- **PR 76 and 77:** the security board now drives the shift light, because the dash board has no pin that can. Its first self-test on the real board also found two pins already in use by the camera connector, so two inputs moved. On the bench, the engine node, dash and security board ran together with no new CAN errors, and the lights followed the RPM dial.
- **Air and fuel logging:** the logs now record the air pressure, temperature and humidity, and the fuel blend you set on the dash (Settings > Fuel).
- **Security and GPS rework:** the plan for the T-SIM7080G security board and a separate GPS node.
- **PR 64 and 65:** the car power supply design: one fused feed, a latched relay, and a small converter beside each box.
- **PR 81 to 83:** GitHub now taps through the dash screens and starts Node A in the simulator on each change.
- **PR 85 to 88, 90 and 91:** dash polish: warnings no longer cover readings, clearer names, yellow touch buttons, a screen brightness slider, low oil pressure shown first, and switching sensors on from the dash.
- **PR 89:** firmware for the GPS node (Node F) and the dash side. Not run on a board yet.
