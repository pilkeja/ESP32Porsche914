# Build Node A (engine)

Node A reads the engine sensors, logs to the SD card and sends everything over CAN. The general steps and the buttons are on [[Building and Flashing|Building-and-Flashing]]. This page has the Node A details.

## The board

- **ESP32-S3 DevKitC-1 N16R8** (16 MB flash, 8 MB PSRAM).
- It has two USB sockets. Use the one marked **UART** (some boards say **COM**). Windows shows it as **USB-Enhanced-SERIAL CH343** or **CP210x**. The other socket, marked **USB**, shows nothing in the monitor with our firmware.

## The envs

| Env | What it is | When |
|---|---|---|
| `node_a_bringup` | Full self-test | First, on every new board, after repairs, before the car |
| `node_a` | The real engine firmware | After bring-up passes |
| `node_a_bringup_wokwi` | Self-test for the simulator | Wokwi only, never a board |

Node A's simulator build is the normal `node_a` env with `wokwi/node_a/wokwi.toml` ([[Testing in Wokwi|Testing-in-Wokwi]]).

## Step 1: bring-up (self-test)

**Set-up:** the bare board, nothing on the pins except **one jumper wire from GPIO4 to GPIO5**, and USB in the **UART** socket. GPIO4 and GPIO5 are the CAN pins, so the jumper lets the CAN controller hear itself. Everything else must be disconnected, because the test checks that no pins are shorted together.

1. Env: **`env:node_a_bringup`**.
2. **✓** Build, then **→** Upload.
3. **🔌** Monitor, then press **RESET** on the board.

It takes about 10 seconds. You should see a list of `[PASS]` lines and then:

```
[BRINGUP] RESULT: PASS (with warnings) | ... | warnings: can_bus | ...
```

The `can_bus` warning is normal with no other node connected. A `[FAIL]` line names what to check. If `can_loopback` fails, look at the GPIO4 to GPIO5 jumper first. A pass is saved on the board.

## Step 2: the real firmware

1. Env: **`env:node_a`**.
2. **✓** Build, then **→** Upload.
3. **🔌** Monitor, then press **RESET**.

You should see:

```
Protocol version 12, node 1, bench mode
--- Board check (every boot) ---
  [PASS] chip ...
  ...
Board check: PASS (...)
CAN: started (500000 bit/s, TX=GPIO4 RX=GPIO5, ...)
Sensors: 15/15 initialized
```

Then status lines every few seconds. Type **`help`** and press Enter for the list of commands, and **`sensors`** for the sensor list.

## Bench mode and live mode

The code on `main` runs in **bench mode**: CAN talks to itself through the GPIO4 to GPIO5 jumper, so Node A works alone on the desk and in Wokwi. The start-up banner says `bench mode`.

To join a real CAN bus with other nodes (Node B on the bench, or the car), Node A needs **live mode**:

1. Open `src/node_a/config.h` and find `constexpr bool kCanSelfTestLoopback = true;`
2. Change `true` to `false` and save.
3. Unplug USB, take the jumper off, and wire the CAN transceiver (below).
4. Build, upload, and check that the banner now says `live mode`.

In live mode the board must have passed bring-up, or it won't run. **Set it back to `true` before you commit anything**, because the simulator and the GitHub checks rely on bench mode.

## Wiring the CAN transceiver

Use a **3.3 V** transceiver module, such as an SN65HVD230 (the chip is marked **VP230**).

| Module pin | Node A |
|---|---|
| 3V3 / VCC | 3V3 |
| GND | GND |
| TX / CTX / D | GPIO4 |
| RX / CRX / R | GPIO5 |

Modules label TX and RX differently. If the boot check's `can_loopback` fails with the module fitted, unplug USB, swap the GPIO4 and GPIO5 wires, and try again. Power the module from **this** board, never from another node. Don't use 5 V-only modules (TJA1050, MCP2551): their RX output can put 5 V on GPIO5.

## Common problems

| What you see | Meaning |
|---|---|
| `[FAIL] can_loopback` | No jumper or transceiver on GPIO4/5, or TX and RX swapped |
| `[CAN] state=ERROR_PASSIVE` with `tx_err` climbing, in live mode | No other node is answering. Normal when Node A is alone on a bus |
| `[LOG] state=no card` | No SD card fitted, or it isn't answering (check the wires). Node A runs fine without one |
| `[LOG] state=error (card found but its format cannot be read...)` | Reformat the card as FAT32. See [[SD Card Logging\|SD-Card-Logging]] |
| `LIVE OPERATION BLOCKED` | The boot check failed: the line before it says which check. Fix that, then run bring-up again |
