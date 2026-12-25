# Build Node E (knock)

Node E listens for engine knock and reports it to the dash. It only reports: nothing it sends changes the timing or cuts anything. The general steps and the buttons are on [[Building and Flashing|Building-and-Flashing]]. This page has the Node E details. How knock sensing works is on [[Knock Sensing|Knock-Sensing]].

## The board

- **ESP32-S3 DevKitC-1 N16R8**: the same board as Node A.
- Use the USB socket marked **UART** (or **COM**), as on Node A.
- Label your boards. Node A and Node E look identical, and flashing the wrong firmware is easy.

## The envs

| Env | What it is | When |
|---|---|---|
| `node_a_bringup` | Full self-test, **shared with Node A** | First, on every new board, after repairs, before the car |
| `node_e` | The knock firmware | After bring-up passes |
| `node_e_wokwi` | The knock firmware for the simulator | Wokwi only |

Node E has no bring-up of its own: its pins are all on Node A's self-test list, so the same test covers both boards.

## Step 1: bring-up (self-test)

Exactly as for Node A ([[Build Node A|Build-Node-A]], step 1): the bare board, **one jumper from GPIO4 to GPIO5**, nothing else on the pins, env **`env:node_a_bringup`**. Look for:

```
[BRINGUP] RESULT: PASS (with warnings) | ... | warnings: can_bus | ...
```

## Step 2: the knock firmware

1. Env: **`env:node_e`**.
2. **✓** Build, then **→** Upload.
3. **🔌** Monitor, then press **RESET**.

You should see:

```
=== P914 Node E - knock monitor ===
...
Protocol version 13, node ..., bench mode
...
CAN: started (500000 bit/s, TX=GPIO4 RX=GPIO5, ...)
```

followed by `[KNOCK]` and `[CAN]` status lines. Type **`help`** and press Enter for the settings commands. With no engine (no spark signal on GPIO21) the knock level stays quiet, which is expected.

## Bench mode and live mode

Node E uses Node A's setting: `kCanSelfTestLoopback` in `src/node_a/config.h`. It works the same way ([[Build Node A|Build-Node-A]], "Bench mode and live mode"), and changing it affects both Node A and Node E builds. Set it back to `true` before you commit anything.

## Wiring

| GPIO | Goes to |
|---|---|
| 4 / 5 | CAN transceiver TX / RX (3.3 V module, as on Node A) |
| 21 | Spark signal, through its own optocoupler |
| 11 / 12 / 13 / 14 / 15 / 16 | The TPIC8101 knock chip (through the level shifter: it's a 5 V part) |

The TPIC8101 runs on 5 V and the ESP32 doesn't tolerate 5 V, so it always goes through the level shifter and divider in `docs/architecture.md` ("Node E"). Never wire it straight to the pins.

## Updates over Wi-Fi

After one more USB upload with your signing key made, and `wifi pass set` typed in the monitor, this board can also be updated from Node A's Wi-Fi page: see [[Wi-Fi and Updates|Wi-Fi-and-Updates]]. `wifi status` and `ota status` show whether it's ready. Its Wi-Fi is off at all other times.

## Common problems

| What you see | Meaning |
|---|---|
| `[FAIL] can_loopback` | No GPIO4 to GPIO5 jumper or transceiver, or TX and RX swapped |
| `LIVE OPERATION BLOCKED by the board check` | The check named in the line failed. The knock monitor doesn't start until it's fixed and bring-up passes again |
| Banner says Node A, not Node E | You flashed `node_a`. Pick `env:node_e` and upload again |
