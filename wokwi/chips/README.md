# Wokwi custom chips

Wokwi has no MAX31855 part, so `max31855.chip.*` is a small model of one, used by
`diagram.json` for the CHT1, CHT2 and EGT1 thermocouple channels.

| File | What it is |
|---|---|
| `max31855.chip.c` | The model's source (Wokwi chip API, C) |
| `max31855.chip.json` | Pins (GND, VCC, SCK, CS, SO) and the sliders shown when you click the chip |
| `max31855.chip.wasm` | The compiled model that Wokwi loads (`wokwi.toml`, `[[chip]]`) |
| `wokwi-api.h` | Wokwi's chip API header, copied from [wokwi/inverter-chip](https://github.com/wokwi/inverter-chip) |

The `.wasm` is committed, so nobody needs a WebAssembly compiler to run the simulator.

## Sliders

Click a chip while the simulation runs:

- **Probe temperature (C)**: what the thermocouple measures.
- **Chip temperature (C)**: the MAX31855's own (cold-junction) temperature. Above 125 C the firmware reports a fault.
- **Fault**: 0 none, 1 probe open, 2 probe shorted to GND, 3 probe shorted to VCC, 4 no answer (reads 0xFFFFFFFF, like a missing chip).

## What the model does not cover

Conversion time, the chip's own measurement error, ignition noise on the leads, and the electrical behaviour of
a real probe. Those can only be checked on the real board in the car (see docs/architecture.md, Thermocouples).

## Rebuilding the .wasm

Only needed after changing `max31855.chip.c`. With clang, wasm-ld, a
[WASI sysroot](https://github.com/WebAssembly/wasi-sdk/releases) and the wasm32 `libclang_rt.builtins` from the
same release (this is what Wokwi's own build action uses):

```sh
clang --target=wasm32-unknown-wasi --sysroot /path/to/wasi-sysroot -isystem wokwi/chips \
  -nostartfiles -Wl,--import-memory -Wl,--export-table -Wl,--no-entry \
  -Wall -Wextra -Werror -O2 -o wokwi/chips/max31855.chip.wasm wokwi/chips/max31855.chip.c
```
