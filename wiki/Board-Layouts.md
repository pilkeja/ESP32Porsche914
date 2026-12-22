# Board Layouts

The plan splits the electronics into a handful of perfboards, so each job has its own small board. These are first drafts. Nothing has been built from them yet.

Drawings of where the parts go are made only when needed, such as just before soldering a board. They go out of date quickly, so they aren't kept in the repo.

## How many boards?

Five, if knock and GPS share one board. Six if GPS gets its own. That choice is still open.

| Board | Size | What it does |
|---|---|---|
| Engine | 15 x 9 cm | Reads the engine sensors and records to the SD card |
| Supply | 12 x 8 cm | Protects the car's 12 V, sends it down its own fused wire to each box, and keeps the power on briefly after key-off so the log is saved |
| Dash adapter | 7 x 5 cm | Connects the round screen to the other boards and the shift light |
| Security | 15 x 9 cm | Holds the LILYGO board and drives the kill relay |
| Knock + GPS | 12 x 8 cm | Listens for knock and reads the GPS |

The boxes are spread around the car, so the supply board doesn't send 5 V along long wires (it would sag and pick up engine noise). Instead each box gets its own fused 12 V pair and has a small converter right beside it that makes the 5 V it needs. The power for the security box is always on, so it can still answer texts when the car is parked; the others follow the key and the short key-off hold. All the wires go back to a single "star" ground point. Nothing is grounded to the body of the car, but the engine and gearbox are deliberately tied to the star point with a heavy cable. The supply board's protection and fuse plan is written up in the [supply board notes](https://github.com/pilkeja/esp32porsche914/blob/main/docs/supply_board.md): diodes against reversed wires, a surge clamp for the alternator, and a fuse on each feed. It is a draft until the converter's datasheet is checked. The [design notes](https://github.com/pilkeja/esp32porsche914/blob/main/docs/hardware_layouts.md) list what's open.

Temperature probes (cylinder head and exhaust) must be the **insulated** kind, where the tip isn't electrically joined to the metal around it. A probe bonded to the engine would confuse the temperature chip, which then reports a short circuit.

The [parts checklist](https://github.com/pilkeja/esp32porsche914/blob/main/docs/parts_have_need.md) shows which parts are already bought and what's still to buy.
