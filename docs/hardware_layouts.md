# Board layouts and parts list

Draft perfboard layouts for every board, drawn 2026-12-19 from `main` at 2995b25. **Nothing here has been built or bench-tested.** If a layout disagrees with `pins.h`, [architecture.md](architecture.md), [node_c.md](node_c.md), [node_f_gps.md](node_f_gps.md) or [wifi_service.md](wifi_service.md), those win.

## Files

| File | What it is |
|---|---|
| [914_Board_Plan.pdf](hardware/914_Board_Plan.pdf) | Overview, all layouts, shopping list |
| [914_Board_Templates.pdf](hardware/914_Board_Templates.pdf) | Every board at actual size. Print on Letter at 100% and check the 100 mm ruler |
| [Engine_Node_Layout.pdf](hardware/Engine_Node_Layout.pdf) | Node A layout, template and full wiring list |
| [parts_have_need.md](parts_have_need.md) | Shopping list marked with what's already bought |

The engine node drawing replaces `images/engine-node-board-layout.png` for part placement. That picture is cut off on the right.

## Boards

| Board | Perfboard | Picture |
|---|---|---|
| Engine (Node A) | 15 x 9 cm | [view](hardware/engine-node.png) |
| Supply | 12 x 8 cm | [view](hardware/supply-board.png) |
| Dash adapter (Node B) | 7 x 5 cm | [view](hardware/dash-adapter.png) |
| Security (Node C) | 15 x 9 cm | [view](hardware/security-board.png) |
| Knock + GPS (Nodes E and F on one ESP32-S3) | 12 x 8 cm | [view](hardware/knock-gps-board.png) |
| GPS alone (Node F), only if not combined | 9 x 7 cm | [view](hardware/gps-board-separate.png) |

## Under consideration: one board for knock and GPS

**Not decided.** The design still has Node E and Node F as separate boards, and no combined firmware exists.

- **Pins:** no clash. Knock uses 11-16 and 21, GPS uses 17 and 18, CAN uses 4 and 5 on both.
- **Gain:** one less ESP32, CAN module, perfboard and enclosure.
- **Cost:** if the board fails or is unplugged, MPH, the clock, SD log timestamps and the garage Wi-Fi speed check go with it.
- **GPS position being considered:** the compartment behind the driver, on the crossbar. The bar is steel, so the BN-220 must sit on top of it or under glass, plastic or fiberglass. Compare the satellite count with the engine off and running before drilling.

## Still open

- Supply board: converter model, TVS, power diodes and fuse ratings. 5 A is only a suggestion.
- 6N137 input resistor for the coil signal. Leave the RPM and spark inputs unwired until it is chosen.
- Sensor filter capacitor values and the exact Schmitt trigger part.
- Where 5 V enters the Waveshare board in the car, and the LILYGO.
- ESP32-S3 row spacing: drawn at 25.4 mm, estimated from a photo. Measure the real board.
- Shopping list correction: also buy a 47k resistor, for the security board's 12 V monitor divider (~47k/10k).
- Module outlines are typical sizes, not measurements.

The bulk capacitors marked "optional" are suggestions and aren't in the design documents.
