# Bench RPM generator

A spare ESP32-S3 DevKitC that makes the ignition pulse train an engine would, so the whole RPM path can be tested on the bench: Node A's RPM input, the CAN link, the Node B dash and the shift light strip. Firmware: `env:rpm_gen` (`src/rpm_gen/`), pure math in `lib/p914_rpmgen` (native tests in `test/test_tool_rpm_gen`). It has no CAN and no sensors. Decided with James 2026-12-23: typed commands, no knob.

## Wiring (bench only)

| Generator | Goes to |
|---|---|
| GPIO 4 (`rpm_gen_pins::kPulseOut`) | Node A GPIO 21 (`pins::kRpmIn`). Node E's spark input (`pins::knock_node`) can share the wire |
| GND | GND of the board it feeds (two boards on one PC still need the shared GND wire) |

The output is a 3.3 V, 50 % duty square wave, so it goes straight to the conditioned GPIO 21 and skips the optocoupler. Testing the opto stage itself needs the real circuit (not built yet; docs/hardware_layouts.md). Never connect it to car wiring.

**Power:** run every board from the same PC (a USB hub is fine), with the GND wire fitted. On 2026-12-23 Node A ran from a USB wall charger and read phantom speeds up to about 3300 rpm with the generator stopped, and 3000-3600 at a steady `rpm 3000`. With all three boards on the PC it read a steady 0 and 3000. Check for a steady 0 with the generator stopped before trusting any other result.

The spare board is a new board for the hardware gate: if it has not passed `node_a_bringup` yet, flash that first (bare board, USB plus a GPIO4-GPIO5 jumper, remove the jumper afterwards because GPIO 4 is the pulse output).

## Commands (USB serial, 115200 baud, end with Enter)

| Command | Effect |
|---|---|
| `rpm N` | Hold N rpm, 0-30000. 0 stops the pulses |
| `sweep` | 800 up to 7700 rpm in 10 s, hold 1.5 s, back down in 10 s, then stop |
| `stop` | No pulses. Node A reads 0 rpm after 250 ms |
| `pulses N` | Pulses per revolution, 1-12 (default 2, must match `cfg::kRpmPulsesPerRev`) |
| `status`, `help` | Print the output, or the list above |

Frequency is rpm x pulses / 60 (3000 rpm = 100 Hz, 7500 rpm = 250 Hz); the status line shows it rounded to a whole Hz. A hardware timer flips the pin every half period, in whole microseconds, and a speed change only stretches or shortens the half period in progress, so a sweep has no broken pulses. Anything the generator prints is limited to one status line a second while running.

## What each test should show

The Node A column is what Node A measures and sends. It prints its own frames only in bench mode (`kCanSelfTestLoopback` true); in live mode, with the dash on the bus, read the result on the dash.

| Test | Node A | Node B |
|---|---|---|
| `rpm 3000` | `rpm=3000 ok` in 0x100 | Dial 3000, strip about 4 pairs green |
| `sweep` | rpm climbs smoothly | Strip fills green, yellow from 5000, red from 6500, over-rev warning above 7600, cleared below 7500 |
| `stop` | rpm 0, `engine stopped`, state OK | Dial 0 |
| `rpm 9000` | rpm 9000 with state fault (above 8500) | Over-rev warning |
| `rpm 25000` | `kRpmGlitches` counts up, rpm rejected | Not a real speed |
| `rpm 100` | Stopped (period over 250 ms) | Dial 0 |
