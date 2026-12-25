# Power supply for the nodes (off-the-shelf, no board)

Agreed with James 2026-12-22 (revised the same evening: the held side follows his latched relay, no timer). It replaces the custom supply perfboard described in the first version of this page (diode-OR, hold relay driven from an MCP23008, CD4060B timer, per-node fuses): James found that far more than he wants to build. **Draft: nothing here is built or bench-tested.** Ratings marked "from the listing title" were not checked against a datasheet.

## What it does

Gives every node its own small buck converter, powers Nodes A, B, E and F whenever the car's **latched relay** is on (so the garage Wi-Fi session works with the ignition off, and Node A can close the SD log before power goes), and keeps Node C powered all the time while the negative battery disconnect is closed (it must watch the car while parked). Nothing on this list is read from CAN, and nothing received over CAN can switch it.

**How the car is started and parked (James):** close the mechanical negative battery disconnect (powers the always-on side), press the momentary switch that latches the latched relay (powers the ignition circuit and the other circuits), then the separate ignition switch, the separate fuel switch, the starter. For a garage Wi-Fi session: disconnect closed, latch on, ignition and fuel off. Parking: ignition off, wait a few seconds for the log file to close, unlatch, then open the disconnect. The disconnect is never opened during Wi-Fi work.

## Block diagram (text)

```
Master disconnect (itself fused upstream)
   |
Always-on circuit, existing 7.5 A fuse, 18 AWG from here on
   |-- reverse-polarity diode across 12 V and ground (right after the fuse)
   |-- 18 V TVS across 12 V and ground (same place)
   |-- splice
        |-- Node C: 5 V step-down (40 V input) -> Node C + battery  (always on)
        (the latched relay is existing: ignition circuit and other circuits hang on it)
Latched relay output, tapped before the ignition switch, through its own fuse (fuse block), 18 AWG
   |-- DROK buck-boost, set to 12.0 V
         |-- 4-way block
               |-- twisted pair -> small buck -> Node A
               |-- twisted pair -> small buck -> Node B
               |-- twisted pair -> small buck -> Node E
               |-- twisted pair -> small buck -> Node F
Ignition switch (separate) goes only to: Node A ignition sense (GPIO 47), Node C ignition input.
Ground: every return wire -> ground bar (the star point) -> 2 AWG to the transmission, and the battery negative (car side of the negative disconnect).
```

If Nodes E and F share one box ([hardware_layouts.md](hardware_layouts.md)), they share one pair and one buck.

## Parts and why

| Part | What it does | Notes |
|---|---|---|
| Existing 7.5 A always-on fuse | Protects the 18 AWG wire of the always-on side (Node C). 10 A is the most 18 AWG should have; real load is about 1.5 A at 12 V (about 15 W peak, mostly the shift-light strip) | The master disconnect is fused upstream of this circuit; opening it also powers down Node C |
| Fuse for the latched-relay feed (from the fuse block, 5 A or less for 18 AWG) | Protects the held 12 V wire to the DROK. Real load is about 1.5 A at 12 V (about 15 W peak, mostly the shift-light strip) | Tap the latched relay output **before** the ignition switch, so the ignition switch stays separate |
| Reverse-polarity diode, e.g. 6A10 (6 A, 1000 V) | Wired backwards across 12 V and ground. A reversed supply makes it conduct and blow the fuse in milliseconds, before anything else sees it | No voltage drop in normal use |
| 18 V TVS, through-hole unidirectional, e.g. 5KP18A | Clamps alternator load-dump spikes to about 29 V, under the DROK's 30 V input limit | A 24 V jump-start would make it conduct: jump-start from a 12 V source only. Surface-mount parts (SM8S) do not fit screw terminals |
| DROK buck-boost, 5.5-30 V in, 0.5-30 V out, 4 A / 35 W (from the listing title) | Keeps the held 12 V steady through the dip while cranking, and trims spikes | Fed from the latched relay output, so it draws nothing while the latch is off. Set 12.0 V with a meter before connecting anything, then lock the adjustment knobs (vibration). 35 W is about 2.9 A at 12 V, about twice the load. Check its listing for short-circuit protection; the 7.5 A fuse protects the wire either way |
| 4-way distribution block | Splits the held 12 V to Nodes A, B, E, F | |
| Small 12 V to 5 V buck at each of A, B, E, F | The node's 5 V, next to the node | Ordinary part is fine: its input is the steady 12 V. 100 nF plus 47-100 uF on its input and 220 uF 16 V on its output (the 2200 uF 16 V parts are 5 V side only) |
| 12 V to 5 V step-down (40 V-rated input) at Node C, with a lithium battery on the board | The step-down is Node C's 5 V; the battery carries it through cranking, so it does not reset (a reset during cranking can release the immobilizer block, [node_c.md](node_c.md)) | James 2026-12-24. Entry point into the LILYGO board is still open (C14). Not bench-tested |
| Ground bar | The star point | See Grounding |

**Wire:** 18 AWG (1 mm2) twisted pairs for every run up to about 5 m. Run each node's CAN pair in the same bundle as its 12 V pair.

## Ignition sense (Node A GPIO 47)

Node A still needs to know ignition on and off (log closing, garage Wi-Fi rules, [wifi_service.md](wifi_service.md)). Use one of James's PC817 modules with an extra **4.7 k resistor in series with the ignition wire** and a 1N4148 across the module's input, reversed. With the module's own resistor (about 1 k) that gives roughly 2 mA at 12 V. Modules differ, so check the one you use before wiring. The output side pulls GPIO 47 low against Node A's 10 k pull-up to 3.3 V: low = key on. Node C has its own ignition input ([node_c.md](node_c.md)). The ignition tap for both (Node A, Node C) comes from a fused switched circuit that stays live while cranking.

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

- **No automatic cut-off.** With the latch on, the nodes stay powered until you unlatch or open the negative disconnect; there is no 75-minute backstop. Node A cannot release the rail early either. The firmware's own Wi-Fi session limits (60 minutes, 15 minutes with no device) still apply to the radio.
- **No MCP23008 hold output and no CD4060B.** The rail simply follows the latch. Node A's firmware still tries the MCP23008 at boot, so check on the first bench run that it does not report a power fault.
- **No per-node fuses.** A short in one node's wire blows the single fuse for the latched-relay feed and takes every node down. Acceptable for short 18 AWG runs and tiny loads.
- **Parked drain:** with the disconnect open nothing draws; with it closed and the latch off only Node C and the always-on side do.
- **Disconnect on the negative leg:** the ground bar must sit on the car side of it, and a laptop on USB must not ground a node while the disconnect is open.

## Bring-up order (when parts arrive)

1. Board self-test passed on Node A first (hardware gate in CLAUDE.md).
2. Bench supply with a 1 A current limit; no nodes connected.
3. Reverse-polarity check: feed the diode through a 1 A fuse the wrong way round; the fuse must blow.
4. Latched-relay feed: latch on, the DROK input has 12 V; latch off, it drops. Then check Node A shows ignition off with the ignition switch off and the latch on (garage session condition).
5. DROK: set 12.0 V with the meter (no load), then check 12 V holds with 6 V, 9 V and 14 V in. Lock the knobs.
6. Each node's buck on the bench alone: 5 V out with no node attached.
7. Connect Node A first, then B, E, F, and Node C on its own always-on path, one at a time.

## Open

- Node C's 5 V step-down model, its battery, and the entry point into the LILYGO board.
- Where the 18 V TVS and reverse diode sit so they also cover the latched-relay branch (they are drawn on the always-on branch; add a second TVS at the DROK input if the latched circuit is not behind them).
- Whether E and F share a box.
- Starter-current shift of the engine ground during cranking: measure on the car.
