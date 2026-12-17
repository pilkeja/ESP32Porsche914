# CAN bench test (two boards, no code changes)

Before any board goes in the car, we want to see two of them talk over CAN on the desk. This page covers the black **ISO1050 isolated CAN modules**. The exact wire lists and the checks behind them are in the repo: [docs/can_bench_test.md](https://github.com/pilkeja/ESP32Porsche914/blob/main/docs/can_bench_test.md).

## What the module is

A small board with a TI ISO1050 chip. "Isolated" means the board's CAN wires are electrically separate from the ESP32 side, so a bad ground or a spike on the bus can't travel back into the electronics. That is the reason we like it for the car.

Two things to know:

- It runs from **5 V**, unlike the smaller SN65HVD230 boards, which run from 3.3 V. Never feed 5 V to those.
- The logic pins (**T** for transmit, **R** for receive) should be 3.3 V, which the ESP32 is happy with. We measure that with a multimeter before connecting R.

## How the test works

1. Check the module with a multimeter before connecting it to anything.
2. Test each board on its own: the self-test (bring-up) firmware checks that the board can hear its own CAN messages through the module.
3. Join the two boards (CAN_H to CAN_H, CAN_L to CAN_L, CAN_GND to CAN_GND). The dash runs its normal firmware; Node A runs its self-test. The self-test line `can_bus` should say the message was acknowledged and that it heard node B. That proves messages travel both ways.

If it fails, the first things to try are swapping T and R on one module, and checking the ground wire between the two modules.
