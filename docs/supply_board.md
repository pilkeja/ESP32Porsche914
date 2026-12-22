# Supply board

Proposed 2026-12-20, approved by James the same day; reworked 2026-12-22 (one fused 12 V feed and one local buck converter per node, star ground only). **Draft: nothing here is built or bench-tested, and the ratings are proposals until the converter's datasheet is checked.** The circuit itself (diode-OR, hold relay, MCP23008, CD4060B timer, ignition sense) is specified in [wifi_service.md](wifi_service.md) "Latched telemetry supply"; this page adds the distribution, grounding, protection, fusing and part ratings around it. If they disagree, wifi_service.md wins. Perfboard size: 12 x 8 cm ([hardware_layouts.md](hardware_layouts.md)), to be re-checked now the board only distributes 12 V.

## What it does

Takes the car's 12 V, protects it, and sends it on a **fused wire pair to each node**. Each node turns it into 5 V with its **own small buck converter**, right next to the node. The board keeps the held 12 V rail (12V-T) up after key-off long enough to close the log (and for a garage Wi-Fi session). Node C gets its own permanent, always-on feed. Nothing on this board is read from CAN, and nothing received over CAN can switch it.

**Why no shared 5 V rail:** the nodes are in different places. A 5 V wire run over metres loses voltage under load (about 0.4 V for 3 A over 4 m out and 4 m back in 1 mm2 wire, an estimate), picks up ignition noise, and a short on it can draw a large current before a fuse reacts. The same power at 12 V draws less than half the current, so the drop is small, a fuse at the board protects the whole run, and the buck next to the node cleans up what the engine bay adds.

## Block diagram (text)

```
Battery +12 V (permanent) -- F2 5 A --+-- D2 ---- hold relay contact --+
                                      |                               |
                                      +-- D3 -- relay coil -- MOSFET  |
                                      |                               +-- TVS1 -- rail 12V-T --+-- FA 2 A -- twisted pair --> buck at Node A
Switched ignition +12 V -- F1 5 A -- D1 ------------------------------+                         +-- FB 3 A -- twisted pair --> buck at Node B (dash + strip)
                         |                                                                       +-- FE 1 A -- twisted pair --> buck at Node E (knock)
                         +-- 2.2k + 1N4148 + PC817 LED                                           +-- FF 1 A -- twisted pair --> buck at Node F (GPS)
                                                                                                 +-- ignition sense (opto) -> Node A GPIO 47
                                                                                                 +-- CD4060B reset (key on = cleared)
Battery +12 V (permanent) -- F3 3 A -- TVS2 -- twisted pair --> buck at Node C (own supply, always on)
Ground: every wire pair's return, battery negative and the engine/transmission cable land on ONE star point (see Grounding).
```

If Nodes E and F share one box (still undecided, [hardware_layouts.md](hardware_layouts.md)), they share one branch (2 A) and one buck.

## Branches

| Branch | Fuse (proposed) | Local buck | Notes |
|---|---|---|---|
| Node A (engine) | FA 2 A | 5 V, 2 A or more | Wi-Fi sessions peak near 1 W; the I2C expander and ignition sense stay on this board |
| Node B (dash, shift-light strip) | FB 3 A | 5 V, 3 A or more | The 28-LED strip is fed from this buck ([node_b_ui.md](node_b_ui.md)); FB also protects the strip, so the old 2 A strip fuse F4 is dropped. The 10 A buck James has fits here |
| Node E (knock) | FE 1 A | 5 V, 1 A or more | |
| Node F (GPS) | FF 1 A | 5 V, 1 A or more | Held rail, so time and position are there whenever logging is ([node_f_gps.md](node_f_gps.md)) |
| Node C (security) | F3 3 A | 5 V, 3 A or more | Permanent feed; the modem pulls current peaks. Entry point into the LILYGO board still open (C14 in [node_c.md](node_c.md)) |

The branch fuses are sized for the wire and the node, not for the sum: F1 and F2 (5 A) cover the whole board, and the real total is far below that. All fuses are proposals, to be trimmed once real currents are measured.

**Wire:** one twisted pair per branch, 1 mm2 (18 AWG) for runs up to about 5 m (0.75 mm2 only under 2 m). Run each node's CAN pair in the same bundle as its 12 V pair so the loop between them stays small.

**At each node:** an automotive buck that takes 12 V (up to 24 V) and survives at least 40 V transients, 100 nF plus 47-100 uF 50 V on its input, 220 uF 16 V on its 5 V output (the 2200 uF 16 V parts James has are 5 V side only). A node's 5 V and ground never go to another box.

## Grounding

- **Star ground, no exceptions.** One star point, near the supply board. Battery negative, every branch's return wire, and the cable from the engine all land there. No node, box, bracket or screw is bonded to the chassis, and the chassis is never a return path.
- **Engine and transmission are deliberate ground points.** Large straps join the engine to the transmission, and one 2 AWG cable runs from the transmission to the star point (James 2026-12-22). Senders that ground through their body (oil and fuel pressure, oil temperature, fuel level) therefore return to the star point through that cable.
- **Expect a shift while cranking.** The starter's return current also flows through the engine and that cable, so the engine block sits a few tens to a couple of hundred millivolts above the star point for a moment (an estimate, not measured). Readings from body-grounded senders can jump while cranking. Check on the car; the senders' ground reference matters most for the low-resistance ones ([architecture.md](architecture.md#slow-resistive-senders-oil-temperature-fuel-level)).
- **CAN needs a common reference:** each node's ground return is that reference, which is why the CAN pair rides with the 12 V pair. Keep each node's box insulated from the chassis so there is no second ground path.
- **Reverse-polarity and fuse rules** below still apply to every branch.

## Thermocouple probes and wiring

Both EGT and CHT use **ungrounded (insulated-junction) Type-K probes**. The engine is a ground point, so a probe whose tip is bonded to its washer or sheath pulls a MAX31855K input to ground; the chip then reports a short to GND, or reads wrongly. Sharing the same star ground does not fix that: the chip checks its input voltage, and Analog Devices says its thermocouple chips are not intended for a grounded tip and gives no accuracy guarantee (their note is for the MAX31856, the MAX31855 datasheet does not discuss it; not bench-tested here).

- **CHT:** an ungrounded spark plug gasket (washer) probe under each plug, still read at the same place. Check the plug size first (14 mm is typical; confirm for the 914 engine).
- **EGT:** a sheathed ungrounded probe in the exhaust, not a grounded or exposed-junction one.
- **Check before fitting:** with a meter, there must be no connection between either lead and the washer or sheath. Many listings do not say which kind they sell, so ask the seller.
- **Wiring:** Type-K extension wire (shielded twisted pair) all the way to the MAX31855K, no copper joints; shield tied to the chip's ground at the chip end only, never at the probe or the engine; ferrites on the leads and 10 nF across T+/T- at the chip ([architecture.md](architecture.md#electrical-notes)); keep the leads away from the coil and HT wires.

## Protection

- **Reverse polarity:** the three Schottky diodes D1 to D3 do it. D1 sits in the ignition path, D2 in the held (battery) path, D3 feeds the relay coil. A reversed battery or ignition lead is blocked and blows its fuse at worst. D1 also stops the held rail feeding back into the ignition line (coil and Ignitor stay unpowered with the key off). Node C's feed has no diode of its own, so TVS2 and F3 protect it; a reversed lead there blows F3 (to review when the board is drawn).
- **Surge (alternator load dump):** TVS1 on the common 12 V rail, TVS2 on Node C's feed. Unidirectional, 24 V standoff. Proposed part: SM8S24A (clamps near 39 V at full surge). **Check first:** each node's buck must have a maximum input voltage above the clamp (the 40 V transient figure above covers this; confirm in the chosen buck's datasheet). If it is a 32 V part, use a 22 V TVS (SM8S22A, clamps near 36 V) or add an input pre-filter.
- **Fuses:** F1 5 A (ignition path), F2 5 A (permanent path), F3 3 A (Node C), FA 2 A, FB 3 A, FE 1 A, FF 1 A (the branches). Blade or inline holders, as close to the source as the wiring allows.
- **Capacitors:** 5 V side only for the 2200 uF 16 V parts (a load dump would destroy them on 12 V). 100 nF beside every chip.

## Part ratings (proposed)

| Ref | Part | Rating |
|---|---|---|
| D1, D2, D3 | Schottky power diode, e.g. SB560 | 5 A, 60 V (matches the 5 A fuses) |
| TVS1, TVS2 | SM8S24A, unidirectional | 24 V standoff; see check above |
| F1, F2, F3, FA, FB, FE, FF | fuse and holder | 5 A, 5 A, 3 A, 2 A, 3 A, 1 A, 1 A |
| Flyback | 1N4007, across the hold relay coil | 1 A, 1000 V |
| Bucks (A, B, C, E, F) | 12/24 V to 5 V automotive converter | 1-3 A as in the branch table, 40 V input transients; the 10 A one James has fits Node B |
| Hold relay | small 12 V automotive relay | contact 10 A or more |

## Bring-up order (when parts arrive)

1. Board self-test passed on Node A first (hardware gate in CLAUDE.md).
2. Build the board with **no nodes plugged in**. Feed 12 V from a bench supply with a current limit.
3. Check with a meter: ignition lead on gives 12 V on 12V-T and on each branch output; ignition off drops it at once (hold off); reversed supply draws no current; a branch fuse blows if its pair is shorted.
4. Check each node's buck alone on the bench: 5 V out with no node attached.
5. Plug in Node A, set up the hold via the MCP23008, and check the rail stays up after key-off and the CD4060B releases it near 75 minutes (trim on the bench, never under 65).
6. Only then connect Nodes B, E, F and C, one at a time.

## Open

- Converter model (and its maximum input voltage), final TVS part.
- Real currents per node, to trim the branch fuses.
- Node placement (all in different places is assumed), and whether E and F share a box.
- Node C reverse-polarity diode, and where 5 V enters the LILYGO board.
- Starter-current shift of the engine ground during cranking: measure on the car.
