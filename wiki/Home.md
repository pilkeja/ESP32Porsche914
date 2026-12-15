# P914 Telemetry

Welcome! This project adds modern gauges, data logging and a few safety features to a 1972 Porsche 914 (2.34 L Type 4 flat-four with a PerTronix Ignitor), without touching how the car starts and runs.

A handful of small ESP32 computers ("nodes") sit around the car. Each one reads the sensors near it and shares what it measures over a single CAN bus, the same kind of two-wire network modern cars use. If one node dies, the others carry on; you just lose that node's readings.

## Where things stand

- **Done:** the CAN network code and shared message format, the board self-test every real board has to pass before it goes near the car, engine RPM, the analog sensors (oil and fuel pressure, MAP, throttle, air/fuel ratio, battery) and the cylinder head and exhaust temperatures. All tested in the Wokwi simulator.
- **In progress:** the SD card black box that records everything on the bus ([[SD Card Logging|SD-Card-Logging]]), plus fuel level and oil temperature.
- **Next:** the dash display.

The full plan is on the [[Roadmap]].

## Find your way around

| Page | What it covers |
|---|---|
| [[Architecture]] | The four nodes, what each one does, and how data flows |
| [[CAN Map\|CAN-Map]] | Which messages go on the bus, how often, and what is in them |
| [[Pin Map\|Pin-Map]] | Which ESP32 pin is wired to what on Node A |
| [[Sensors]] | Every sensor, which node reads it, and its status |
| [[SD Card Logging\|SD-Card-Logging]] | The black box: what Node A records on the SD card and how to read it |
| [[Dash Display\|Dash-Display]] | What the round dash screen shows, the shift light and the alerts |
| [[Knock Sensing\|Knock-Sensing]] | How Node E listens for knock and what you'll see |
| [[Testing in Wokwi\|Testing-in-Wokwi]] | Step by step: try a change in the simulator on Windows |
| [[Roadmap]] | What is built, what is next, and the milestones |
| [[How We Work\|How-We-Work]] | Pull requests, labels, milestones and keeping this wiki current |

## Safety first

- Nothing the car receives over CAN can ever cut ignition or fuel.
- The remote immobilizer only stops a restart, or acts when the car is already parked with the engine off. It never stops a moving car.
- No firmware runs on a real board until that board has passed its self-test.

The detailed design lives in the repository under `docs/` and is the source of truth if this wiki and the docs ever disagree.
