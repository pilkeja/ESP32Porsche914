# Power supply for the nodes (off-the-shelf, no board)

Agreed with James 2026-12-22 (revised the same evening: the held side follows his latched relay, no timer). It replaces the custom supply perfboard described in the first version of this page (diode-OR, hold relay driven from an MCP23008, CD4060B timer, per-node fuses): James found that far more than he wants to build. **Draft: nothing here is built or bench-tested.** Ratings marked "from the listing title" were not checked against a datasheet.

## What it does

Powers Nodes A, E and F, the dash (Node B) and the shift-light strip whenever the car's **latched relay** is on (so the garage Wi-Fi session works with the ignition off, and Node A can close the SD log before power goes). They all share one fixed 5 V converter behind the DROK (James, 2026-12-26). Node C has its own small step-down on the always-on side and runs on its own cell with the disconnect open ([node_c.md](node_c.md#power-while-parked)). Nothing on this list is read from CAN, and nothing received over CAN can switch it.

**How the car is started and parked (James):** close the mechanical negative battery disconnect (powers the always-on side), press the momentary switch that latches the latched relay (powers the ignition circuit and the other circuits), then the separate ignition switch, the separate fuel switch, the starter. For a garage Wi-Fi session: disconnect closed, latch on, ignition and fuel off. Parking: ignition off, wait a few seconds for the log file to close, unlatch, then open the disconnect. The disconnect is never opened during Wi-Fi work.

## Block diagram (text)

```
Master disconnect (itself fused upstream)
   |
Always-on circuit, existing 7.5 A fuse, 18 AWG from here on
   |-- reverse-polarity diode across 12 V and ground (right after the fuse)
   |-- 18 V TVS across 12 V and ground (same place)
   |-- splice
        |-- Node C's own 5 V step-down (40 V input), always on
              |-- Node C: USB-C or VBUS pad (its 18650 cell sits behind the power chip)
        (the latched relay is existing: ignition circuit and other circuits hang on it)
Latched relay output, tapped before the ignition switch, through its own fuse (fuse block), 18 AWG
   |-- second 18 V TVS across VIN and ground (to the ground bar)
   |-- INA226 module: fuse -> VIN, VOUT -> DROK input (measures this whole feed; signals to Node A)
   |-- DROK buck-boost, set to 12.0 V
         |-- one twisted pair -> the 10 A fixed 5 V converter
               |-- 5 V block, a separate wire from it to each of:
                     Node A, Node E, Node F, Node B (dash)
                     2 A fuse -> shift light strip and its driver board
Ignition switch (separate) goes only to: Node A ignition sense (GPIO 47), Node C ignition input.
Ground: every return wire -> ground bar (the star point) -> 2 AWG to the transmission, and the battery negative (car side of the negative disconnect).
```

## Parts and why

| Part | What it does | Notes |
|---|---|---|
| Existing 7.5 A always-on fuse | Protects the 18 AWG wire of the always-on side, which now carries only Node C's step-down (a small load). 10 A is the most 18 AWG should have | The master disconnect is fused upstream of this circuit; opening it puts Node C on its cell |
| Fuse for the latched-relay feed (from the fuse block, 5 A or less for 18 AWG) | Protects the held 12 V wire to the DROK. The load is Nodes A, E, F, the dash and the strip: about 3.5 A at 5 V at most, so roughly 1.6-2 A at 12 V (estimates, not measured) | Tap the latched relay output **before** the ignition switch, so the ignition switch stays separate |
| Reverse-polarity diode, e.g. 6A10 (6 A, 1000 V) | Wired backwards across 12 V and ground. A reversed supply makes it conduct and blow the fuse in milliseconds, before anything else sees it | No voltage drop in normal use |
| 18 V TVS, through-hole unidirectional, e.g. 5KP18A | Clamps alternator load-dump spikes to about 29 V, under the DROK's 30 V input limit | A 24 V jump-start would make it conduct: jump-start from a 12 V source only. Surface-mount parts (SM8S) do not fit screw terminals |
| DROK buck-boost, 5.5-30 V in, 0.5-30 V out, 4 A / 35 W (from the listing title) | Keeps the held 12 V steady through the dip while cranking, and trims spikes | Fed from the latched relay output, so it draws nothing while the latch is off. Set 12.0 V with a meter before connecting anything, then lock the adjustment knobs (vibration). 35 W is about 2.9 A at 12 V, far above the load. Check its listing for short-circuit protection; the 7.5 A fuse protects the wire either way |
| INA226 module, "R010" (10 mOhm) shunt | Measures the volts and amps of the latched feed for the dash and the log | In series with the feed. Reads up to about 8.2 A. See "Supply monitor" below |
| 18 V TVS, a second one, same type | Clamps spikes on the latched feed, across the INA226's VIN and ground | Its ground goes to the ground bar, not to the module |
| 10 A fixed 5 V converter (James's potted 12/24 V to 5 V buck) | Makes the 5 V for Nodes A, E, F, the dash and the strip, from the DROK's steady 12.0 V | James 2026-12-26. Read the label: fixed 5 V output and the input range (it only sees 12.0 V). Load about 3.5 A at most, about 20 W (estimates). See "Shared 5 V converter" |
| 5 V distribution block or bar | Gives each node and the strip its own 5 V wire | Replaces the 4-way 12 V block. Add 100 uF across 5 V and ground at each node |
| Small 12 V to 5 V step-down for Node C (40 V-rated input, 2-3 A) | Node C's own supply on the always-on side, into USB-C or the VBUS pad | The modem's short peaks need the current; model to choose. Not bench-tested |
| 18650 cell, 3500 mAh, on Node C | Runs Node C through cranking and while the disconnect is open | Check its temperature rating ([node_c.md](node_c.md#power)). Not bench-tested |
| Ground bar | The star point | See Grounding |

**Wire:** 18 AWG (1 mm2) twisted pairs for every run up to about 5 m. Run each node's CAN pair in the same bundle as that node's power wires. With the nodes in the cabin (see below) the runs are probably 1-2 m: measure them before buying wire.

## Where the nodes sit

James decided on 2026-12-26 that Nodes A, E and F go inside the cabin, on the firewall, and the dash (Node B) sits under the dash, about 4 ft (1.2 m) of cable away from the 5 V block. Reasons: the runs to the engine sensors are shorter than from the trunk, there is room, the fused 12 V is within reach, the star ground already runs through the cabin to the dash, and the GPS antenna is easier to place and everything is easier to test. The power design above is unchanged. What the move changes:

- **12 V and CAN runs between nodes are short.** One 12 V pair runs from the DROK to the 5 V converter; the 5 V wires from there to each board are short. The bus ends and their termination resistors stay at the two ends of the bus ([architecture.md](architecture.md#electrical-notes)).
- **The ground bar, the DROK and the fuses sit in the cabin,** next to the fused 12 V. The 2 AWG cable from the transmission to the star point now also passes through the firewall; use a grommet and keep it clear of sharp edges.
- **The long wires are the sensor wires.** Thermocouple extension wire (shielded twisted pair, no copper joints), the resistive and 0-5 V senders and Node E's knock cable go through the firewall to the boards. Keep them away from the coil and HT leads and check the readings for noise on the engine. Cable lengths are not measured yet.
- **The air sensor (BME280)** needs a spot outside the cabin air within about 1 m of Node A's I2C bus ([architecture.md](architecture.md#air-sensor-and-fuel-blend)). Open.
- **Heat:** the boards are out of the engine bay's heat (the MAX31855K chips are rated to 85 C), but a cabin in summer sun is still hot; keep boxes out of direct sun.

## Shared 5 V converter (Nodes A, E, F, dash, strip)

Agreed with James 2026-12-26: fewer converters, and everything in the cabin is close together. **Not bench-tested.**

- **Where it sits:** behind the DROK, so its input is a steady 12.0 V and it follows the latched relay. The dash and the strip therefore go dark when you unlatch and draw nothing while parked, and they ride through cranking on the DROK's 12 V.
- **Size:** the 10 A converter James already has. Estimated load at 5 V (not measured): Node A about 0.6 A, Node E 0.3 A, Node F 0.15 A, dash about 0.5 A, strip up to 2 A (the firmware cap): about 3.5 A, roughly 20 W. At 12 V that is about 1.6-2 A, inside the DROK's rating (read the rating off the ZK-DP60 that arrived; this page still quotes the listing's 4 A / 35 W) and inside the 5 A fuse.
- **Fixed 5 V:** check its label before wiring; some of these have an adjustable output. Measure 5.0 V with no load before connecting anything.
- **One failure takes five boards down:** Node A, E, F, the dash and the strip go dark together. The analog gauges are the backup, and Node C is unaffected (its own step-down and cell).
- **Noise:** the LED strip shares this converter with the knock board. Give the strip and every board their own 5 V wire from the 5 V block, with 100 uF at each board, and check the knock signal on the engine.
- **USB:** unplug a board's 5 V lead before connecting a computer to its USB, unless that board's schematic shows a diode that stops back-feeding. For Node C, **never connect a computer to its USB while its 5 V is connected.**
- **Dash run (about 4 ft):** a twisted 18 AWG pair, 5 V and ground, from the 5 V block to the dash. 18 AWG is about 21 mohm per metre, so 1.2 m out and back is about 0.05 ohm: about 0.03 V lost at 0.5 A. Run the dash's CAN pair in the same bundle.
- **Strip wire:** give the strip its own twisted 18 AWG pair from the 5 V block. At 2 A over the same 4 ft the loss is about 0.1 V; the strip's real run length is not measured yet. If it is much longer, use thicker wire.

## Node C's step-down

Node C keeps its own step-down on the raw always-on 12 V, behind the always-on fuse, the reverse-polarity diode and the TVS, so it sees load dumps (clamped to about 29 V) and the dip while cranking, which its cell rides through. It feeds USB-C or the VBUS pad so the power chip can tell when car power is gone ([node_c.md](node_c.md#power-while-parked)).

## Supply monitor (INA226)

Agreed with James 2026-12-25. An INA226 module sits in the latched-relay feed, after its fuse and before the DROK. It shows what Nodes A, E and F, the dash and the strip draw through the 5 V converter (not Node C, which has its own step-down) and the voltage that reaches it. Node A reads it and sends 0x108 ([can_map.md](can_map.md)); the dash shows it on Diagnostics. Firmware: [architecture.md](architecture.md#supply-monitor-ina226). **Not bench-tested.**

| Module terminal | Goes to |
|---|---|
| VIN (screw) | The latched feed, right after its fuse, with the TVS from here to the ground bar |
| VOUT (screw) | DROK input + |
| GND (screw terminals) | **Nothing.** Leave them empty: every return goes to the ground bar (star ground) |
| 3.3 V, GND, SDA, SCL | Node A: 3V3, GND, GPIO 17, GPIO 18 (the I2C bus of the ADS1115) |
| ALERT | Nothing |

- **Address:** 0x40, both address pins to ground (the usual delivery state).
- **Wire length:** the fuse, the module and Node A are within 12 in (30 cm), so the I2C wires stay short.
- **What it cannot do:** measure the alternator's charging current. The shunt's range ends at 81.92 mV / 10 mOhm, about 8.2 A, and an alternator delivers several times that. It is also not in the battery cable, and must never be: the starter current would destroy it. "Charging" on the dash is still judged from the battery voltage on GPIO 9, and the battery alerts are unchanged.
- **Losses:** at 1.5 A the shunt drops 15 mV; at 8 A it drops 80 mV and turns 0.64 W into heat.
- **Limits:** the chip allows at most 36 V on its inputs (40 V absolute maximum); the TVS holds a load dump to about 29 V. It allows only 0.3 V the wrong way round, less than a diode or TVS drops, so a reversed battery blows the fuse but may still damage this module. Check polarity before closing the fuse.
- **If it fails:** the shunt is in series, so a broken shunt or loose screw switches off Nodes A, E and F. Everything after it can be reconnected by moving the VOUT wire to VIN.
- **Volts read 0 but amps are right:** on some INA226 boards the voltage input is a separate pin or pad (VBUS or VBS) that has to be linked to VIN. Check the board.

## Ignition sense (Node A GPIO 47)

Node A still needs to know ignition on and off (log closing, garage Wi-Fi rules, [wifi_service.md](wifi_service.md)). Use one of James's PC817 modules with an extra **4.7 k resistor in series with the ignition wire** and a 1N4148 across the module's input, reversed. With the module's own resistor (about 1 k) that gives roughly 2 mA at 12 V. Modules differ, so check the one you use before wiring. The output side pulls GPIO 47 low against Node A's 10 k pull-up to 3.3 V: low = key on. Node C has its own ignition input ([node_c.md](node_c.md)). The ignition tap for both (Node A, Node C) comes from a fused switched circuit that stays live while cranking.

## Grounding

- **Star ground, no exceptions.** One star point, the ground bar. Battery negative, every node's return wire and the cable from the engine all land there. No node, box, bracket or screw is bonded to the chassis, and the chassis is never a return path.
- **Engine and transmission are deliberate ground points.** Large straps join the engine to the transmission, and one 2 AWG cable runs from the transmission to the star point (James 2026-12-22). Senders that ground through their body (oil and fuel pressure, oil temperature, fuel level) therefore return to the star point through that cable.
- **Expect a shift while cranking.** The starter's return current also flows through the engine and that cable, so the engine block sits a few tens to a couple of hundred millivolts above the star point for a moment (an estimate, not measured). Readings from body-grounded senders can jump while cranking. Check on the car; it matters most for the low-resistance senders ([architecture.md](architecture.md#slow-resistive-senders-oil-temperature-fuel-level)).
- **CAN needs a common reference:** each node's ground return is that reference, which is why the CAN pair rides with the node's power and ground wires.

## Thermocouple probes and wiring

Both EGT and CHT use **ungrounded (insulated-junction) Type-K probes**. The engine is a ground point, so a probe whose tip is bonded to its washer or sheath pulls a MAX31855K input to ground; the chip then reports a short to GND, or reads wrongly. Sharing the same star ground does not fix that: the chip checks its input voltage, and Analog Devices says its thermocouple chips are not intended for a grounded tip and gives no accuracy guarantee (their note is for the MAX31856, the MAX31855 datasheet does not discuss it; not bench-tested here).

- **CHT:** an ungrounded spark plug gasket (washer) probe under each plug. Check the plug size first (14 mm is typical; confirm for the 914 engine).
- **EGT:** a sheathed ungrounded probe in the exhaust, not a grounded or exposed-junction one.
- **Check before fitting:** with a meter, there must be no connection between either lead and the washer or sheath. Many listings do not say which kind they sell, so ask the seller.
- **Wiring:** Type-K extension wire (shielded twisted pair) all the way to the MAX31855K, no copper joints; shield tied to the chip's ground at the chip end only, never at the probe or the engine; ferrites on the leads and 10 nF across T+/T- at the chip ([architecture.md](architecture.md#electrical-notes)); keep the leads away from the coil and HT wires.

## What this gives up compared with the custom board

- **No automatic cut-off.** With the latch on, the nodes stay powered until you unlatch or open the negative disconnect; there is no 75-minute backstop. Node A cannot release the rail early either. The firmware's own Wi-Fi session limits (60 minutes, 15 minutes with no device) still apply to the radio.
- **No MCP23008 hold output and no CD4060B.** The rail simply follows the latch. Node A's firmware no longer looks for the MCP23008 (removed 2026-12-25).
- **No per-node fuses.** A short in one node's wire blows the single fuse for the latched-relay feed and takes Nodes A, E and F down. Acceptable for short 18 AWG runs and tiny loads.
- **Parked drain:** with the disconnect open nothing draws from the car; with it closed and the latch off, only Node C's step-down does (about its own load). With it open, Node C uses its own cell, not the car's battery.
- **Disconnect on the negative leg:** the ground bar must sit on the car side of it, and a laptop on USB must not ground a node while the disconnect is open.

## Bring-up order (when parts arrive)

1. Board self-test passed on Node A first (hardware gate in CLAUDE.md).
2. Bench supply with a 1 A current limit; no nodes connected.
3. Reverse-polarity check: feed the diode through a 1 A fuse the wrong way round; the fuse must blow.
4. Latched-relay feed: latch on, the DROK input has 12 V; latch off, it drops. Then check Node A shows ignition off with the ignition switch off and the latch on (garage session condition).
5. INA226 (no nodes, Node A on USB): with the latch off, `ina` on Node A's console shows about 0 V and 0 A; with it on, compare the volts with the meter, then a known load (for example 1 A) with the meter in series. A minus sign on the amps means VIN and VOUT are swapped.
6. DROK: set 12.0 V with the meter (no load), then check 12 V holds with 6 V, 9 V and 14 V in. Lock the knobs.
7. The 5 V converter behind the DROK: 5.0 V out with no board attached, then with a 2 A load. Then connect Node A, E, F, the dash and the strip, one at a time, and read the INA226.
8. Node C's own step-down: 5 V out with no node attached, then Node C.
9. Unlatch: the dash, the strip, A, E and F go dark and Node C keeps running. Then open the disconnect: Node C keeps running on its cell ([node_c.md](node_c.md#power-while-parked)).

## Open

- The 10 A converter's label (fixed 5 V, input range) and the real load of the whole 5 V side; Node C's step-down model.
- Whether the reverse-polarity diode on the always-on branch also covers the latched-relay branch, or that branch needs its own (the TVS part is settled: a second one at the INA226's VIN).
- Starter-current shift of the engine ground during cranking: measure on the car.
