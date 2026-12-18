# P914 Telemetry

**Modern gauges, a data logger and an anti-theft immobilizer for a 1972 Porsche 914, built from small ESP32-S3 computers that talk over a CAN bus.**

[![CI](https://github.com/pilkeja/ESP32Porsche914/actions/workflows/ci.yml/badge.svg)](https://github.com/pilkeja/ESP32Porsche914/actions/workflows/ci.yml)
[![Code: MIT](https://img.shields.io/badge/code-MIT-blue.svg)](LICENSE)
[![Docs: CC BY 4.0](https://img.shields.io/badge/docs-CC%20BY%204.0-lightgrey.svg)](LICENSE-DOCS.md)
![Status: work in progress](https://img.shields.io/badge/status-work%20in%20progress-orange.svg)
![Platform: ESP32-S3](https://img.shields.io/badge/platform-ESP32--S3-informational.svg)

![The dash gauges: RPM on the outside ring and MPH inside, tap to swap](docs/images/dash-gauges-hero.jpg)

A handful of small computers ("nodes") sit around the car. Each one reads the sensors near it and shares what it measures over one two-wire CAN bus, the same kind of network modern cars use. If one node dies the others carry on, and **nothing received over CAN can ever cut ignition or fuel**. The car keeps its original gauges and wiring and drives as normal if every node is switched off.

> **Hobby project, not affiliated with Porsche.** "Porsche" and the crest belong to Dr. Ing. h.c. F. Porsche AG. This is experimental firmware for one person's car, shared in case it helps or inspires you. It comes with no warranty (see [LICENSE](LICENSE)). Don't rely on it for anything safety-critical.

## The nodes

| Node | Job | Hardware | Status |
|---|---|---|---|
| **A: Engine bay** | RPM, oil and fuel pressure, MAP, throttle, air/fuel, battery, cylinder head and exhaust temperatures, oil temperature, fuel level, SD card black box, garage Wi-Fi | ESP32-S3 DevKitC-1 N16R8 | Built and tested in the simulator |
| **B: Dash** | Round touch display with gauges, shift-light LEDs and alerts | Waveshare ESP32-S3-Touch-LCD-2.8C | Screens run on the real board; polish in progress |
| **C: Security** | Remote immobilizer and texting (stops a *restart*, never a moving car) | LILYGO T-SIM7080G | Immobilizer logic built; modem and texting next |
| **E: Knock monitor** | Listens for engine knock with two sensors | ESP32-S3 DevKitC-1 + TPIC8101 | Built; real-board tuning next |
| **F: GPS** | MPH, position and clock from a BN-220 GPS | ESP32-S3 DevKitC-1 | Planned |
| **D: Chassis** | Suspension travel | ESP32-S3 | Future |

The full plan, by milestone, is on the [Roadmap](https://github.com/pilkeja/ESP32Porsche914/wiki/Roadmap).

## How it fits together

```mermaid
flowchart LR
    subgraph Engine bay
      A["Node A<br/>engine sensors<br/>+ SD black box"]
      E["Node E<br/>knock"]
    end
    subgraph Cabin
      B["Node B<br/>dash display"]
      C["Node C<br/>security / immobilizer"]
      F["Node F<br/>GPS"]
    end
    A --- BUS{{"CAN bus 500 kbit/s"}}
    E --- BUS
    B --- BUS
    C --- BUS
    F --- BUS
    S["Sensors<br/>RPM, pressures, temps"] --> A
    K["Knock sensors"] --> E
    GPS["BN-220 GPS"] --> F
    C -. "relay: blocks a restart" .-> CAR(("Car"))
    A -. "garage Wi-Fi<br/>logs and signed updates" .-> PH["Phone / PC"]
```

Every CAN message has exactly one sender and carries a status byte, so the dash can tell "sensor fault" from "node lost" from "sensor not fitted yet". Sensors never touch the bus directly: they write into a shared store and one table packs the frames. The design is in [docs/architecture.md](docs/architecture.md) and the message list in [docs/can_map.md](docs/can_map.md) (with a matching [DBC file](docs/p914.dbc) for tools like SavvyCAN).

## The graphics

**Engine node board layout.** How Node A is laid out on one piece of perfboard, with the quiet thermocouples on one edge and the noisy ignition input in the opposite corner.

![Engine node board layout and solder order](docs/images/engine-node-board-layout.png)

**Dash screens.** All fifteen dash screens, drawn by the project's own firmware code on every pull request (so they are always current). Top row from the left: start-up, waiting for data, home with RPM, home with MPH, critical sensors.

![All Node B dash screens](docs/images/dash-screens.png)

More gauge design sketches are in [docs/graphics](docs/graphics) and the rendered screens in [docs/screens](docs/screens).

## Try it without a car

You don't need any hardware to look around. The firmware runs in the [Wokwi](https://wokwi.com/) simulator, and the logic has PC unit tests.

1. Install [VS Code](https://code.visualstudio.com/), the **PlatformIO IDE** and **Wokwi** extensions.
2. Clone this repo and open the folder in VS Code.
3. Pick the env at the bottom bar (for example `node_a`) and press the **✓** (Build) button. The first build downloads the tools and takes a few minutes.
4. Press **F1** and run **Wokwi: Start Simulator**.

Step-by-step pages with the output to expect: [Testing in Wokwi](https://github.com/pilkeja/ESP32Porsche914/wiki/Testing-in-Wokwi) and [Building and Flashing](https://github.com/pilkeja/ESP32Porsche914/wiki/Building-and-Flashing).

On the command line: `pio run -e node_a` builds the engine node and `pio test -e native` runs the unit tests on your PC (needs a C++ compiler). CI does both on every pull request.

**Hardware rule:** no board goes into the car until it has passed its own self-test (a bring-up program flashed first on every new board, plus a quick check at every boot). Until then work stays in the simulator and the unit tests.

## Repository map

| Folder | What's in it |
|---|---|
| `src/node_a`, `node_b`, `node_c`, `node_e` | Firmware for each node |
| `lib/` | Shared libraries (CAN messages, self-test, dash logic and UI, knock, GPS, immobilizer rules...), most with PC unit tests |
| `test/` | Unit tests that run on a PC |
| `wokwi/` | Simulator wiring for each node |
| `docs/` | The design, the source of truth |
| `wiki/` | Friendly guides, published to the [GitHub Wiki](https://github.com/pilkeja/ESP32Porsche914/wiki) |

## Want to help?

Collaborators are very welcome: firmware, testing, wiring, docs, or fellow 914 owners with ideas. Start with [CONTRIBUTING.md](CONTRIBUTING.md) and the [good first issues](https://github.com/pilkeja/ESP32Porsche914/labels/good%20first%20issue). New to git? The wiki's How We Work page explains the pull request routine.

## Security

The immobilizer's secrets (passphrase, button code, phone numbers) are typed into the board over USB and never stored in this repository. To report a weakness privately, see [SECURITY.md](SECURITY.md).

## License

Code: [MIT](LICENSE). Documentation, wiki and graphics: [CC BY 4.0](LICENSE-DOCS.md). Bundled third-party pieces are listed in [THIRD_PARTY.md](THIRD_PARTY.md).
