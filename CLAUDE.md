# P914 Telemetry - Node A firmware rules

Read docs/architecture.md and docs/can_map.md before changing code. They are the design; this file is the rules.

## Toolchain
- Target PlatformIO `espressif32 @ 9.0.0` = Arduino-ESP32 4.0.0 on ESP-IDF 6.1, C++17. Keep it pinned in `platformio.ini`; bump only on purpose and re-test CAN afterwards.
- Use only current, non-deprecated APIs for that version. Never suppress or silence compiler or deprecation warnings.
- Query **Context7** for current docs before writing code that uses a library API.
- CAN: ESP-IDF node driver (`esp_twai.h` / `esp_twai_onchip.h`) only. Never `driver/twai.h` or `twai_message_t`.

## Structure
- Naming is by node: `src/node_a/`, `src/node_b/`, `src/node_c/`, `src/node_e/`, `src/node_f/`; `wokwi/node_<x>[_bringup]/`; PlatformIO envs `node_<x>`, `node_<x>_bringup`, `node_<x>_wokwi`; native tests `test/test_node_<x>_*`, or `test_shared_*` when every node uses the code. Shared libraries stay in `lib/p914_*`. `src/shared/` holds the CAN driver, boot info and the board checks every board has in common; it is built with the `pins.h` and `config.h` of the folder named in the env's `build_src_flags` (Node C still has its own copies). Each node's `board_checks.*` holds only what differs per board. Node E borrows Node A's board-check and SPI files from `src/node_a/`; Node F borrows the board-check ones. Nodes B and E share `src/node_update/` (firmware updates through Node A) and borrow `src/node_a/ota_update.*`.
- `src/node_a/pins.h`: every GPIO, each with a `static_assert` against the reserved list. No pin numbers anywhere else.
- `src/node_a/config.h`: tunables in `namespace cfg` as `constexpr kCamelCase`. No `#define` constants.
- `src/node_a/sensor_types.h`: shared types, fault flags, `ISensor`.
- `lib/p914_can/`: CAN IDs, layouts, pack/decode, shared by all nodes. No Arduino or IDF headers; must build on native.
- Sensors never touch CAN. They write to the SignalStore; `src/node_a/frame_table.*` packs frames.
- Node B dash screens live in `lib/p914_dash_ui` (LVGL 9.6.0, no Arduino or IDF headers); what each value looks like is decided in `lib/p914_dash` `dash_view` (native tests). `env:node_b_render` draws every screen to PNG and, with `--touch`, taps and swipes them (`src/node_b/render/touch_test.cpp`); CI job "Dash screens" runs both when the dash changes and fails unless the pictures match `docs/screens/`. Refresh those in the same PR when the look changes, and add touch checks for new controls.
- Node E (knock monitor) lives in `src/node_e/` and builds with `env:node_e` / `env:node_e_wokwi`; it shares the CAN driver and board self-test. Its pins are `pins::knock_node` in `src/node_a/pins.h` and must stay inside `kBringUpGpioPins`, so one bring-up firmware tests both boards. Knock logic lives in `lib/p914_knock` (native tests).

## Reserved GPIOs (ESP32-S3 N16R8)
0, 3, 45, 46 strapping; 19, 20 USB; 26-32 flash; 33-37 Octal PSRAM; 43, 44 UART0 console. Avoid 38 and 48 (on-board RGB LED).
- Node B exception (Waveshare 2.8C, approved 2026-12-14, schematic checked 2026-12-15): CAN on 19/20 only, in `src/node_b/pins.h` (GPIO 0 has a 1 uF capacitor, so the shift LEDs are driven by Node C). The board's own LCD wiring also uses 3, 38, 45, 46 and 48; those are fixed by the board and listed there. Flash and monitor Node B only through its UART USB-C port. Bring-up env `node_b_bringup` (bare board plus a GPIO19-GPIO20 jumper); dash firmware env `node_b`. See docs/node_b_ui.md "Board bring-up" and "Dash firmware".
- Node C (LILYGO T-SIM7080G, ESP32-S3, approved 2026-12-16) has its own list in `src/node_c/pins.h`, agreed 2026-12-18 (docs/node_c.md "Pin plan"): CAN 47/48, relay drive 17, relay feedback 18, ignition 11, 12 V monitor 10 (moved from 2 and 1 on 2026-12-24), button 21, LED 14, shift light data 9 (2026-12-24). Node C exception: the board itself wires 3 (RI, strapping), 4/5 (modem), 6/7/15 (power chip), 38-40 (SD), 41/42 (modem keys) and 1/2 (camera I2C, 2k pull-ups); they are listed in `pins.h`. The Avoid-38-and-48 RGB LED rule is for the DevKitC; this board has no such LED. Flash and monitor through the USB-C port marked USB (native USB). The BN-220 GPS moves to Node F (docs/node_f_gps.md), whose pins are `pins::gps_node` in `src/node_a/pins.h` inside `kBringUpGpioPins`, like Node E.

## Runtime
- No `delay()` in tasks. Periodic tasks use `vTaskDelayUntil`; timing uses `esp_timer_get_time()`.
- ISRs: `ARDUINO_ISR_ATTR`; capture timestamps and counts only; no Serial, logging, malloc or float. Share with tasks through a `portMUX_TYPE` spinlock (`portENTER_CRITICAL_ISR` in the ISR). No `std::atomic` for 64-bit values.
- No heap allocation after `setup()`, except buffers allocated once at boot. Exception (James, 2026-12-14): the SD/FAT library allocates inside mount, file open/close and directory scans; the logger does those only at mount, card retry, file rotation and when the info note is rewritten (a fuel change, or the first air reading after boot), never per frame. See docs/architecture.md "SD card logger". Exception (James, 2026-12-15, with the garage Wi-Fi spec): the Wi-Fi driver, network stack and web server allocate during a garage session only (session start and end, and per web request), never per CAN frame and never while the car can be driven; Wi-Fi stays off otherwise. See docs/wifi_service.md.
- Every task subscribes to the task watchdog and feeds it each cycle.
- SPI and I2C are used only through their bus wrapper, which holds a mutex.
- CAN bus-off recovery uses backoff between attempts and a retry cap, never immediate unlimited recovery.
- Producers never block on the logger: drop and count when its queue is full.
- Serial output is rate-limited: nothing prints per frame faster than 1 Hz.

## CAN protocol
- 500 kbit/s, 11-bit IDs, DLC 8, little-endian. One sender per ID.
- Periodic frames carry a status byte (2 bits per signal: 0 OK, 1 stale, 2 fault, 3 not fitted) and a u8 sequence.
- Missing values use 0xFFFF (u16), 0x7FFF (i16) or 0x7FFFFFFF (i32), never 0.
- Change `docs/can_map.md`, `docs/p914.dbc` and `lib/p914_can` in the same commit; bump `kProtocolVersion` when a layout changes.
- Nothing received over CAN may cut ignition or fuel.

## Verification
- `pio run` must build with no warnings from our code; `pio test -e native` must pass.
- If PlatformIO can't run in your environment, say so. Never claim it builds.
- CI (`.github/workflows/ci.yml`) builds every board env, runs `pio test -e native` and checks `docs/p914.dbc` with `tools/check_dbc.py` on each PR. A PR merges only when it is green. Add every new board env to the CI matrix.
- the node's `wokwi/<node>/diagram.json` must simulate every new input (`wokwi-clock-generator` for pulses, `wokwi-potentiometer` for analog). Keep the CAN TX->RX jumper while `kCanSelfTestLoopback` is true.

## Hardware gate
- No work on real hardware until a board self-test exists and has passed on that board. This covers flashing a physical board for the first time, every new board from the manufacturer, and running in the car. Until then, work stays in Wokwi and `pio test -e native`.
- The self-test is a standalone bring-up firmware, flashed first on every new board, plus a short check at every boot. Together they cover flash and PSRAM, GPIO, ADC, the CAN transceiver, supply voltage and brownout, and reset reason.
- A board that fails the self-test, or the boot check, must not run live: the firmware stays out of normal operation and reports the failure.
- Bring-up: PlatformIO env `node_a_bringup` on a bare board (USB plus a GPIO4-GPIO5 jumper); `node_a_bringup_wokwi` for the simulator. Boot check: `board_checks::runBootCheck()` in `setup()`. Rules live in `lib/p914_selftest`; see docs/architecture.md "Board self-test".
- A new GPIO goes in `pins::kBringUpGpioPins` (and `kBringUpAdcPins` for ADC1) so bring-up tests it.

## Changes
- One sensor or feature per change. Output only new or modified files plus `wokwi/<node>/diagram.json` updates.
- Update the affected pages in `wiki/` in the same PR (friendly language, no low-level detail; `docs/` stays the source of truth). A workflow publishes `wiki/` to the GitHub Wiki on merge.
- Skills under `.claude/skills/` are third-party, general-purpose guidance. Where one disagrees with this file or `docs/`, this file and `docs/` win.
