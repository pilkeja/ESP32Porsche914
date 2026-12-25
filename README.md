# P914 Telemetry

**Modern gauges, a data logger and an anti-theft immobilizer for a 1972 Porsche 914, built from small ESP32-S3 computers that talk over a CAN bus.**

[![CI](https://github.com/pilkeja/ESP32Porsche914/actions/workflows/ci.yml/badge.svg)](https://github.com/pilkeja/ESP32Porsche914/actions/workflows/ci.yml)
[![Code: MIT](https://img.shields.io/badge/code-MIT-blue.svg)](LICENSE)
[![Docs: CC BY 4.0](https://img.shields.io/badge/docs-CC%20BY%204.0-lightgrey.svg)](LICENSE-DOCS.md)
![Status: work in progress](https://img.shields.io/badge/status-work%20in%20progress-orange.svg)
![Platform: ESP32-S3](https://img.shields.io/badge/platform-ESP32--S3-informational.svg)

<p align="center">
  <img src="docs/screens/02_home_rpm.png" width="260" alt="Dash Home screen: speed in the middle, RPM dial around it">
  <img src="docs/screens/04_critical.png" width="260" alt="Dash Critical screen: oil pressure and temperature, fuel pressure, cylinder head and exhaust temperatures">
  <img src="docs/screens/07_tuning.png" width="260" alt="Dash Engine tuning screen: air/fuel ratio, manifold pressure, throttle">
</p>
<p align="center"><sub>Pictures of the real dash screens, drawn by the firmware itself.</sub></p>

A handful of small computers ("nodes") sit around the car. Each one reads the sensors near it and shares what it measures over one two-wire CAN bus, the same kind of network modern cars use. If one node dies the others carry on, and **nothing received over CAN can ever cut ignition or fuel**. The car keeps its original gauges and wiring and drives as normal if every node is switched off.

> **Hobby project, not affiliated with Porsche.** "Porsche" and the crest belong to Dr. Ing. h.c. F. Porsche AG. This is experimental firmware for one person's car, shared in case it helps or inspires you. It comes with no warranty (see [LICENSE](LICENSE)). Don't rely on it for anything safety-critical.

## The nodes

| Node | Job | Hardware | Status |
|---|---|---|---|
| **A: Engine bay** | RPM, oil and fuel pressure, MAP, throttle, air/fuel, battery, cylinder head and exhaust temperatures, oil temperature, fuel level, intake air, fuel blend, SD card black box, garage Wi-Fi and signed updates | ESP32-S3 DevKitC-1 N16R8 | Built and tested in the simulator; RPM path tried on the bench |
| **B: Dash** | Round touch display with gauges, shift-light LEDs and alerts | Waveshare ESP32-S3-Touch-LCD-2.8C | Redesigned screens, start-up check and alerts built and running on the real board; remaining settings and polish in progress |
| **C: Security** | Remote immobilizer and texting (stops a *restart*, never a moving car) | LILYGO T-SIM7080G | Board firmware and immobilizer logic built; modem and texting next |
| **E: Knock monitor** | Listens for engine knock with two sensors | ESP32-S3 DevKitC-1 + TPIC8101 | Built; real-board tuning next |
| **F: GPS** | MPH, position and clock from a BN-220 GPS | ESP32-S3 DevKitC-1 | Firmware built, no board yet |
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
      F["Node F<br/>GPS"]
    end
    C["Node C<br/>security / immobilizer"]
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

## The dash

Node B is a round 480 x 480 touch display. You swipe through five screens, and tap or hold for the rest:

| Screen | What you see |
|---|---|
| **Home** | Speed and RPM (tap to swap which is the big dial), fuel level and battery |
| **Critical** | Oil pressure and temperature, fuel pressure, cylinder head and exhaust temperatures |
| **Engine tuning** | Air/fuel ratio, manifold pressure, throttle, knock |
| **Peaks** | The highest and lowest readings since you last reset them |
| **Diagnostics** | Which nodes are alive, security status, GPS satellites, volts and amps feeding the nodes, CAN health |

There is also a start-up check that runs at power-on, a Settings screen (only when the car is stopped) for the shift light, brightness, which sensors are fitted and the fuel blend, and a thick red ring around the edge for critical alerts such as low oil pressure. 28 LEDs act as a shift light.

![All Node B dash screens](docs/screens/contact_sheet.png)

These pictures are redrawn from the firmware code on every pull request (the "Dash screens" CI job), so they match what the dash does. Each screen has its own image in [docs/screens](docs/screens), and the design notes are in [docs/node_b_ui.md](docs/node_b_ui.md). The gauge design sketches the look is based on are in [docs/graphics](docs/graphics). Sensors that are planned but not wired up yet (like gearbox temperature) are hidden from the dash until they exist.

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
| `src/node_a`, `node_b`, `node_c`, `node_e`, `node_f` | Firmware for each node |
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
