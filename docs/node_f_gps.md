# Node F: GPS node (spec)

**Status: firmware and dash side built 2026-12-25** (James chose a new small GPS node for the BN-220 on 2026-12-16). Not yet run in Wokwi or on a real board: there is no Node F hardware yet. Node F is a small node with one job: read the Beitian BN-220 GPS and put time, position and speed on the CAN bus for the dash, the SD logger and the garage Wi-Fi rules. The system design is in [architecture.md](architecture.md), the CAN layouts in [can_map.md](can_map.md), the coding rules in [../CLAUDE.md](../CLAUDE.md).

## Why its own node

- The BN-220 was on Node C, but Node C is now the security board (LILYGO T-SIM7080G) in its own hidden module ([node_c.md](node_c.md#the-2026-12-16-rework)). The SIM7080G's own GNSS can't run at the same time as its cellular link, so it can't feed telemetry.
- Node A uses every free GPIO, and Node B (dash) exposes only its console pins.
- The knock node (Node E) has free pins, but the GPS would then depend on an optional board.
- A second DevKitC-1 N16R8 (about $15) can be mounted where the GPS sees the sky (inside the cabin, James 2026-12-26), runs the same `node_a_bringup` firmware and boot check as Node A and Node E, and reuses the GPS code that is already built and tested (`lib/p914_gps`, `gps_receiver`).

## Hardware

| Part | Choice | Notes |
|---|---|---|
| Board | ESP32-S3 DevKitC-1 N16R8 | Same as Node A and Node E; `node_a_bringup` firmware first |
| GPS | Beitian BN-220 | u-blox M8 class, 3.3-5 V supply, 3.3 V UART. Mount face-up inside the cabin with a clear view of the sky through glass, plastic or fibreglass (James 2026-12-26; the exact spot is still to be chosen), away from the ignition coil and HT leads. Keep its cable to the board short |
| CAN | SN65HVD230 on GPIO 4 / 5 | Like Node A, so the same GPIO 4-5 bring-up jumper works |
| Power | Automotive buck converter with load-dump and reverse-polarity protection | Fed from the same switched telemetry supply as Node A, so time and position are there whenever logging is |

## Pins

`pins::gps_node` in `src/node_a/pins.h`, all from Node A's bring-up list (`kBringUpGpioPins`), so the same bring-up firmware tests a Node F board (the same rule as `pins::knock_node`):

| GPIO | Use |
|---|---|
| 4 / 5 | CAN TX / RX (`pins::kCanTx` / `kCanRx`) |
| 17 | GPS RX (from BN-220 TX), UART1 |
| 18 | GPS TX (to BN-220 RX), sends the UBX setup |

## Firmware

- Envs `node_f` and `node_f_wokwi`, sources in `src/node_f/`, both in the CI matrix. It shares the CAN driver and the board self-test with Node A, like Node E.
- The GPS driver moves from Node C unchanged in its logic (see [GPS driver](#gps-driver-moved-from-node-c) below).
- Same runtime rules as every node: `vTaskDelayUntil`, task watchdog, no heap after setup, rate-limited serial (`[GPS] ...` every 5 s), CAN bus-off backoff with a cap.
- Boot check `board_checks::runBootCheck()`; a failed check keeps Node F out of live operation (heartbeat state 3, no GPS frames).
- Wokwi: the existing BN-220 chip model (`wokwi/chips/bn220.chip.*`) on GPIO 17 / 18 of an ESP32-S3 DevKit, plus the CAN TX-RX jumper.

## GPS driver (moved from Node C)

- At boot, Node F tries 115200 baud first (the BN-220 may still be configured after an ESP32-only reset), then 9600. At whichever answers, it sends the UBX setup: port 115200, rate 100 ms (10 Hz), the binary UBX-NAV-PVT message on, NMEA off. Each message must be acknowledged (UBX-ACK); missing acks are retried 3 times, then the GPS is marked faulty and reported as such.
- **UBX-NAV-PVT**, not NMEA, because one checksummed message carries the fix type, satellites, position, speed, heading, UTC time and accuracy estimates. If the receiver turns out not to support NAV-PVT, the fallback is NMEA RMC + GGA at the same rate.
- Time: 0x050 is sent once the fix has valid UTC date and time.
- Parsing and all checks are pure code in `lib/p914_gps`, with native tests fed from UBX byte sequences.
- If the GPS stops sending for 2 s, the link goes back to probing (115200, then 9600) and sends the full setup again; after 3 silent probe rounds it reports "no GPS" and retries every 10 s. Lost links and checksum errors are counted and printed on the console every 5 s (`[GPS] ...`).
- When the GPS has no fix or no data: 0x300 sends 0x7FFFFFFF for latitude and longitude, 0x301 sends 0xFFFF speed and heading, with the satellite count and fix type 0 while the GPS talks but has no fix, or 0xFF for both when no GPS data arrives at all, and 0x050 sends time source 0 with 0xFFFFFFFF seconds. A GPS fault makes Node F's heartbeat state "degraded".

## CAN (protocol 11)

Node F is node 6: it sends 0x050, 0x300-0x30F, 0x606 (reserved), 0x686 and heartbeat 0x706.

| ID | Rate | Content |
|---|---|---|
| 0x050 | 1 Hz | GPS time, same layout as today |
| 0x300 | 10 Hz | Latitude, longitude, same layout |
| 0x301 | 5 Hz | Speed, heading, satellites, fix type, same layout; byte 6 is reserved (0xFF): the security state moved to Node C's 0x310 |
| 0x706 | 1 Hz | Heartbeat; `node specific` = low byte of the boot counter, like Nodes A and E |

What uses it, unchanged apart from the sender: the dash MPH and "No GPS fix" (0x301), the dash RTC (0x050), the SD logger's wall-clock time (0x050), and the garage Wi-Fi rule that ends or refuses a session while the car moves (0x301). The dash's "GPS NODE LOST" banner follows Node F's heartbeat; Node C has its own "SECURITY NODE LOST".

## Build order

1. **GPS moves to Node F (one change, protocol 11, built 2026-12-25):** `src/node_f/`, envs and CI, `pins::gps_node`, 0x050 / 0x300 / 0x301 from Node F, Node C stops its GPS and sends 0x310, the dash reads 0x310 for the shield and Node F's heartbeat for "GPS NODE LOST", `can_map.md`, `p914.dbc` and `lib/p914_can` together, Wokwi diagram, wiki.
2. **Hardware:** `node_a_bringup` on the Node F board (bare board, USB, GPIO 4-5 jumper) before anything else, then the BN-220 on the bench, then in the car.

## Testing

| Part | How |
|---|---|
| UBX parsing, setup, conversions | `pio test -e native` (existing `lib/p914_gps` tests) |
| Node F firmware with a GPS | Wokwi (`wokwi/node_f/`), BN-220 chip model with sliders for speed, heading, satellites and fix |
| Real BN-220 | Bench after the bring-up passes: 10 Hz NAV-PVT at 115200, time to first fix outdoors |
| In the car | Reception through the chosen mounting spot, speed against the speedometer, EMI from the ignition |
