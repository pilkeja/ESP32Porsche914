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
| Fuel level | A | Float sender, read by an ADS1115 on I2C | 0x104 | M5 | Built (oil temp / fuel level PR), test in Wokwi |
| Oil temperature | A | Temperature sender, read by an ADS1115 on I2C | 0x104 | M5 | Built (oil temp / fuel level PR), test in Wokwi |
| Cylinder head temp 1 and 2 | A | Type-K thermocouple on a MAX31855K chip | 0x103 | M6 | Built (thermocouples PR), test in Wokwi |
| Exhaust gas temp | A | Type-K thermocouple on a MAX31855K chip | 0x103 | M6 | Built (thermocouples PR), test in Wokwi |
| GPS speed and position | C | Beitian BN-220 | 0x300, 0x301 | M8 | Later |
| Knock, cylinders 1-2 and 3-4 | E | Two piezo knock sensors on a TPIC8101 chip ([[Knock Sensing\|Knock-Sensing]]) | 0x110, 0x111 | M9 | Built (knock PR), test in Wokwi |
| Suspension travel (x4) | D | Linear sensors | 0x200 | M10 | Future |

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

## How the thermocouples work

Cylinder head and exhaust temperatures are far too hot for a normal sensor, so each one uses a **Type-K thermocouple**: two different metal wires joined at the tip that make a tiny voltage when heated. A small converter chip, the **MAX31855K**, sits at the other end of each probe, measures that voltage, corrects for its own temperature, and hands Node A a ready-made reading. All three chips share one bus (SPI), and each has its own "select" wire so Node A talks to one at a time.

Why this chip: it only needs to be read, never set up, and it tells us exactly what is wrong when a probe fails.

Five times a second, Node A reads each chip and checks the answer:

- **Probe open** (wire off or broken): fault, open circuit.
- **Probe shorted to ground or to the supply** (chafed wire touching the engine or a live wire): fault, short circuit.
- **No answer from the chip** (chip missing, loose wire): fault, communication error.
- **Chip itself too hot** (over 125 C, its own correction stops being trustworthy): fault.
- **A temperature that makes no sense** (over 350 C for a cylinder head, over 1100 C for exhaust): fault, but the number is still sent so you can see it.

A broken probe is never shown as a temperature: the dash just sees "fault". The ignition is electrically noisy, so one odd reading is ignored; only three bad readings in a row (about half a second) count as a fault. Node A also counts every odd reading, so if that count keeps climbing while everything looks fine, the probe wires are picking up ignition noise and need better routing or shielding.

Use **ungrounded** probes: a probe whose tip touches the metal body can't tell a short from a normal reading.

## How oil temperature and fuel level work

These two use the classic kind of sender that old gauges use: a part whose **resistance** changes. The oil temperature sender's resistance drops as the oil heats up (about 290 ohms at 40 C, under 40 ohms at 100 C), and the fuel sender is a float on an arm that slides along a resistor (10 ohms empty, 180 ohms full on a VDO-style sender).

Node A can't measure resistance directly, so each sender gets a small fixed resistor feeding it from the 3.3 V supply. The voltage between the two then tells us the sender's resistance. A small, very precise converter chip, the **ADS1115**, measures those voltages and also measures the 3.3 V supply itself, so a slightly high or low supply doesn't change the answer. It talks to Node A over a two-wire bus called I2C (pins 17 and 18), which other sensors can share later.

A table for each sender turns resistance into degrees or percent. The defaults are for VDO senders; if yours are different, measure them with an ohmmeter (oil sender in water at a known temperature, fuel sender at empty and full) and the table can be changed. Small errors can be trimmed with calibration like any other sensor.

Each reading is checked the same way as the others:

- **Wire off or broken**: the resistance looks enormous, so it's a fault (open circuit).
- **Sender shorted to the body**: almost no resistance, so it's a fault (short circuit).
- **No answer from the ADS1115 chip**: fault (communication error).
- **A value that makes no sense** (oil over 160 C): fault, but the number is still sent.

One odd reading is ignored; only three in a row (about half a second) count as a fault. Fuel sloshes around in the tank, so the fuel level is smoothed heavily: it takes a few seconds to settle, which stops the gauge swinging in every corner.

Use **dedicated senders** for Node A. A sender that also drives one of your existing dash gauges is already carrying that gauge's current, and the two would upset each other's readings.

## Installed sensors

Sensors go into the car one at a time, so each one has an **installed** switch. A sensor that isn't installed is sent as "not fitted": the dash hides it and nothing counts it as a fault. Once it's switched on, a broken wire or dead sender shows up as a fault. A fresh board has only RPM switched on. The switches are saved on Node A, so they survive a restart.

Switching the battery or 5 V supply sensor on also adds them to the start-up board check: a weak battery gives a warning, while a bad 5 V supply stops Node A from running live, because every sensor powered from it would read wrong.

## Calibration

If a sensor reads a little off (say your mechanical gauge says 42 psi and Node A says 40), you can fix it without reflashing: each analog channel has an **offset** (added) and a **scale** (multiplied), saved on Node A. Small fixes only: the scale must stay between 0.5 and 2, and the offset within a quarter of the sensor's range (oil temperature and fuel level use the same limits). The thermocouples have the same two settings, with tighter limits: scale 0.8 to 1.2 and offset up to 50 C.

## Serial console commands

Until the dash's Sensors screen exists, you set these up by typing into the serial monitor (in Wokwi or over USB) and pressing Enter:

| Command | What it does |
|---|---|
| `help` | Lists the commands |
| `sensors` | Shows every channel: on/off, pin voltage or chip reading, value, status and calibration |
| `install oil on` | Switches a sensor on (names: rpm, supply, tps, map, oil, fuel, afr, batt, cht1, cht2, egt1, oiltemp, fuellevel; or `all`) |
| `install oil off` | Switches it off again |
| `cal oil 2 1.0` | Adds 2 psi to oil pressure, scale unchanged |
| `cal oil reset` | Back to no correction |
| `cal egt1 -5 1.0` | Takes 5 C off the exhaust temperature |
| `cal fuellevel -3 1.0` | Takes 3 % off the fuel level |

The detailed numbers (curves, limits, timings) are in [`docs/architecture.md`](https://github.com/pilkeja/ESP32Porsche914/blob/main/docs/architecture.md#analog-senders) (analog senders), [the thermocouple section](https://github.com/pilkeja/ESP32Porsche914/blob/main/docs/architecture.md#thermocouples) and [the oil temperature and fuel level section](https://github.com/pilkeja/ESP32Porsche914/blob/main/docs/architecture.md#slow-resistive-senders-oil-temperature-fuel-level).

## What the statuses mean

| Status | Meaning |
|---|---|
| OK | Fresh, sensible reading |
| Stale | No new reading recently |
| Fault | Out of range, open circuit, short circuit or similar |
| Not fitted | No sensor installed for this signal yet |
