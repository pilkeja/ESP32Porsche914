# Board Layouts

The plan splits the electronics into a handful of perfboards, so each job has its own small board. These are first drafts. Nothing has been built from them yet.

Drawings of where the parts go are made only when needed, such as just before soldering a board. They go out of date quickly, so they aren't kept in the repo.

## How many boards?

Four, if knock and GPS share one board. Five if GPS gets its own. That choice is still open. The car's power supply is not a board any more (see below).

| Board | Size | What it does |
|---|---|---|
| Engine | 15 x 9 cm | Reads the engine sensors and records to the SD card |
| Dash adapter | 7 x 5 cm | Connects the round screen to the other boards and the shift light |
| Security | 15 x 9 cm | Holds the LILYGO board and drives the kill relay |
| Knock + GPS | 12 x 8 cm | Listens for knock and reads the GPS |

## How the car's power works (no board)

The engine, knock and GPS boxes sit inside the cabin on the firewall, so the wires between them are short. The dash is under the dash, about four feet of cable from the 5 V converter, which is fine for a pair of ordinary wires. The long wires are the sensor wires, which go through the firewall to the boards. Because everything is close together, one converter makes the 5 V for the boards and short wires carry it. The power comes from the existing always-on fuse (7.5 A). Right after the fuse sit two cheap protection parts: a diode that blows the fuse if the supply is ever connected backwards, and a surge clamp for spikes from the alternator.

From there the power splits. One path goes to a small step-down converter that feeds only the security box. It's on whenever the battery terminal is connected. The security box also has its own lithium battery, which keeps it running while the starter cranks and while the terminal is off (not yet tested). Summer heat in a parked car is hard on lithium cells, so the cell's temperature rating needs checking before it goes in. The other path comes from your latched relay, so the engine, knock, GPS and dash boxes and the shift lights are on whenever the latch is on, even with the ignition off (that is how a garage Wi-Fi session works). They go dark when you unlatch, so they draw nothing while parked. Before the latch is released the engine box has time to close its log file. A "stabilizer" module holds a steady 12 V even when the battery sags while cranking, and it feeds one 10 A 5 V converter that powers all of those boards. Each board and the shift light strip gets its own 5 V wire. If that one converter ever fails, all of those boards go dark together (the analog gauges are the backup).

All the ground wires go back to a single "star" ground bar. Nothing is grounded to the body of the car, but the engine and gearbox are deliberately tied to the star point with a heavy cable. The details are in the [supply notes](https://github.com/pilkeja/esp32porsche914/blob/main/docs/supply_board.md); the [design notes](https://github.com/pilkeja/esp32porsche914/blob/main/docs/hardware_layouts.md) list what's open.

Temperature probes (cylinder head and exhaust) must be the **insulated** kind, where the tip isn't electrically joined to the metal around it. A probe bonded to the engine would confuse the temperature chip, which then reports a short circuit.

The [parts checklist](https://github.com/pilkeja/esp32porsche914/blob/main/docs/parts_have_need.md) shows which parts are already bought and what's still to buy.
