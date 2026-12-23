# Bench RPM Test

You can test the whole RPM path without an engine. A spare ESP32-S3 board (the "generator") makes the same pulses an engine's ignition would. You type an RPM into it, and Node A measures it and Node B shows it on the dial and the shift light. Watch the dash: with the real CAN link running, Node A does not print its own RPM.

## What you need

- The spare ESP32-S3 board, flashed with **env:rpm_gen**.
- One jumper wire from the generator's **GPIO 4** to Node A's **GPIO 21**, and a second wire joining the two boards' **GND**.
- Node A and Node B already talking over CAN (the bench link you have working).
- All the boards plugged into the **same computer**. A USB wall charger on Node A made the dial jump around with the generator stopped.

## What it does

Type these into the generator's serial monitor:

- `rpm 6000` holds 6000 RPM.
- `sweep` runs from idle up past the over-rev warning and back down, then stops (about 21 seconds).
- `stop` stops the pulses, so the dash should fall to 0.
- `rpm 9000` should give an over-rev fault on Node A.

You should see the shift light strip fill green, then yellow, then red, and flash at the over-rev limit.

Full details and the exact table of expected results are in [docs/bench_rpm_generator.md](https://github.com/pilkeja/ESP32Porsche914/blob/main/docs/bench_rpm_generator.md). This only tests the pulse input and the display path. The optocoupler stage that conditions the real coil signal still needs its own bench test once built.
