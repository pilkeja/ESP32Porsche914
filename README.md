# P914 Telemetry

**Modern gauges, a data logger and an anti-theft immobilizer for a 1972 Porsche 914, built from small ESP32-S3 computers that talk over a CAN bus.**

[![CI](https://github.com/pilkeja/ESP32Porsche914/actions/workflows/ci.yml/badge.svg)](https://github.com/pilkeja/ESP32Porsche914/actions/workflows/ci.yml)
[![Code: MIT](https://img.shields.io/badge/code-MIT-blue.svg)](LICENSE)
[![Docs: CC BY 4.0](https://img.shields.io/badge/docs-CC%20BY%204.0-lightgrey.svg)](LICENSE-DOCS.md)
![Status: work in progress](https://img.shields.io/badge/status-work%20in%20progress-orange.svg)
![Platform: ESP32-S3](https://img.shields.io/badge/platform-ESP32--S3-informational.svg)

<p align="center">
  <img src="docs/screens/02_home_rpm.png" width="260" alt="Dash Home screen: RPM dial with speed in the middle, and fuel, oil temperature, cylinder head temperature and battery on the right">
  <img src="docs/screens/04_critical.png" width="260" alt="Dash Critical screen: oil pressure and temperature, fuel pressure, transmission, cylinder head and exhaust temperatures">
  <img src="docs/screens/07_tuning.png" width="260" alt="Dash Engine tuning screen: air/fuel ratio, manifold pressure and throttle">
</p>
<p align="center"><sub>The real dash screens, drawn by the dash's own code with made-up car data.</sub></p>

A handful of small computers ("nodes") sit around the car. Each one reads the sensors near it and shares what it measures over one two-wire CAN bus, the same kind of network modern cars use. If one node dies the others carry on, and **nothing received over CAN can ever cut ignition or fuel**. The car keeps its original gauges and wiring and drives as normal if every node is switched off.

> **Hobby project, not affiliated with Porsche.** "Porsche" and the crest belong to Dr. Ing. h.c. F. Porsche AG. This is experimental firmware for one person's car, shared in case it helps or inspires you. It comes with no warranty (see [LICENSE](LICENSE)). Don't rely on it for anything safety-critical.

## Where it stands

*Last updated 26 December 2026.*

- **Running on real boards, on the bench:** the engine node, the dash and the security board share one CAN bus. The dash's RPM dial and the shift lights follow test pulses from a spare board, and the immobilizer and the security board's sleep and wake have been tried.
- **Built, tested only in the simulator or with PC tests:** the engine sensors other than RPM, SD card logging, garage Wi-Fi and signed updates, knock detection and the GPS node.
- **Waiting for parts:** texting needs a SIM card, and the GPS node has no board yet.
- **Not in the car yet.** The [power supply](docs/supply_board.md) for the car is designed but not built.

## The nodes

| Node | Job | Hardware | Status |
|---|---|---|---|
| **A: Engine bay** | Reads the engine sensors, records the whole bus to an SD card, runs the garage Wi-Fi | ESP32-S3 DevKitC-1 N16R8 | Runs on the bench with test RPM pulses; the other sensors are simulator-tested |
| **B: Dash** | Round touch display with gauges, alerts and settings | Waveshare ESP32-S3-Touch-LCD-2.8C | Runs on the real screen; choosing the shift RPM, units and alert limits on the dash is still to come |
| **C: Security** | Immobilizer (stops a *restart*, never a moving car), texting, parked position; also drives the shift lights | LILYGO T-SIM7080G | Immobilizer, sleep and shift lights tried on the bench; texting built, waiting for a SIM card |
| **D: Chassis** | Suspension travel | ESP32-S3 | Future |
| **E: Knock monitor** | Listens for engine knock with two sensors | ESP32-S3 DevKitC-1 N16R8 + TPIC8101 | Built; real board and in-car tuning next |
| **F: GPS** | Speed, position and time of day from a BN-220 GPS | ESP32-S3 DevKitC-1 N16R8 | Firmware built, no board yet |

The full plan, by milestone, is on the [Roadmap](https://github.com/pilkeja/ESP32Porsche914/wiki/Roadmap).

### What it measures

| Group | Readings |
|---|---|
| **Engine** | RPM, throttle position, manifold pressure, air/fuel ratio, knock on each side |
| **Pressures** | Oil, fuel |
| **Temperatures** | Oil, transmission, cylinder heads (1-2 and 3-4), exhaust (1-2 and 3-4) |
| **Car** | Speed and position, fuel level, battery voltage, volts and amps feeding the nodes |
| **For the logs** | Air pressure, temperature and humidity, and the fuel blend in the tank |

You don't need all of them. Each sensor can be switched off until it is fitted, and the dash then hides it. The [Sensors](https://github.com/pilkeja/ESP32Porsche914/wiki/Sensors) page has the details.

## How it fits together

```mermaid
flowchart TB
    S["Engine sensors"] --> A["Node A: engine bay"]
    K["Two knock sensors"] --> E["Node E: knock"]
    G["BN-220 GPS"] --> F["Node F: GPS"]
    A <--> BUS{{"CAN bus, 500 kbit/s"}}
    E <--> BUS
    F <--> BUS
    BUS <--> B["Node B: round dash display"]
    BUS <--> C["Node C: security"]
    A --> SD[("SD card log")]
    A <-. "garage Wi-Fi: logs and signed updates" .-> PC["Phone or PC"]
    C --> LED["28 shift lights"]
    C <-. "text messages" .-> PHONE["Your phone"]
    C -. "relay: can only block a restart" .-> IGN["Ignition circuit"]
```

Every CAN message has exactly one sender. Readings carry a status, so the dash can tell a broken sensor from one that isn't fitted, and it notices when a whole node goes quiet. Node A records everything on the bus to the SD card, like a black box.

Garage Wi-Fi only works while the car is parked with the key off. You can download logs, and update Nodes A, B and E with signed firmware. The security board can only be updated over USB.

The design is in [docs/architecture.md](docs/architecture.md) and the message list in [docs/can_map.md](docs/can_map.md), with a matching [DBC file](docs/p914.dbc) for tools like SavvyCAN.

## The dash

Node B is a round 480 x 480 touch display. Swipe left or right through five main screens:

| Screen | What you see |
|---|---|
| **Home** | RPM dial with the speed in the middle, plus fuel level, oil temperature, the hotter cylinder head pair and battery |
| **Critical** | Oil pressure and temperature, fuel pressure, transmission, cylinder head and exhaust temperatures |
| **Engine tuning** | Air/fuel ratio, manifold pressure and throttle |
| **Peaks** | Knock on each side of the engine, and the highest and lowest readings since you last reset them |
| **Diagnostics** | Which nodes are online, security status and cell signal, faults, GPS satellites, volts and amps feeding the nodes, CAN counters |

<table>
  <tr>
    <td align="center"><img src="docs/screens/08_peaks.png" width="230" alt="Peaks screen"><br><b>Peaks</b><br><sub>Knock first, then the engine peaks</sub></td>
    <td align="center"><img src="docs/screens/09_diagnostics.png" width="230" alt="Diagnostics screen"><br><b>Diagnostics</b><br><sub>Every node and the bus at a glance</sub></td>
    <td align="center"><img src="docs/screens/00_startup_check_2.png" width="230" alt="Start-up check screen listing the sensors"><br><b>Start-up check</b><br><sub>Runs at every power-on</sub></td>
  </tr>
  <tr>
    <td align="center"><img src="docs/screens/11_alert_critical.png" width="230" alt="Red ring alert for low oil pressure"><br><b>Critical alert</b><br><sub>Red ring and buzzer until you tap</sub></td>
    <td align="center"><img src="docs/screens/15_settings.png" width="230" alt="Settings screen"><br><b>Settings</b><br><sub>Opens only when the car is stopped</sub></td>
    <td align="center"><img src="docs/screens/22_wifi_on.png" width="230" alt="Garage Wi-Fi screen"><br><b>Garage Wi-Fi</b><br><sub>Switch it on from the dash</sub></td>
  </tr>
</table>

CI redraws these pictures whenever the dash code changes and fails if they no longer match, so they show what the dash really does. All of them, including the warnings and fault screens, are in [docs/screens](docs/screens). The [Dash Display](https://github.com/pilkeja/ESP32Porsche914/wiki/Dash-Display) page explains each screen.

## Shift lights

A strip of 28 LEDs fills from both ends as the RPM climbs: green, then yellow from 5000, then red from 6500, meeting in the middle at 7500. It flashes red for a critical alert. Node C drives it, because the dash board has no spare pin that can.

The small driver board below lifts Node C's 3.3 V signal to the 5 V the strip needs. It is built, and it has run the real strip on the bench at a reduced current limit.

![Shift light driver board: parts on the top side, and the wiring on the underside, mirrored](docs/graphics/shift-light-driver-board.png)

<sub>Left: parts, seen from the top. Right: wiring, seen from underneath, so it is mirrored. Red is 5 V, black is ground, orange is the signal. J1 is the 5 V supply through a 2 A fuse, J2 goes to Node C and J3 goes to the strip. The connections are listed in <a href="docs/node_c.md#shift-light">docs/node_c.md</a>; that table ties the unused gates' enable pins (4, 10, 13) to ground, while this board ties them to 5 V to switch those gates off. Both work.</sub>

## Try it without a car

You don't need any hardware to look around. Nodes A, C, E and F run in the [Wokwi](https://wokwi.com/) simulator, and the logic has PC unit tests. Wokwi can't simulate the dash's display, so its screens are drawn as pictures instead.

1. Install [VS Code](https://code.visualstudio.com/), the **PlatformIO IDE** and **Wokwi** extensions.
2. Clone this repo and open the folder in VS Code.
3. Pick the env in the bottom bar (start with `node_a`) and press the **✓** (Build) button. The first build downloads the tools and takes a few minutes.
4. Press **F1** and run **Wokwi: Start Simulator**.

Step-by-step pages with the output to expect: [Testing in Wokwi](https://github.com/pilkeja/ESP32Porsche914/wiki/Testing-in-Wokwi) and [Building and Flashing](https://github.com/pilkeja/ESP32Porsche914/wiki/Building-and-Flashing).

On the command line: `pio run -e node_a` builds the engine node and `pio test -e native` runs the unit tests on your PC (needs a C++ compiler). CI builds every board and runs the tests on every pull request.

**Hardware rule:** no board goes into the car until it has passed its own self-test (a bring-up program flashed first on every new board, plus a quick check at every boot). Until then work stays in the simulator and the unit tests.

## Repository map

| Folder | What's in it |
|---|---|
| `src/node_a`, `node_b`, `node_c`, `node_e`, `node_f` | Firmware for each node |
| `src/shared`, `node_update` | Code several nodes use: the CAN driver, board checks, updates over Wi-Fi |
| `src/rpm_gen` | Turns a spare board into an engine pulse generator for the [bench test](docs/bench_rpm_generator.md) |
| `lib/` | Shared libraries (CAN messages, self-test, dash logic and UI, knock, GPS, immobilizer rules...), most with PC unit tests |
| `test/` | Unit tests that run on a PC |
| `wokwi/` | Simulator wiring for each node |
| `docs/` | The design, the source of truth |
| `tools/` | Helper scripts, such as the CAN database check and firmware signing |
| `wiki/` | Friendly guides, published to the [GitHub Wiki](https://github.com/pilkeja/ESP32Porsche914/wiki) |

## Want to help?

Collaborators are very welcome: firmware, testing, wiring, docs, or fellow 914 owners with ideas. Start with [CONTRIBUTING.md](CONTRIBUTING.md) and the [good first issues](https://github.com/pilkeja/ESP32Porsche914/labels/good%20first%20issue). New to git? The wiki's How We Work page explains the pull request routine.

## Security

The immobilizer's secrets (passphrase, button code, phone numbers) are typed into the board over USB and never stored in this repository. To report a weakness privately, see [SECURITY.md](SECURITY.md).

## License

Code: [MIT](LICENSE). Documentation, wiki and graphics: [CC BY 4.0](LICENSE-DOCS.md). Bundled third-party pieces are listed in [THIRD_PARTY.md](THIRD_PARTY.md).
