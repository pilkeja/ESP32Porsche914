# Sensors

Sensors are built one type at a time, one pull request per type. Each sensor reports a value and a status, and a missing or broken sensor shows up as "not fitted" or "fault" instead of a misleading zero.

| Sensor | Node | How it's read | CAN message | Milestone | Status |
|---|---|---|---|---|---|
| Engine RPM | A | Ignition pulses on GPIO 21 | 0x100, 0x101 | M1 | Done, tested in Wokwi |
| Oil pressure | A | 0-5 V analog | 0x102 | M3 | Built (PR for M3), test in Wokwi |
| Fuel pressure | A | 0-5 V analog, low range 0-15 psi (carburettors) | 0x102 | M3 | Built (PR for M3), test in Wokwi |
| Air/fuel ratio (wideband) | A | 0-5 V analog | 0x102 | M3 | Built (PR for M3), test in Wokwi |
| Manifold pressure (MAP) | A | 0-5 V analog | 0x100 | M3 | Built (PR for M3), test in Wokwi |
| Throttle position (TPS) | A | 0-5 V analog | 0x100 | M3 | Built (PR for M3), test in Wokwi |
| Battery voltage | A | Analog through a divider | 0x104 | M3 | Built (PR for M3), test in Wokwi |
| 5 V sensor supply | A | Analog | (used to correct the others) | M3 | Built (PR for M3), test in Wokwi |
| Fuel level | A | ADS1115 on I2C | 0x104 | M5 | Later |
| Oil temperature | A | ADS1115 on I2C | 0x104 | M5 | Later |
| Cylinder head temp 1 and 2 | A | Type-K thermocouple | 0x103 | M6 | Later |
| Exhaust gas temp | A | Type-K thermocouple | 0x103 | M6 | Later |
| GPS speed and position | C | Beitian BN-220 | 0x300, 0x301 | M8 | Later |
| Suspension travel (x4) | D | Linear sensors | 0x200 | M9 | Future |
| Knock | D | TPIC8101 | TBD | M9 | Future |

## How RPM works

Each spark sends a pulse. Node A times the gap between pulses and turns that into RPM. It ignores pulses that arrive impossibly close together (electrical noise), reports 0 RPM if pulses stop for a quarter of a second, and flags anything over 8500 RPM.

## How the analog sensors work

One shared driver reads every 0-5 V sender; each channel just has its own scaling. Each reading goes through the same steps:

1. **Read and average** the pin a few times, then undo the resistor divider that protects the chip from 5 V.
2. **Correct for the 5 V supply.** Most senders give a voltage that is a fraction of their 5 V supply, so if the supply sags, the reading sags too. Node A measures the supply and corrects for it. If the supply check isn't installed, it assumes a perfect 5.0 V.
3. **Turn volts into a value** using the sender's curve (for example 0.5 V = 0 psi, 4.5 V = 100 psi for oil).
4. **Apply your calibration** (see below).
5. **Sanity-check it.** A reading stuck near 0 V means a broken wire or dead sender (fault: open circuit). One stuck at 5 V means a short (fault: short circuit). A value that makes no sense, such as 130 psi of oil, is a fault too (out of range), but the number is still sent so you can see what it read.
6. **Smooth it** a little so the gauges don't jitter.

| Sensor | Default sender (check your part's data sheet) |
|---|---|
| Oil pressure | 0.5-4.5 V = 0-100 psi |
| Fuel pressure | 0.5-4.5 V = 0-15 psi, because the carbs only need 2.5-2.8 psi |
| MAP | 0.5-4.5 V = 10-105 kPa (a 1-bar sensor) |
| Throttle position | 0.5 V closed, 4.5 V wide open |
| Air/fuel ratio | Wideband controller output 0-5 V = 10-20 AFR |
| Battery | Through its own divider, up to about 18 V |

The wideband controller holds its output at 0 V while it heats up its probe, so for the first minute after start-up a 0 V AFR shows as "not ready" rather than a fault.

## Installed sensors

Sensors go into the car one at a time, so each one has an **installed** switch. A sensor that isn't installed is sent as "not fitted": the dash hides it and nothing counts it as a fault. Once it's switched on, a broken wire or dead sender shows up as a fault. A fresh board has only RPM switched on. The switches are saved on Node A, so they survive a restart.

Switching the battery or 5 V supply sensor on also adds them to the start-up board check: a weak battery gives a warning, while a bad 5 V supply stops Node A from running live, because every sensor powered from it would read wrong.

## Calibration

If a sensor reads a little off (say your mechanical gauge says 42 psi and Node A says 40), you can fix it without reflashing: each analog channel has an **offset** (added) and a **scale** (multiplied), saved on Node A. Small fixes only: the scale must stay between 0.5 and 2, and the offset within a quarter of the sensor's range.

## Serial console commands

Until the dash's Sensors screen exists, you set these up by typing into the serial monitor (in Wokwi or over USB) and pressing Enter:

| Command | What it does |
|---|---|
| `help` | Lists the commands |
| `sensors` | Shows every channel: on/off, pin voltage, value, status and calibration |
| `install oil on` | Switches a sensor on (names: rpm, supply, tps, map, oil, fuel, afr, batt; or `all`) |
| `install oil off` | Switches it off again |
| `cal oil 2 1.0` | Adds 2 psi to oil pressure, scale unchanged |
| `cal oil reset` | Back to no correction |

The detailed numbers (curves, limits, timings) are in [`docs/architecture.md`](https://github.com/pilkeja/ESP32Porsche914/blob/main/docs/architecture.md#analog-senders).

## What the statuses mean

| Status | Meaning |
|---|---|
| OK | Fresh, sensible reading |
| Stale | No new reading recently |
| Fault | Out of range, open circuit, short circuit or similar |
| Not fitted | No sensor installed for this signal yet |
