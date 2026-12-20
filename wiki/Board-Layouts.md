# Board Layouts

These drawings show where the parts go on each circuit board, so you can lay out the real hardware before soldering. They're first drafts. Nothing has been built from them yet.

![All the boards](https://raw.githubusercontent.com/pilkeja/esp32porsche914/main/docs/hardware/overview.png)

## How many boards?

Five, if knock and GPS share one board. Six if GPS gets its own. That choice is still open.

| Board | Size | What it does |
|---|---|---|
| [Engine](https://github.com/pilkeja/esp32porsche914/blob/main/docs/hardware/engine-node.png) | 15 x 9 cm | Reads the engine sensors and records to the SD card |
| [Supply](https://github.com/pilkeja/esp32porsche914/blob/main/docs/hardware/supply-board.png) | 12 x 8 cm | Turns the car's 12 V into 5 V, and keeps the power on briefly after key-off so the log is saved |
| [Dash adapter](https://github.com/pilkeja/esp32porsche914/blob/main/docs/hardware/dash-adapter.png) | 7 x 5 cm | Connects the round screen to the other boards and the shift light |
| [Security](https://github.com/pilkeja/esp32porsche914/blob/main/docs/hardware/security-board.png) | 15 x 9 cm | Holds the LILYGO board and drives the kill relay |
| [Knock + GPS](https://github.com/pilkeja/esp32porsche914/blob/main/docs/hardware/knock-gps-board.png) | 12 x 8 cm | Listens for knock and reads the GPS |

## Print and check

1. Print the [actual-size templates](https://github.com/pilkeja/esp32porsche914/blob/main/docs/hardware/914_Board_Templates.pdf) on Letter paper at 100%, not "Fit".
2. Measure the ruler on the page. It must be exactly 100 mm.
3. Set your real parts on the paper. Modules vary by seller, so check that everything fits.

The [board plan](https://github.com/pilkeja/esp32porsche914/blob/main/docs/hardware/914_Board_Plan.pdf) includes the shopping list. A few parts, such as the power converter, still have to be chosen. The [design notes](https://github.com/pilkeja/esp32porsche914/blob/main/docs/hardware_layouts.md) list what's open.

The [parts checklist](https://github.com/pilkeja/esp32porsche914/blob/main/docs/parts_have_need.md) shows which parts are already bought and what's still to buy.
