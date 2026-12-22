# Parts: have and still to buy

The shopping list from the board layout plan (knock and GPS combined, see [hardware_layouts.md](hardware_layouts.md)), checked against order emails on 2026-12-20. "Have" means ordered or on hand, not tested. Nothing here has passed the hardware gate in CLAUDE.md.

## Main boards

| Part | Need | Have | Still to buy |
|---|---|---|---|
| ESP32-S3 DevKitC-1 N16R8 | 2 | 2 (one ordered Dec 2026, one already on hand) | Check both are N16R8 |
| Waveshare ESP32-S3-Touch-LCD-2.8C | 1 | 1 | - |
| LILYGO T-SIM7080G | 1 | 1 (on order, due by Dec 26) | - |
| CAN module, SN65HVD230 (VP230) | 4 | 7 | - (3 spare) |
| MAX31855K thermocouple module | 3 | 2 | 1 |
| ADS1115 module | 1 | 4 | - (3 spare) |
| microSD socket, bare 3.3 V type | 1 | 0 (5 modules bought, but the 5 V type) | 1 |
| BN-220 GPS | 1 | 1 | - |
| 12/24 V to 5 V automotive converter, one per node (A, B, C, E, F) | 5 | 1 (10 A buck) | 4, model to choose (3 A is enough for most nodes, 3 A or more for B and C). The 10 A one can go at Node B or stay a spare. One less if E and F share a box |

## Chips and switching parts

| Part | Need | Have | Still to buy |
|---|---|---|---|
| SN74AHCT125N | 1 | 5 | - (4 spare) |
| PC817 optocoupler | 4 | modules on hand | Check they are the 3-5 V type |
| MCP23008, DIP | 1 | 0 | 1 |
| 6N137 optocoupler | 2 | 0 | 2 |
| Schmitt trigger chip | 2 | 0 | 2, part to choose |
| TPIC8101 + SOIC-20 adapter | 1 | 0 | 1 |
| 74HCT245, DIP | 1 | 0 | 1 |
| CD4060B | 1 | 0 | 1 |
| Logic-level N-MOSFET | 2 | 0 | 2 |
| Small NPN transistor | 1 | 0 | 1 |
| Small 12 V relay (hold) | 1 | 0 | 1 |
| 30/40 A changeover relay + socket | 1 | 0 | 1 |

## Protection, small parts and building parts

| Part | Need | Have | Still to buy |
|---|---|---|---|
| 100 nF ceramic capacitors | about 15 | 50 | - |
| 10 nF ceramic capacitors | 3 | 0 | 3 |
| 220 uF 16 V capacitor | 5 | 0 (have 2200 uF only) | 5, one per converter output |
| 47-100 uF 50 V electrolytic capacitor | 6 | 0 (have 16 V and 25 V parts only) | 6: one on each converter input, one on the supply board's 12 V rail. 50 V because they sit on the 12 V side |
| TVS surge clamp | 2 | 0 | 2, SM8S24A proposed (check the converter's max input first) |
| Power diode | 3 | 0 | 3, Schottky 5 A 60 V (SB560) proposed |
| Flyback diode | 2 | 0 | 2, 1N4007 |
| 1N4148 diode | 4 | 0 | 4 |
| Schottky clamp diode | 8 | 0 | 8 |
| Inline fuse + holder | 7 | 0 | 7: 5 A x2, 3 A x2, 2 A, 1 A x2 (see supply_board.md). Fuse list is proposed, to be trimmed once real currents are measured |
| 1 mm2 (18 AWG) wire, red and black | about 5 m per node | 0 | enough for one twisted 12 V pair per node, run back to the star ground |
| 22-pin female header strip | 4 | 0 | 4 |
| Screw terminal positions, 5.08 mm | 73 | 0 | 73 |
| Enclosure | 5 | 0 | 5 |
| Resistor assortment (plus a 47k), DIP sockets, wire, M3 standoffs | as listed | 0 | all |

## Sensors and off-board parts

| Part | Need | Have | Still to buy |
|---|---|---|---|
| WS2812B LED strip, 60 per metre | 28 LEDs | 1 m (60 LEDs) | - |
| Oil pressure, fuel pressure, MAP, TPS, oil temp, fuel level senders | 1 each | 0 | all |
| Wideband controller, 0-5 V output | 1 | 0 | 1 |
| Type-K probe, **ungrounded (insulated) junction**: spark plug gasket probe for CHT, sheathed probe for EGT | 3 | 0 | 3. Check with a meter before fitting: no connection between either lead and the washer or sheath. See supply_board.md "Thermocouple probes and wiring" |
| Type-K extension wire, shielded twisted pair | a few metres per probe | 0 | enough to reach each MAX31855K without a copper joint |
| Bosch knock sensor | 2 | 0 | 2 |
| Hidden push button | 1 | 0 | 1 |
| LTE and GPS antennas for the LILYGO | 1 each | 0 | both |
| SIM with texting on LTE-M | 1 | 0 | 1 |

## Bought but not on the list

- INA226 current and voltage monitor (1)
- 2-channel 3.3 V relay module (1)
- 16 V 2200 uF capacitors (10)
- Dupont jumper wires, 10 cm female-male
- 18650 battery insulation gaskets
- "Industrial Grade 2500V ..." module x2. The name is cut off in the order email; it may be the isolated CAN modules.
- One multi-item order whose emails show no item names.
