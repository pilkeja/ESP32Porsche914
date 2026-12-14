# CAN map

This page explains what travels on the CAN bus. The exact byte layouts are in `docs/can_map.md` and `docs/p914.dbc` (the DBC file opens in tools like SavvyCAN). Current protocol version: **1** (version 2 arrives with the board self-test).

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
| 0x1xx | Engine (Node A) |
| 0x2xx | Chassis (Node D) |
| 0x3xx | GPS (Node C) |
| 0x6xx | Commands between nodes and their replies |
| 0x7xx | Heartbeats, one per node, once a second |

## Messages

| ID | From | How often | What's in it | Status |
|---|---|---|---|---|
| 0x050 | C | 1 per second | Date and time from GPS | Planned |
| 0x100 | A | 50 per second | RPM, throttle position, manifold pressure | RPM live |
| 0x101 | A | 10 per second | RPM detail: raw RPM, ignition pulse timing, glitch count | Live |
| 0x102 | A | 20 per second | Oil pressure, fuel pressure, air/fuel ratio | Planned (M3) |
| 0x103 | A | 5 per second | Cylinder head temps 1 and 2, exhaust temp | Planned (M6) |
| 0x104 | A | 2 per second | Battery voltage, fuel level, oil temperature | Planned (M3/M5) |
| 0x1F0 | A | 1 per second | Diagnostics, one sensor at a time, plus node health | Live (health only) |
| 0x200 | D | 100 per second | Suspension travel, all four corners | Future |
| 0x300 | C | 10 per second | GPS latitude and longitude | Planned (M8) |
| 0x301 | C | 5 per second | Speed, heading, satellites, immobilizer state | Planned (M8) |
| 0x600 + node | B, C, D | When needed | Commands (reset peaks, set shift RPM, settings) | Planned |
| 0x680 + node | Any | Reply | Answers to commands | Planned |
| 0x700 + node | Every node | 1 per second | Heartbeat: uptime, state, last reset reason, protocol version | Node A live |

The whole bus is expected to run at about 6% of its capacity, so there is plenty of room to grow.

## Handy to know

- **Heartbeat state:** 0 booting, 1 running, 2 running with a problem, 3 fault.
- **Engine stopped:** if no ignition pulse arrives for a quarter of a second, RPM reads 0 and that's treated as normal, not a fault.
- **Over-rev:** above 8500 RPM the value is still sent, but marked as a fault.
- A receiver treats a value as stale after it misses three messages in a row.
