# Board layouts and parts list

Draft perfboard layouts for every board, drawn 2026-12-19 from `main` at 2995b25. **Nothing here has been built or bench-tested.** If a layout disagrees with `pins.h`, [architecture.md](architecture.md), [node_c.md](node_c.md), [node_f_gps.md](node_f_gps.md) or [wifi_service.md](wifi_service.md), those win.

## Layout drawings are throw-away

PDF and PNG layout drawings go out of date quickly and are expensive to make, so none are kept in the repo. James asks for a detailed solder layout only when he is about to build a board, and it is treated as a one-off reference, not a source of truth. The earlier drawings (PR 55) are still in git history if you need to look at them.

The sources of truth are `pins.h`, the node docs, and [parts_have_need.md](parts_have_need.md) (shopping list marked with what's already bought).

## Boards

| Board | Perfboard |
|---|---|
| Engine (Node A) | 15 x 9 cm |
| Supply | 12 x 8 cm |
| Dash adapter (Node B) | 7 x 5 cm |
| Security (Node C) | 15 x 9 cm |
| Knock + GPS (Nodes E and F on one ESP32-S3) | 12 x 8 cm |
| GPS alone (Node F), only if not combined | 9 x 7 cm |

## Under consideration: one board for knock and GPS

**Not decided.** The design still has Node E and Node F as separate boards, and no combined firmware exists.

- **Pins:** no clash. Knock uses 11-16 and 21, GPS uses 17 and 18, CAN uses 4 and 5 on both.
- **Gain:** one less ESP32, CAN module, perfboard and enclosure.
- **Cost:** if the board fails or is unplugged, MPH, the clock, SD log timestamps and the garage Wi-Fi speed check go with it.
- **GPS position being considered:** the compartment behind the driver, on the crossbar. The bar is steel, so the BN-220 must sit on top of it or under glass, plastic or fiberglass. Compare the satellite count with the engine off and running before drilling.

## Still open

- Supply board: buck converter model (one per node) and its maximum input voltage, final TVS part. Ratings and the per-node fuse list are proposed in [supply_board.md](supply_board.md). The board now only distributes protected 12 V, so the 12 x 8 cm size and the terminal count (one pair per node) are to be re-checked.
- 6N137 input resistor for the coil signal. Leave the RPM and spark inputs unwired until it is chosen.
- Sensor filter capacitor values and the exact Schmitt trigger part.
- Where 5 V enters the Waveshare board in the car, and the LILYGO.
- ESP32-S3 row spacing: drawn at 25.4 mm, estimated from a photo. Measure the real board.
- Shopping list correction: also buy a 47k resistor, for the security board's 12 V monitor divider (~47k/10k).
- Module outlines are typical sizes, not measurements.

The bulk capacitors marked "optional" are suggestions and aren't in the design documents.
