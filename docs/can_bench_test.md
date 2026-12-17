# CAN bench test with the ISO1050 isolated modules

Two-node bench test of the CAN path (ESP32 pin, transceiver module, bus wires) using only the existing firmware: no code or config change. Written for the black ISO1050 modules (TI ISO1050, AMS1117 3.3 V regulator); the same steps work with an SN65HVD230 board, see "Mixing module types".

## The module

| Item | What we know | How it was checked |
|---|---|---|
| Logic header | Four holes, silkscreen **5V, T, R, GND** | Photo of the board |
| T / R | T = chip TXD (ESP32 TX goes here), R = chip RXD (ESP32 RX goes here). Straight, never crossed | Silkscreen plus the ISO1050 data sheet (TXD is the input, RXD the output). Confirmed on the bench by step 4 below |
| Bus side | Holes CAN_H, CAN_L, CAN_GND, a 3-pin screw terminal, jumper P2 = 120 ohm termination | Photo |
| Supply | The module is fed from its 5V pin only. The chip needs 4.75-5.25 V on the bus side (VCC2) and accepts 3.0-5.5 V on the logic side (VCC1). The AMS1117 most likely makes the 3.3 V logic supply | **Not confirmed**: no schematic. Step 2 measures it |
| Logic level | If VCC1 is 3.3 V, T and R are 3.3 V logic and safe for the ESP32-S3. If R reads about 5 V, do not connect it (S3 pins are not 5 V tolerant) | Measure R before wiring it (step 2) |
| Isolation | Logic ground and CAN_GND should be separate (no beep on a meter). Join CAN_GND between nodes: the isolated side floats, and the bus common-mode range is only a few volts around CAN_GND | Data sheet; step 1 |

Not a drop-in for the SN65HVD230 boards: those run from **3V3**, these need **5V** (about 100-150 mA with the bus dominant). Never put 5 V on a VP230 board.

## Wiring (one wire list per node)

| Module pin | Node A (DevKitC-1) | Node B (Waveshare 2.8C, 12-pin header) |
|---|---|---|
| 5V | 5V pin | VBus (5 V, present while USB-C is plugged in) |
| GND | GND | GND |
| T | GPIO 4 | D- (GPIO 19) |
| R | GPIO 5 | D+ (GPIO 20) |

Bus: CAN_H to CAN_H, CAN_L to CAN_L, CAN_GND to CAN_GND. Keep P2 (120 ohm) on both modules for the bench. Unpowered, a meter across CAN_H and CAN_L should read about 60 ohm.

## Steps

1. **Meter, no power.** GND to CAN_GND on one module: open circuit (isolated). CAN_H to CAN_L across the two joined modules: about 60 ohm.
2. **Measure the logic level.** Wire only 5V and GND (not T or R yet). R to GND: about 3.3 V is good. About 5 V: stop. CAN_H and CAN_L to CAN_GND: about 2.5 V each.
3. **Stage 1, one node alone.** Wire T and R, flash `env:node_a_bringup` (Node A) or `env:node_b_bringup` (Node B, needs the D-/D+ jumper out). `can_loopback` should PASS and `can_bus` shows a WARN ("not acknowledged, heard nodes []", normal with no other node).
4. **Stage 2, two nodes.** Dash on `env:node_b` and running, then reset Node A running `env:node_a_bringup`. `can_bus` must read `frame acknowledged; heard nodes [B]`: the dash heard Node A (it acknowledged) and Node A heard the dash heartbeat. Both directions work, which also proves T and R are the right way round.
5. If it fails: swap T and R on one module (harmless), re-check the 120 ohm jumpers and the CAN_GND wire, and re-measure the 5V pin under load.

## Mixing module types

An ISO1050 module talks to an SN65HVD230 board on the same bus. Give the VP230 3V3 and GND from its own node, join its GND to the ISO module's CAN_GND, and keep exactly two 120 ohm terminations on the bus.

## After the bench

Node A's main firmware still starts in loopback (`kCanSelfTestLoopback = true` in `src/node_a/config.h`); the one-word change to `false` is the first step toward the live node-to-node test and is not part of this bench test.
