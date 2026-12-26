# GPS Node (Node F)

> **The firmware is ready; the board isn't built yet.** The detailed spec is in `docs/node_f_gps.md`.

Node F is a small board with one job: it reads the BN-220 GPS and shares the time, position and speed with the rest of the car over the CAN bus.

## Why it gets its own board

The BN-220 used to sit on the security board (Node C). The new security board, the T-SIM7080G, lives hidden in its own module, and the GPS is now only needed for telemetry, so it moved out. Nowhere else had room for it:

- The engine node uses every free pin.
- The dash board only has its console pins left.
- The knock node has spare pins, but MPH would then depend on an optional board.

A second ESP32-S3 board, the same one as the engine node, costs about $15. It goes inside the cabin, where the GPS gets a good view of the sky through the glass and the board is easy to reach and test, and it reuses the GPS code that's already built and tested.

## What it does

- Sets up the BN-220 for fast updates (10 times a second) every time it starts, because the GPS forgets its settings when the power goes off.
- Sends speed and heading (the dash's MPH), position, and the time of day.
- Notices within 2 seconds if the GPS goes quiet, says so, and sets it up again when it comes back.

## Who uses it

| Who | What for |
|---|---|
| Dash | MPH on the Home screen and the clock |
| SD card black box | Real date and time in the logs |
| Garage Wi-Fi | Refuses to start, or ends, a Wi-Fi session if the car is moving |

The security board doesn't use it. It decides on its own, from the key alone (see [[Security and GPS|Security-and-GPS]]).

## Wiring

| Pin | Goes to |
|---|---|
| 4 / 5 | CAN transceiver (same as the engine node) |
| 17 | GPS data in (from the BN-220's TX) |
| 18 | GPS setup out (to the BN-220's RX) |

Mount the BN-220 face up, with a clear view of the sky through glass or fibreglass, and away from the ignition coil and spark plug leads.

## Testing

Like every board, it has to pass the self-test first: the same bring-up program as the engine node, with a jumper from pin 4 to pin 5. You can try it without any hardware: [[Testing in Wokwi|Testing-in-Wokwi]] section 18 has a pretend BN-220 with sliders for speed, heading, satellites and fix.

## Status

Firmware and dash side built on 25 Dec 2026 and checked with the PC tests. Not run in the simulator or on a board yet. Next: a real board and the BN-220 on the bench. Steps: [[Building and Flashing|Building-and-Flashing]] (self-test **env:node_a_bringup** first, then **env:node_f**).
