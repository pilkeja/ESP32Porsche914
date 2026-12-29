# CAN map

This page explains what travels on the CAN bus. The exact byte layouts are in `docs/can_map.md` and `docs/p914.dbc` (the DBC file opens in tools like SavvyCAN). Current protocol version: **15** (2 added the board check record, 3 the sensor setup record, 4 the thermocouple records, 5 the knock node, 6 the immobilizer's "block pending" state, 7 commands between nodes, 8 air and fuel blend, 9 the second exhaust temperature and the transmission temperature, 10 the shift-light message from the dash to the security board, 11 the GPS node, with the security state moved to its own message, 12 the garage Wi-Fi switch on the dash, 13 firmware updates for the dash and knock node, 14 the supply monitor, 15 the g-forces and turn rates).

## Ground rules

- 500 kbit/s, standard 11-bit IDs, always 8 bytes.
- **A lower ID wins** when two nodes talk at once, so the important stuff gets low numbers.
- **One sender per ID.** No two nodes ever send the same message.
- **Every value comes with a status:** OK, stale, fault, or not fitted.
- **Missing values are never 0.** They use a special "not available" number, so a dead oil pressure sensor can't look like zero pressure.
- **Every regular message has a counter** that ticks up each time, so a receiver can tell if it missed some.
- **Nothing on CAN can cut ignition or fuel.**

## ID ranges

| Range | Used for |
|---|---|
| 0x0xx | System (clock sync) |
| 0x1xx | Engine (Node A; 0x110-0x11F knock, Node E) |
| 0x2xx | Chassis (Node D) |
| 0x3xx | GPS (0x300-0x30F, Node F) and security (0x310 and up, Node C) |
| 0x4xx | Dash (Node B) |
| 0x6xx | Commands between nodes and their replies |
| 0x7xx | Heartbeats, one per node, once a second |

## Messages

| ID | From | How often | What's in it | Status |
|---|---|---|---|---|
| 0x050 | F | 1 per second | Date and time from GPS | Built, waiting for the GPS board |
| 0x100 | A | 50 per second | RPM, throttle position, manifold pressure | Live (M3 adds throttle and MAP) |
| 0x101 | A | 10 per second | RPM detail: raw RPM, ignition pulse timing, glitch count | Live |
| 0x102 | A | 20 per second | Oil pressure, fuel pressure, air/fuel ratio | Live (M3) |
| 0x103 | A | 5 per second | Cylinder head temps 1 and 2, exhaust temp | Live (M6) |
| 0x105 | A | 5 per second | Second exhaust temp (cylinders 3&4), transmission temperature | Built (M13) |
| 0x104 | A | 2 per second | Battery voltage, fuel level, oil temperature | Live: battery (M3), fuel level and oil temperature (M5) |
| 0x106 | A | every 10 seconds | Air pressure, air temperature, humidity (for the log) | Built (M12) |
| 0x107 | A | when it changes, and every 30 seconds | The fuel blend you set on the dash (for the log) | Built (M12) |
| 0x108 | A | 2 per second | Volts and amps of the 12 V supply that feeds the nodes | Built (M14), waiting for the module |
| 0x110 | E | 20 per second | Knock on each side: how loud compared with normal, knock counts, knock level (none, knock, heavy) | Built (M9) |
| 0x111 | E | 2 per second | Knock detail: learned noise levels, RPM, and what is wrong if anything | Built (M9) |
| 0x1F0 | A | 1 per second | Diagnostics, taking turns: node health, board check, which sensors are installed, faulty or silent, and one thermocouple's details | Live |
| 0x200 | D | 100 per second | Suspension travel, all four corners | Future |
| 0x300 | F | 10 per second | GPS latitude and longitude | Built, waiting for the GPS board |
| 0x301 | F | 5 per second | Speed, heading, satellites | Built, waiting for the GPS board |
| 0x310 | C | 5 per second | Security state (disarmed, armed, block pending, immobilized, fault) | Built (M8) |
| 0x400 | B | 20 per second | Shift light: on or off, brightness, and when to flash for an alert (Node C drives the strip) | Built |
| 0x401 | B | 50 per second | G-forces in three directions, from the motion sensor on the dash board (for the log) | Built, to try on the board |
| 0x402 | B | 50 per second | Turn rates around the same three directions (for the log) | Built, to try on the board |
| 0x600 + node | A, B, C, D | When needed | Commands to another node. The first one: the dash switches sensors on or off on Node A (0x602) | The dash sends it from Settings > Sensors and Node A answers; not yet tried between real boards |
| 0x601 | A | When needed | "I have new firmware for you", to the dash or the knock node. They answer on 0x682 / 0x685 with how the update is going. The Wi-Fi password is never sent on CAN | Built (M11), not yet tried on the boards |
| 0x680 + node | Any | Reply | Answers to commands: done, or why not (engine running, busy, ...) | Node A live (0x681) |
| 0x700 + node | Every node | 1 per second | Heartbeat: uptime, state, last reset reason, protocol version | Node A live, Nodes E and F built |

The whole bus is expected to run at about 9% of its capacity, so there is plenty of room to grow.

## Handy to know

- **Heartbeat state:** 0 booting, 1 running, 2 running with a problem, 3 fault.
- **Engine stopped:** if no ignition pulse arrives for a quarter of a second, RPM reads 0 and that's treated as normal, not a fault.
- **Over-rev:** above 8500 RPM the value is still sent, but marked as a fault.
- A receiver treats a value as stale after it misses three messages in a row.
- **Thermocouple details:** every fourth 0x1F0 message describes one thermocouple (CHT1, CHT2, EGT1 and EGT2 in turn): what is wrong with it if anything (open, shorted to ground, shorted to the supply, no answer), the converter chip's own temperature, and how many odd readings it has had since start-up.
- **Installed sensors:** one of the 0x1F0 turns lists which sensors are switched on at Node A, which of those have a fault, and which have gone quiet. The dash uses it to hide sensors that aren't fitted.
- **SD logger:** the node health turn of 0x1F0 says whether Node A's black box is logging, still starting, in trouble (card full or failing) or has no card. See [[SD Card Logging|SD-Card-Logging]].
- **Switching sensors from the dash:** the dash sends Node A a "set installed" command with the sensors to switch on or off. Node A saves it and answers with its new list. It says no while the engine is turning, and it only takes this command from the dash. If no answer comes, the dash simply asks again (asking twice does no harm).
- **Not installed vs broken:** a sensor that is switched off is sent as "not fitted" with no warning. One that is switched on but broken is sent as "fault".
- **Knock:** Node E only reports. A knock level of 1 means it heard knock in the last second; 2 means repeated, heavy knock. A side that is still learning, or the engine outside 1500-7000 RPM, shows as "stale", not as a fault.
