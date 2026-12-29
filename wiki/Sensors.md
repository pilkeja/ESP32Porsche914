# Sensors

Sensors are built one type at a time, one pull request per type. Each sensor reports a value and a status, and a missing or broken sensor shows up as "not fitted" or "fault" instead of a misleading zero.

| Sensor | Node | How it's read | CAN message | Milestone | Status |
|---|---|---|---|---|---|
| Engine RPM | A | Ignition pulses on GPIO 21 | 0x100, 0x101 | M1 | Done, tested in Wokwi |
| Oil pressure | A | 0-5 V analog | 0x102 | M3 | Built, test in Wokwi |
| Fuel pressure | A | 0-5 V analog, low range 0-15 psi (carburettors) | 0x102 | M3 | Built, test in Wokwi |
| Air/fuel ratio (wideband) | A | 0-5 V analog | 0x102 | M3 | Built, test in Wokwi |
| Manifold pressure (MAP) | A | 0-5 V analog | 0x100 | M3 | Built, test in Wokwi |
| Throttle position (TPS) | A | 0-5 V analog | 0x100 | M3 | Built, test in Wokwi |
| Battery voltage | A | Analog through a divider | 0x104 | M3 | Built, test in Wokwi |
| 5 V sensor supply | A | Analog | (used to correct the others) | M3 | Built, test in Wokwi |
| Fuel level | A | Float sender, read by an ADS1115 on I2C | 0x104 | M5 | Built, test in Wokwi |
| Oil temperature | A | Temperature sender, read by an ADS1115 on I2C | 0x104 | M5 | Built, test in Wokwi |
| Air pressure, air temperature, humidity | A | BME280 chip on I2C, found by itself (no switch). Logged for tuning, not shown on the dash | 0x106 | M12 | Built, test in Wokwi; where to mount it is still to decide |
| Volts and amps feeding the nodes | A | INA226 module on I2C, found by itself (no switch) | 0x108 | M14 | Built, test in Wokwi |
| Cylinder head temp 1 and 2 | A | Type-K thermocouple on a MAX31855K chip | 0x103 | M6 | Built, test in Wokwi |
| Exhaust gas temp, cylinders 1&2 | A | Type-K thermocouple on a MAX31855K chip | 0x103 | M6 | Built, test in Wokwi |
| Exhaust gas temp, cylinders 3&4 | A | Second Type-K thermocouple on its own MAX31855K chip | 0x105 | M13 | Built, test in Wokwi |
| Transmission temperature | A | GM-style temperature sender in the gearbox oil, read by the ADS1115 on I2C | 0x105 | M13 | Built, test in Wokwi |
| GPS speed and position | F | Beitian BN-220 | 0x300, 0x301 | M8 | Firmware built, waiting for the board |
| Knock, cylinders 1-2 and 3-4 | E | Two piezo knock sensors on a TPIC8101 chip ([[Knock Sensing\|Knock-Sensing]]) | 0x110, 0x111 | M9 | Built, test in Wokwi |
| G-forces and turn rate | B | Motion sensor already on the dash board. Logged, not shown on the dash | 0x401, 0x402 | M15 | Built, to try on the board |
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

Cylinder head and exhaust temperatures are far too hot for a normal sensor, so each one uses a **Type-K thermocouple**: two different metal wires joined at the tip that make a tiny voltage when heated. A small converter chip, the **MAX31855K**, sits at the other end of each probe, measures that voltage, corrects for its own temperature, and hands Node A a ready-made reading. All four chips share one bus (SPI), and each has its own "select" wire so Node A talks to one at a time.

Why this chip: it only needs to be read, never set up, and it tells us exactly what is wrong when a probe fails.

Five times a second, Node A reads each chip and checks the answer:

- **Probe open** (wire off or broken): fault, open circuit.
- **Probe shorted to ground or to the supply** (chafed wire touching the engine or a live wire): fault, short circuit.
- **No answer from the chip** (chip missing, loose wire): fault, communication error.
- **Chip itself too hot** (over 125 C, its own correction stops being trustworthy): fault.
- **A temperature that makes no sense** (over 350 C for a cylinder head, over 1100 C for exhaust): fault, but the number is still sent so you can see it.

A broken probe is never shown as a temperature: the dash just sees "fault". The ignition is electrically noisy, so one odd reading is ignored; only three bad readings in a row (about half a second) count as a fault. Node A also counts every odd reading, so if that count keeps climbing while everything looks fine, the probe wires are picking up ignition noise and need better routing or shielding. The boards now sit inside the cabin, so each probe's wire runs through the firewall; use the proper thermocouple extension wire the whole way, with no copper joints.

Use **ungrounded** probes: a probe whose tip touches the metal body can't tell a short from a normal reading.

## How oil temperature, fuel level and transmission temperature work

These three use the classic kind of sender that old gauges use: a part whose **resistance** changes. The oil temperature sender's resistance drops as the oil heats up (a typical 2-wire one is about 2500 ohms at 20 C and under 200 ohms at 100 C), and the fuel sender is a float on an arm that slides along a resistor (for example 240 ohms empty and 33 ohms full).

Node A can't measure resistance directly, so each sender gets a small fixed resistor feeding it from the 3.3 V supply. The voltage between the two then tells us the sender's resistance. A small, very precise converter chip, the **ADS1115**, measures those voltages and also measures the 3.3 V supply itself, so a slightly high or low supply doesn't change the answer. It talks to Node A over a two-wire bus called I2C (pins 17 and 18), which other sensors can share later.

Senders come in a few standard types, so Node A knows several and you pick yours with the `sender` command (it's saved, like the other settings):

| Sensor | Choices | Default |
|---|---|---|
| Oil temperature | `bosch` (common 2-wire NTC), `gm` (GM-style 2-wire NTC), `vdo150` (VDO single-wire sender), `beta` (any NTC, from the two numbers on its data sheet: R25 and B) | `bosch` |
| Fuel level | `240-33` (aftermarket: 240 ohms empty, 33 full), `0-90` (GM: 0 empty, 90 full), `10-180` (VDO / European) | `240-33` |
| Transmission temperature | `gm` (GM-style 2-wire coolant sender, about 3500 ohms at 20 C and 177 at 100 C), `bosch`, `beta` (any NTC) | `gm` |

The transmission sender is the same kind of part as a GM coolant temperature sensor (GM 12146312 or ACDelco 213-928, 3/8" NPT), screwed into the gearbox oil. Its readings follow a typical table, so check it once with a thermometer: ice water, room temperature and hot water give three points to trim it with the `cal` command. Which gearbox port it threads into is still to be found.

Once you know your fuel sender, type `sender fuellevel 240-33` or `sender fuellevel 0-90`. For an oil sensor with a data sheet, `sender oiltemp beta 2000 3500` uses its R25 (2000 ohms) and B (3500). Changing the sender clears that sensor's calibration, because the old fix was for the old sender.

One catch with the GM `0-90` fuel sender: it reads 0 ohms when the tank is empty, which looks exactly like a wire shorted to the body. So with that sender a short shows as "empty" rather than a fault. The `240-33` sender doesn't have that problem.

Check your senders with an ohmmeter (oil sender in water at a known temperature, fuel sender at empty and full); small errors can then be trimmed with calibration like any other sensor.

Each reading is checked the same way as the others:

- **Wire off or broken**: the resistance looks enormous, so it's a fault (open circuit).
- **Sender shorted to the body**: almost no resistance, so it's a fault (short circuit).
- **No answer from the ADS1115 chip**: fault (communication error).
- **A value that makes no sense** (oil over 160 C): fault, but the number is still sent.

One odd reading is ignored; only three in a row (about half a second) count as a fault. Fuel sloshes around in the tank, so the fuel level is smoothed heavily: it takes a few seconds to settle, which stops the gauge swinging in every corner.

Use **dedicated senders** for Node A. A sender that also drives one of your existing dash gauges is already carrying that gauge's current, and the two would upset each other's readings.

## Installed sensors

Sensors go into the car one at a time, so each one has an **installed** switch. A sensor that isn't installed is sent as "not fitted": the dash hides it and nothing counts it as a fault. Once it's switched on, a broken wire or dead sender shows up as a fault. A fresh board has only RPM switched on. The switches are saved on Node A, so they survive a restart.

You can flip them two ways: from the serial console (below), or from the dash's **Sensors** screen (Settings > Sensors), which sends the change to Node A over CAN. Node A only accepts the dash's change while the engine is stopped, so a sensor can't vanish from the dash while you're driving.

Switching the battery or 5 V supply sensor on also adds them to the start-up board check: a weak battery gives a warning, while a bad 5 V supply stops Node A from running live, because every sensor powered from it would read wrong.

## Calibration

If a sensor reads a little off (say your mechanical gauge says 42 psi and Node A says 40), you can fix it without reflashing: each analog channel has an **offset** (added) and a **scale** (multiplied), saved on Node A. Small fixes only: the scale must stay between 0.5 and 2, and the offset within a quarter of the sensor's range (oil temperature and fuel level use the same limits). The thermocouples have the same two settings, with tighter limits: scale 0.8 to 1.2 and offset up to 50 C.

## Serial console commands

On the bench you can set these up by typing into the serial monitor (in Wokwi or over USB) and pressing Enter:

| Command | What it does |
|---|---|
| `help` | Lists the commands |
| `sensors` | Shows every channel: on/off, pin voltage or chip reading, value, status and calibration |
| `install oil on` | Switches a sensor on (names: rpm, supply, tps, map, oil, fuel, afr, batt, cht1, cht2, egt1, egt2, oiltemp, fuellevel, transtemp; or `all`) |
| `install oil off` | Switches it off again |
| `cal oil 2 1.0` | Adds 2 psi to oil pressure, scale unchanged |
| `cal oil reset` | Back to no correction |
| `cal egt1 -5 1.0` | Takes 5 C off the exhaust temperature |
| `cal fuellevel -3 1.0` | Takes 3 % off the fuel level |
| `sender` | Lists the oil temperature, fuel and transmission sender types and which one is chosen |
| `sender fuellevel 0-90` | Picks the GM 0-90 ohm fuel sender |
| `ina` | Shows the supply monitor: volts, amps and watts feeding the nodes, or "not fitted" |
| `dash install oil on` | Bench test only: Node A pretends to be the dash and sends itself the dash's CAN command, so you can watch the whole round trip in Wokwi |

The detailed numbers (curves, limits, timings) are in [`docs/architecture.md`](https://github.com/pilkeja/ESP32Porsche914/blob/main/docs/architecture.md#analog-senders) (analog senders), [the thermocouple section](https://github.com/pilkeja/ESP32Porsche914/blob/main/docs/architecture.md#thermocouples) and [the oil temperature and fuel level section](https://github.com/pilkeja/ESP32Porsche914/blob/main/docs/architecture.md#slow-resistive-senders-oil-temperature-fuel-level).

## What the statuses mean

| Status | Meaning |
|---|---|
| OK | Fresh, sensible reading |
| Stale | No new reading recently |
| Fault | Out of range, open circuit, short circuit or similar |
| Not fitted | No sensor installed for this signal yet |

## Volts and amps feeding the nodes

A small INA226 module sits in the fused 12 V wire that feeds the engine, knock and GPS nodes. The dash and the security board have their own supply, so they aren't in this number. Node A reads it, and the dash shows it on Diagnostics under **NODE SUPPLY**. It tells you what the electronics draw and what voltage reaches them, which helps when a board restarts or a fuse gets warm.

- **No switch to flip.** Node A finds the module on its own. Without one it just says "not fitted", never a fault.
- **No alerts.** It's there to look at. The battery voltage and its alerts still come from the battery sensor, as before.
- **It can't measure charging.** The module stops at about 8 A and an alternator makes far more, so it must not go in the alternator or battery cable. Above about 8.2 A the number stops climbing and turns amber.
- **0 V is normal** when Node A runs from USB with the car supply off.

## G-forces and turn rate

The dash board has a motion sensor built in, so this needs no extra parts. Fifty times a second the dash sends how hard the car is being pushed (**g-forces**) and how fast it is turning (**turn rate**), and Node A records both on the SD card. G-forces show how hard the car really pulls after a tuning change, and turn rate shows how it behaves in a corner.

- **For the log only.** The dash doesn't show it and there are no warnings from it.
- **Gravity counts.** Standing still, the sensor reads 1 g pointing at the ground. That is normal, and it's how a log reader can work out how the dash is tilted.
- **The directions are the sensor's, not the car's yet.** Which one means "forward" depends on how the dash is mounted, so that gets matched up once it's in place. Logs made before then are still good.
- **Engine shake is filtered out,** so the log shows the car moving and not the engine buzzing.
- **Mount the dash firmly.** If it can wobble, the wobble ends up in the log.

## Air pressure and temperature, and the fuel blend (for tuning)

Two things a carburettor tune depends on are now written into every log: **the air** and **the fuel**.

- **Air.** A small BME280 chip measures air pressure, temperature and humidity. Node A finds it on its own, so there is no switch to flip, and a board that isn't fitted yet is just "not fitted", not a fault. The value goes into the log every 10 seconds, and the log note records it at the start. It is not shown on the dash. The chip can't take engine-bay heat (85 C at most), so it needs a shady, breezy spot away from the heads and exhaust, and an open air path (not a sealed box). Where exactly is still to be decided.
- **Fuel.** On the dash, Settings > Fuel lets you pick two fuels (say 110 and 93 octane) and how much of each, for example 75 % 93 and 25 % 110. Node A remembers it, so you only change it when the tank changes. The log note records it (with a rough estimated octane for the mix), and the log itself carries it too, so whoever reads the log later, you or an AI, knows which fuel the engine was running. Until you set it, the log says "not set".
