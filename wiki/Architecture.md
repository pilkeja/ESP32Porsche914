# Architecture

## The big picture

Six ESP32 nodes share one CAN bus running at 500 kbit/s. Every message on the bus has exactly one sender, and every node can run on its own.

| Node | Where | Board | Job |
|---|---|---|---|
| **A** | Engine bay | ESP32-S3 (16 MB flash, 8 MB PSRAM) | Reads the engine sensors, spots faults, and records everything on the bus to an SD card like a black box |
| **B** | Dash | Waveshare round 2.8" touch display | Shows the gauges, controls the shift light, raises alarms |
| **C** | Hidden away, its own module | LILYGO T-SIM7080G (from 16 Dec 2026; the code moved to it on 18 Dec) | Texting, the remote immobilizer and "where is my car" ([[Security and GPS\|Security-and-GPS]]) |
| **D** | Chassis (much later) | ESP32-S3 | Suspension travel |
| **E** | Engine | ESP32-S3, same board as Node A | Listens for knock with two sensors and a TPIC8101 chip ([[Knock Sensing\|Knock-Sensing]]). Only reports, never changes the timing |
| **F** | Where the GPS sees the sky | ESP32-S3 (the same type of board as Node A, but its own separate board) | Reads the BN-220 GPS: speed, position and the time of day ([[GPS Node\|GPS-Node]]). Firmware built, no board yet |

All nodes use one shared library for the message layouts, so a message is defined once and every node reads it the same way.

## How Node A handles data

Think of it as a pipeline with four stages:

1. **Sensors** take readings and drop them into a shared notice board (the *SignalStore*). Sensors never talk to CAN directly.
2. **The SignalStore** remembers the latest value of every signal and when it arrived. A value that is too old is marked *stale*; a sensor that isn't installed yet is marked *not fitted*.
3. **The frame table** decides which CAN messages go out and how often, and packs them from the SignalStore. One message can carry values from several sensors (for example RPM, throttle and MAP travel together).
4. **The CAN bus and the logger** both receive every message, so the SD card sees exactly what the rest of the car sees.

This split means a message can go out before all of its sensors exist, and adding a sensor doesn't mean rewriting the CAN code.

## Background jobs on Node A

| Job | How often | What it does |
|---|---|---|
| CAN receive | As messages arrive | Reads the bus, prints a short summary once a second |
| CAN health | Every 50 ms | Recovers the bus if it shuts down from errors, with pauses between attempts and a limit on retries |
| Sensors | Every 10 ms | Reads sensors, then sends the messages that are due |
| Logger | Every 100 ms | Writes every message to the SD card and saves it once a second ([[SD Card Logging\|SD-Card-Logging]]) |

A watchdog keeps an eye on every job and restarts the board if one hangs. Each boot is counted and the reason for the last reset is reported in the heartbeat message.

## Where things live

Everything is named by node, so you can find a node's files, simulator setup and tests by its letter. Node A's firmware is in `src/node_a/`, and Nodes B, C, E and F have `src/node_b/`, `src/node_c/`, `src/node_e/` and `src/node_f/`. The simulator setups are in `wokwi/node_a/`, `wokwi/node_e/` and so on. The build names you pick in VS Code are `node_a`, `node_b`, `node_c`, `node_e` and `node_f`, plus `_bringup` for each board's first self-test. Unit tests are `test_node_a_...`, `test_node_b_...` and so on, with `test_shared_...` for code every node uses. The code that several nodes share (the CAN messages, the self-test rules) stays in the `lib/` folder. The parts of the firmware that are the same on every board (the CAN driver and the common self-test checks) are in `src/shared/`, so a fix there reaches the boards that use it. Node C still has its own copies for now. Nodes E and F reuse a few of Node A's files, since they use the same board.

## Key decisions

These were agreed on 14 Dec 2026:

1. **Remote kill is an immobilizer only.** It only blocks a restart. Since 16 Dec the car counts as parked once the key has been off for 2 minutes.
2. **If Node C fails, the car still runs.**
3. **Sensors feed a SignalStore; a frame table builds the messages.**
4. **Every value carries a status** (OK, stale, fault, not fitted), and a missing value is sent as a special "not available" number, never as 0.
5. **SD logging lives on Node A** and records the whole bus.
6. **Slow extra inputs** (fuel level, oil temperature, transmission temperature) go through an ADS1115 converter on I2C (built in M5).
7. **RPM is on GPIO 21** so all the analog-capable pins stay free for analog sensors.
8. **Node B's board** (the Waveshare 2.8C) stays. It has no truly spare pins, so on Node B we use the USB pins for CAN. The boot pin turned out unable to drive the shift light, so the security board does that (24 Dec). Agreed 14 Dec 2026; the schematic was checked on 15 Dec. See [[Dash Display|Dash-Display]].
9. **Knock sensing gets its own node (Node E)**, because Node A has no spare pins left. It is near-term work; suspension (Node D) comes much later.

## Wiring notes, in short

- One master disconnect, a single star ground point, and automotive-grade power supplies with surge protection.
- The ignition signal is cleaned up through an optocoupler and a Schmitt trigger before it reaches the ESP32.
- 0-5 V senders go through a voltage divider so the ESP32 sees about 0-2.9 V, which also lets us spot a sender stuck at its limit.
- Thermocouples use ungrounded Type-K probes, each with its own MAX31855K converter chip, on a shared SPI bus. The SD card has a separate bus so it can never hold up a temperature reading.
- The CAN bus is terminated at both ends.

For the full detail see `docs/architecture.md` in the repository.
