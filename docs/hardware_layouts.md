# Board layouts and parts list

Draft perfboard layouts for every board, drawn 2026-12-19 from `main` at 2995b25. **None of the boards in the table below has been built or bench-tested.** If a layout disagrees with `pins.h`, [architecture.md](architecture.md), [node_c.md](node_c.md), [node_f_gps.md](node_f_gps.md) or [wifi_service.md](wifi_service.md), those win.

## Layout drawings are throw-away

PDF and PNG layout drawings go out of date quickly and are expensive to make, so none are kept in the repo. James asks for a detailed solder layout only when he is about to build a board, and it is treated as a one-off reference, not a source of truth. One exception, at his request (2026-12-26): the shift light driver board, which is built, is pictured in the README ([shift-light-driver-board.png](graphics/shift-light-driver-board.png)). The earlier drawings (PR 55) are still in git history if you need to look at them.

The sources of truth are `pins.h`, the node docs, and [parts_have_need.md](parts_have_need.md) (shopping list marked with what's already bought).

## Boards

| Board | Perfboard |
|---|---|
| Engine (Node A) | 15 x 9 cm |
| Dash adapter (Node B) | 7 x 5 cm |
| Security (Node C) | 15 x 9 cm |
| Knock + GPS (Nodes E and F on one ESP32-S3) | 12 x 8 cm |
| GPS alone (Node F), only if not combined | 9 x 7 cm |

## Under consideration: one board for knock and GPS

**Not decided.** The design still has Node E and Node F as separate boards, and no combined firmware exists.

- **Pins:** no clash. Knock uses 11-16 and 21, GPS uses 17 and 18, CAN uses 4 and 5 on both.
- **Gain:** one less ESP32, CAN module, perfboard and enclosure.
- **Cost:** if the board fails or is unplugged, MPH, the clock, SD log timestamps and the garage Wi-Fi speed check go with it.
- **GPS position:** inside the cabin (James, 2026-12-26), face up under glass, plastic or fibreglass, away from the coil and HT leads. The earlier idea, the compartment behind the driver on the steel crossbar, still works only if the BN-220 sits on top of the bar. Compare the satellite count with the engine off and running before drilling.

## Still open

- Supply: no perfboard any more (2026-12-22). A fused feed from the latched relay, an INA226 volt and amp monitor, a buck-boost stabilizer, one 5 V converter and a ground bar are wired together in a box; see [supply_board.md](supply_board.md). Node C and the dash share one always-on step-down (2026-12-25). Open there: its model, reverse-polarity cover for the latched feed.
- 6N137 input resistor for the coil signal. Leave the RPM and spark inputs unwired until it is chosen.
- Sensor filter capacitor values and the exact Schmitt trigger part.
- Where 5 V enters the Waveshare board in the car, and the LILYGO.
- ESP32-S3 row spacing: drawn at 25.4 mm, estimated from a photo. Measure the real board.
- Shopping list correction: also buy a 47k resistor, for the security board's 12 V monitor divider (~47k/10k).
- Module outlines are typical sizes, not measurements.

The bulk capacitors marked "optional" are suggestions and aren't in the design documents.
