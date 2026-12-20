# Board Layouts

The plan splits the electronics into a handful of perfboards, so each job has its own small board. These are first drafts. Nothing has been built from them yet.

Drawings of where the parts go are made only when needed, such as just before soldering a board. They go out of date quickly, so they aren't kept in the repo.

## How many boards?

Five, if knock and GPS share one board. Six if GPS gets its own. That choice is still open.

| Board | Size | What it does |
|---|---|---|
| Engine | 15 x 9 cm | Reads the engine sensors and records to the SD card |
| Supply | 12 x 8 cm | Turns the car's 12 V into 5 V, and keeps the power on briefly after key-off so the log is saved |
| Dash adapter | 7 x 5 cm | Connects the round screen to the other boards and the shift light |
| Security | 15 x 9 cm | Holds the LILYGO board and drives the kill relay |
| Knock + GPS | 12 x 8 cm | Listens for knock and reads the GPS |

The supply board's protection and fuse plan is written up in the [supply board notes](https://github.com/pilkeja/esp32porsche914/blob/main/docs/supply_board.md): diodes against reversed wires, a surge clamp for the alternator, and a fuse on each feed. It is a draft until the converter's datasheet is checked. A few parts, such as the power converter, still have to be chosen. The [design notes](https://github.com/pilkeja/esp32porsche914/blob/main/docs/hardware_layouts.md) list what's open.

The [parts checklist](https://github.com/pilkeja/esp32porsche914/blob/main/docs/parts_have_need.md) shows which parts are already bought and what's still to buy.
