# Dash display (Node B)

Node B is the round 2.8" touch screen on the dash (Waveshare ESP32-S3-Touch-LCD-2.8C) plus a 16-LED shift light. It only listens to the CAN bus and shows what the other nodes measure. It can never affect how the engine runs. The design was agreed on 14 Dec 2026; the full detail is in `docs/node_b_ui.md`.

## Screens

Swipe left or right to move between screens. Dots along the bottom show where you are.

| # | Screen | Shows |
|---|---|---|
| 1 | Home | Big RPM gauge, plus MPH, oil pressure and hottest cylinder head. Tap to swap RPM and MPH. |
| 2 | Speed | Big MPH, heading, GPS satellites |
| 3 | Oil and fuel | Oil pressure, oil temperature, fuel pressure, fuel level |
| 4 | Temperatures | Both cylinder heads, exhaust and oil temperature, with this drive's peaks |
| 5 | Mixture | Air/fuel ratio, manifold pressure, throttle |
| 6 | Electrical | Battery voltage and charging, fuel level |
| 7 | Peaks | Highest RPM and temperatures, lowest oil pressure. Hold 2 s to reset. |
| 8 | Diagnostics | Which nodes are online, faults, CAN counters |

Settings (shift point, brightness, units, alert limits) open only when the car is stopped. Units default to MPH, psi and Fahrenheit.

## Sensors you haven't fitted yet

Not every sensor will be there on day one, and that's fine. Each sensor has an **installed** switch on a Sensors screen (in Settings, so only when stopped). A sensor that's switched off is simply hidden: no dashes, no warnings. Once you fit a sensor and switch it on, losing it later raises a warning that names it. The list is stored on the engine node, so the log and the dash always agree.

## Shift light

The LEDs start filling at 4800 RPM (green, then yellow, then red), flash blue at the 6000 RPM shift point, and go solid red above 6200 RPM.

## Alerts

- **Critical** (low oil pressure, very hot heads or oil, overcharging): a thick red ring flashes around the edge of the screen, the alert and its value show in big type, the buzzer beeps and the shift light flashes red. A tap stops the flashing and the beeps, but the red ring stays until the problem is gone.
- **Warning** (things like low fuel, not charging, a lean mixture, a sensor fault or a node going quiet): an amber banner across the top.
- A broken or missing sensor shows grey dashes, never a believable but wrong number, and never sets off a false alarm.
- If the engine node goes quiet, the banner says so and stays up. The car's analog gauges remain the backup for everything critical.

## Speed (MPH)

Speed comes from the BN-220 GPS, which connects to Node C. Until Node C is built, MPH shows dashes.

## When it gets built

The alert and shift-light logic can be written and tested on the PC now. The display itself can't run in Wokwi, so it waits until the board has passed its self-test.
