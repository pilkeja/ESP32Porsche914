# Power supply for the nodes (off-the-shelf, no board)

Proposed and agreed with James 2026-12-22. It replaces the custom supply perfboard described in the first version of this page (diode-OR, hold relay driven from an MCP23008, CD4060B timer, per-node fuses): James found that far more than he wants to build. **Draft: nothing here is built or bench-tested.** Ratings marked "from the listing title" were not checked against a datasheet.

## What it does

Gives every node its own small buck converter, keeps Nodes A, B, E and F powered for about 75 minutes after key-off (so Node A can close the SD log and run a garage Wi-Fi session), and keeps Node C powered all the time (it must watch the car while parked). Nothing on this list is read from CAN, and nothing received over CAN can switch it.

## Block diagram (text)

```
Master disconnect (itself fused upstream)
   |
Always-on circuit, existing 7.5 A fuse, 18 AWG from here on
   |-- reverse-polarity diode across 12 V and ground (right after the fuse)
   |-- 18 V TVS across 12 V and ground (same place)
   |-- splice
        |-- Node C: 5 V buck-boost (6-36 V in) -> Node C           (always on)
        |-- timer relay, 12 V off-delay, about 75 min
              |  trigger <- output of the latched relay (through a 1N4007)
              |-- DROK buck-boost, set to 12.0 V
                    |-- 4-way block
                          |-- twisted pair -> small buck -> Node A
                          |-- twisted pair -> small buck -> Node B
                          |-- twisted pair -> small buck -> Node E
                          |-- twisted pair -> small buck -> Node F
The ignition switch is separate (James starts the car by latching on first, then turning the ignition on). It goes only to: Node A ignition sense (GPIO 47), Node C ignition input.
Ground: every return wire -> ground bar (the star point) -> 2 AWG to the transmission, and the battery negative.
```

If Nodes E and F share one box ([hardware_layouts.md](hardware_layouts.md)), they share one pair and one buck.

## Parts and why

| Part | What it does | Notes |
|---|---|---|
| Existing 7.5 A always-on fuse | Protects the 18 AWG wire. 10 A is the most 18 AWG should have; real load is about 1.5 A at 12 V (about 15 W peak, mostly the shift-light strip) | The master disconnect is fused upstream of this circuit; opening it also powers down Node C |
| Reverse-polarity diode, e.g. 6A10 (6 A, 1000 V) | Wired backwards across 12 V and ground. A reversed supply makes it conduct and blow the fuse in milliseconds, before anything else sees it | No voltage drop in normal use |
| 18 V TVS, through-hole unidirectional, e.g. 5KP18A | Clamps alternator load-dump spikes to about 29 V, under the DROK's 30 V input limit | A 24 V jump-start would make it conduct: jump-start from a 12 V source only. Surface-mount parts (SM8S) do not fit screw terminals |
| Timer relay, 12 V | Closes when the latched relay is switched on, stays closed about 75 minutes after it goes off | Must be an **off-delay** (the timer starts when the trigger is removed, not an on-delay), restart if the latched relay comes back on, and carry 10 A of 12 V DC. Chosen candidate (James, 2026-12-22): the Valefod "DC 6-30V Timer Relay Programmable Delay Relay Module" (2-pack on Amazon, 4 buttons and a 3-digit display). Per its manual, **mode P4 is trigger delay-off**: the relay is on while the trigger is present and stays on for the set time after it goes away; a new trigger during the delay resets the timer. Range 0.1 s to 999 min (set about 75 min). Supply 6-30 V, 20 mA idle and 50 mA working, optocoupler-isolated trigger (3-24 V), relay rated 10 A at 30 V DC. Check on the bench that settings survive a power loss (the manual does not say) and which trigger polarity it wants. Alternative: InPower VCM-04-03HA (about $103, 0-3 h) Set the time to at least 65 minutes (garage Wi-Fi session up to 60 plus the 10 minute request window in [wifi_service.md](wifi_service.md)). Put a 1N4007 in series with the trigger |
| DROK buck-boost, 5.5-30 V in, 0.5-30 V out, 4 A / 35 W (from the listing title) | Keeps the held 12 V steady through the dip while cranking, and trims spikes | Put it **after** the timer relay so it draws nothing while parked. Set 12.0 V with a meter before connecting anything, then lock the adjustment knobs (vibration). 35 W is about 2.9 A at 12 V, about twice the load. Check its listing for short-circuit protection; the 7.5 A fuse protects the wire either way |
| 4-way distribution block | Splits the held 12 V to Nodes A, B, E, F | |
| Small 12 V to 5 V buck at each of A, B, E, F | The node's 5 V, next to the node | Ordinary part is fine: its input is the steady 12 V. 100 nF plus 47-100 uF on its input and 220 uF 16 V on its output (the 2200 uF 16 V parts are 5 V side only) |
| 5 V buck-boost (6-36 V in) at Node C | So Node C survives cranking and does not reset (a reset during cranking can release the immobilizer block, [node_c.md](node_c.md)) | Entry point into the LILYGO board is still open (C14) |
| Ground bar | The star point | See Grounding |

**Wire:** 18 AWG (1 mm2) twisted pairs for every run up to about 5 m. Run each node's CAN pair in the same bundle as its 12 V pair.

## Ignition sense (Node A GPIO 47)

Node A still needs to know key on and key off (log closing, garage Wi-Fi rules, [wifi_service.md](wifi_service.md)). Use one of James's PC817 modules with an extra **4.7 k resistor in series with the ignition wire** and a 1N4148 across the module's input, reversed. With the module's own resistor (about 1 k) that gives roughly 2 mA at 12 V. Modules differ, so check the one you use before wiring. The output side pulls GPIO 47 low against Node A's 10 k pull-up to 3.3 V: low = key on. Node C has its own ignition input ([node_c.md](node_c.md)). The ignition tap for all three (timer trigger, Node A, Node C) comes from a fused switched circuit that stays live while cranking.

## Grounding

- **Star ground, no exceptions.** One star point, the ground bar. Battery negative, every node's return wire and the cable from the engine all land there. No node, box, bracket or screw is bonded to the chassis, and the chassis is never a return path.
- **Engine and transmission are deliberate ground points.** Large straps join the engine to the transmission, and one 2 AWG cable runs from the transmission to the star point (James 2026-12-22). Senders that ground through their body (oil and fuel pressure, oil temperature, fuel level) therefore return to the star point through that cable.
- **Expect a shift while cranking.** The starter's return current also flows through the engine and that cable, so the engine block sits a few tens to a couple of hundred millivolts above the star point for a moment (an estimate, not measured). Readings from body-grounded senders can jump while cranking. Check on the car; it matters most for the low-resistance senders ([architecture.md](architecture.md#slow-resistive-senders-oil-temperature-fuel-level)).
- **CAN needs a common reference:** each node's ground return is that reference, which is why the CAN pair rides with the 12 V pair.

## Thermocouple probes and wiring

Both EGT and CHT use **ungrounded (insulated-junction) Type-K probes**. The engine is a ground point, so a probe whose tip is bonded to its washer or sheath pulls a MAX31855K input to ground; the chip then reports a short to GND, or reads wrongly. Sharing the same star ground does not fix that: the chip checks its input voltage, and Analog Devices says its thermocouple chips are not intended for a grounded tip and gives no accuracy guarantee (their note is for the MAX31856, the MAX31855 datasheet does not discuss it; not bench-tested here).

- **CHT:** an ungrounded spark plug gasket (washer) probe under each plug. Check the plug size first (14 mm is typical; confirm for the 914 engine).
- **EGT:** a sheathed ungrounded probe in the exhaust, not a grounded or exposed-junction one.
- **Check before fitting:** with a meter, there must be no connection between either lead and the washer or sheath. Many listings do not say which kind they sell, so ask the seller.
- **Wiring:** Type-K extension wire (shielded twisted pair) all the way to the MAX31855K, no copper joints; shield tied to the chip's ground at the chip end only, never at the probe or the engine; ferrites on the leads and 10 nF across T+/T- at the chip ([architecture.md](architecture.md#electrical-notes)); keep the leads away from the coil and HT wires.

## What this gives up compared with the custom board

- **Node A can no longer release the rail early or extend it.** The timer relay holds for its set time after every key-off. Its timer is also the hardware time limit, so a crashed node cannot flatten the battery. Cost: about 0.3 Ah per stop (estimate).
- **No MCP23008 hold output and no CD4060B.** Node A's firmware still expects the MCP23008 at boot, so a "hold is external" setting is needed before the car runs on this; that is a separate firmware change.
- **No per-node fuses.** A short in one node's wire blows the single 7.5 A fuse and takes every node down. Acceptable for short 18 AWG runs and tiny loads.
- **Parked drain:** the timer module and Node C are on all the time. Measure the total once built.

## Bring-up order (when parts arrive)

1. Board self-test passed on Node A first (hardware gate in CLAUDE.md).
2. Bench supply with a 1 A current limit; no nodes connected.
3. Reverse-polarity check: feed the diode through a 1 A fuse the wrong way round; the fuse must blow.
4. Timer relay: trigger on, relay closes; trigger off, it stays closed for the set time, then opens; trigger on again during the delay restarts it.
5. DROK: set 12.0 V with the meter (no load), then check 12 V holds with 6 V, 9 V and 14 V in. Lock the knobs.
6. Each node's buck on the bench alone: 5 V out with no node attached.
7. Connect Node A first, then B, E, F, and Node C on its own always-on path, one at a time.

## Open

- Timer relay model and the exact time setting; Node C's 5 V buck-boost model and its entry point into the LILYGO board.
- The firmware "hold is external" setting for Node A.
- Parked drain of the timer module plus Node C.
- Whether E and F share a box.
- Starter-current shift of the engine ground during cranking: measure on the car.
