# Sensors

Sensors are built one type at a time, one pull request per type. Each sensor reports a value and a status, and a missing or broken sensor shows up as "not fitted" or "fault" instead of a misleading zero.

| Sensor | Node | How it's read | CAN message | Milestone | Status |
|---|---|---|---|---|---|
| Engine RPM | A | Ignition pulses on GPIO 21 | 0x100, 0x101 | M1 | Done, tested in Wokwi |
| Oil pressure | A | 0-5 V analog | 0x102 | M3 | Next |
| Fuel pressure | A | 0-5 V analog | 0x102 | M3 | Next |
| Air/fuel ratio (wideband) | A | 0-5 V analog | 0x102 | M3 | Next |
| Manifold pressure (MAP) | A | 0-5 V analog | 0x100 | M3 | Next |
| Throttle position (TPS) | A | 0-5 V analog | 0x100 | M3 | Next |
| Battery voltage | A | Analog through a divider | 0x104 | M3 | Next |
| 5 V sensor supply | A | Analog | (used to correct the others) | M3 | Next |
| Fuel level | A | ADS1115 on I2C | 0x104 | M5 | Later |
| Oil temperature | A | ADS1115 on I2C | 0x104 | M5 | Later |
| Cylinder head temp 1 and 2 | A | Type-K thermocouple | 0x103 | M6 | Later |
| Exhaust gas temp | A | Type-K thermocouple | 0x103 | M6 | Later |
| GPS speed and position | C | Beitian BN-220 | 0x300, 0x301 | M8 | Later |
| Suspension travel (x4) | D | Linear sensors | 0x200 | M9 | Future |
| Knock | D | TPIC8101 | TBD | M9 | Future |

## How RPM works

Each spark sends a pulse. Node A times the gap between pulses and turns that into RPM. It ignores pulses that arrive impossibly close together (electrical noise), reports 0 RPM if pulses stop for a quarter of a second, and flags anything over 8500 RPM.

## How the analog sensors will work

One shared driver handles every 0-5 V sender, with its own scaling for each channel. Sensors that are powered from the 5 V sensor supply are corrected using the measured supply voltage, so a sagging supply doesn't throw the readings off. Each one can be tested on its own in Wokwi with a potentiometer.

## What the statuses mean

| Status | Meaning |
|---|---|
| OK | Fresh, sensible reading |
| Stale | No new reading recently |
| Fault | Out of range, open circuit, short circuit or similar |
| Not fitted | No sensor installed for this signal yet |
