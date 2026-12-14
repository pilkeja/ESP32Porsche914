# Roadmap

Work is grouped into GitHub [milestones](https://github.com/pilkeja/ESP32Porsche914/milestones). A milestone is closed when everything in it is merged.

| Milestone | What it delivers | Status |
|---|---|---|
| **M1 Foundation and RPM** | CAN driver with error recovery, architecture and CAN map, shared message library, SignalStore and frame table, heartbeat, RPM sensor | Done |
| **M2 Board self-test** | A bring-up program flashed first on every new board, plus a quick check at every boot. A board that fails never runs live. | Built (PR 6) |
| **M3 Analog sensors** | Oil and fuel pressure, MAP, throttle, air/fuel ratio, battery and 5 V supply, with an installed switch and calibration per sensor | Done (PR 10) |
| **M4 SD card logging** | Full-bus black box on Node A, one file per drive ([[SD Card Logging\|SD-Card-Logging]]) | In progress (SD logger PR) |
| **M5 Settings and slow channels** | More saved settings (the installed switches and calibration arrive early, in M3), fuel level and oil temperature via the ADS1115 | Planned |
| **M6 Thermocouples** | Cylinder head and exhaust temperatures | Done (PR 12) |
| **M7 Dash display (Node B)** | Round touch display with gauges, shift light and alerts | In progress: alert, shift-light and security logic done and tested on the PC; screens wait for the board ([[Dash Display|Dash-Display]]) |
| **M8 GPS and cellular (Node C)** | GPS speed and position, clock sync, cloud upload, immobilizer | Planned |
| **M9 Chassis node (Node D)** | Suspension travel and knock | Future |

## The hardware gate

Nothing goes onto a real board, or into the car, until that board has passed the self-test from M2. Until then everything is tested in Wokwi and with the PC unit tests.

## Done so far

- **PR 1:** moved CAN to the current ESP-IDF driver and added safe bus-off recovery.
- **PR 2:** wrote down the architecture and CAN map.
- **PR 3:** built the foundation: shared CAN library, SignalStore, frame table, heartbeat, watchdog.
- **PR 4:** RPM sensor on GPIO 21.
- **PR 5:** made the board self-test a rule before any real hardware.
- **PR 6:** the board self-test: bring-up firmware plus a check at every boot.
- **PR 7:** this wiki, labels and milestones.
- **PR 8 and 9:** the dash display plan, and its alert, shift-light and security logic.
- **PR 10:** the analog sensors, with installed switches and calibration.
- **PR 11:** automatic checks on every PR.
- **PR 12:** cylinder head and exhaust temperatures.
