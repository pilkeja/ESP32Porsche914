# Build Node C (security)

Node C is the security board: the remote immobilizer and, later, texting the car. The general steps and the buttons are on [[Building and Flashing|Building-and-Flashing]]. This page has the Node C details. What Node C does is on [[Security and GPS|Security-and-GPS]].

> **Board change coming.** Today's firmware is for the **LILYGO T-SIM7000G** (a classic ESP32). Node C is moving to the **T-SIM7080G** (an ESP32-S3). The new pin plan is agreed (see [[Pin Map (Node C)|Pin-Map]]); the code and self-test follow, and this page will be updated then. Don't flash these envs onto a T-SIM7080G.

## The board (today)

- **LILYGO T-SIM7000G**: a classic ESP32 with 4 MB flash, plus a cellular modem.
- Flash and monitor through the board's USB socket for the ESP32.
- For bring-up: **no SIM card, no 18650 battery**, and nothing on the pins except the jumpers below.

## The envs

| Env | What it is | When |
|---|---|---|
| `node_c_bringup` | Full self-test | First, on every new board, after repairs, before the car |
| `node_c` | The real security firmware | After bring-up passes |
| `node_c_wokwi` | The real firmware for the simulator | Wokwi only |
| `node_c_bringup_wokwi` | Self-test for the simulator | Wokwi only |

## Step 1: bring-up (self-test)

**Set-up:** the bare board on USB, plus **three jumper wires**:

| From | To | What it tests |
|---|---|---|
| GPIO22 | GPIO21 | CAN (the controller hears itself) |
| GPIO23 | GPIO34 | Relay drive to relay feedback |
| GPIO32 | GPIO39 | The old GPS pin to the 12 V monitor input |

GPIO34 and GPIO39 are input-only pins with no internal pull resistors, so the jumpers are the only way to test them.

1. Env: **`env:node_c_bringup`**.
2. **✓** Build, then **→** Upload.
3. **🔌** Monitor, then press the board's reset button.

It ends with a line that repeats:

```
[BRINGUP] NODE C RESULT: PASS ... 
```

A `[FAIL]` line names what to check. Usually it's one of the three jumpers.

## Step 2: the real firmware

1. Env: **`env:node_c`**.
2. **✓** Build, then **→** Upload.
3. **🔌** Monitor, then press reset.

Look for `Board check: PASS`. Type **`help`** and press Enter for the commands, for example **`immob status`**.

## Bench mode and live mode

Like Node A, the code on `main` runs in **bench mode**: keep the GPIO22 to GPIO21 jumper on, and CAN talks to itself. For a real bus, set `kCanSelfTestLoopback` to `false` in `src/node_c/config.h`, take the jumper off and fit a 3.3 V transceiver (TX on GPIO22, RX on GPIO21). Set it back to `true` before you commit anything.

## Things to know

- **The immobilizer relay is safety-critical.** Bench-test the relay on its own before it goes anywhere near the car's wiring. The rules for what it may and may not do are on [[Security and GPS|Security-and-GPS]].
- **Secrets are typed in, never written down.** The hidden button's code is set over USB in the monitor (`button set`, then type the code on the next line). The texting passphrase will work the same way once the modem is built. Neither ever goes in the code or the wiki.
- In Wokwi the CAN check can report a warning instead of a pass. That's the simulator, not the board ([[Testing in Wokwi|Testing-in-Wokwi]], section 11).
