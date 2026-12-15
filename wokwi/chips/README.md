# Wokwi custom chips

Wokwi has no MAX31855 or TPIC8101 part, so the project brings small models of them:

- `max31855.chip.*`: used by `diagram.json` (Node A) for the CHT1, CHT2 and EGT1 thermocouple channels.
- `tpic8101.chip.*`: the knock interface, used by `wokwi/knock/diagram.json` (Node E).

| File | What it is |
|---|---|
| `max31855.chip.c` | The model's source (Wokwi chip API, C) |
| `max31855.chip.json` | Pins (GND, VCC, SCK, CS, SO) and the sliders shown when you click the chip |
| `max31855.chip.wasm` | The compiled model that Wokwi loads (`wokwi.toml`, `[[chip]]`) |
| `tpic8101.chip.c` / `.json` / `.wasm` | The TPIC8101 knock interface model: source, pins (GND, VDD, SCLK, SI, SO, CS, INT) and sliders, compiled model |
| `wokwi-api.h` | Wokwi's chip API header, copied from [wokwi/inverter-chip](https://github.com/wokwi/inverter-chip) |

The `.wasm` is committed, so nobody needs a WebAssembly compiler to run the simulator.

## Sliders

Click a chip while the simulation runs:

- **Probe temperature (C)**: what the thermocouple measures.
- **Chip temperature (C)**: the MAX31855's own (cold-junction) temperature. Above 125 C the firmware reports a fault.
- **Fault**: 0 none, 1 probe open, 2 probe shorted to GND, 3 probe shorted to VCC, 4 no answer (reads 0xFFFFFFFF, like a missing chip).

### TPIC8101 (Node E)

- **Engine noise, both sensors (%)**: the background every window reads, 20 % of full scale to start.
- **Knock on bank 1 / bank 2 (%)**: added on top of the noise for windows on that bank. With the default threshold (2.0x), about 25 % extra on top of 20 % noise counts as knock.
- **Fault**: 0 none, 1 chip not answering, 2 sensor 1 disconnected, 3 sensor 2 disconnected.

The model speaks the real chip's SPI protocol (mode 1, advanced mode, the 0x8E echo, the two-byte integrator read, the channel select), stores a result when INT falls, and ignores SPI while INT is high. It does not model the band-pass filter, gain, integrator time constant or clock: real knock signals and their tuning can only be checked in the car (see docs/architecture.md, Node E).

## What the MAX31855 model does not cover

Conversion time, the chip's own measurement error, ignition noise on the leads, and the electrical behaviour of
a real probe. Those can only be checked on the real board in the car (see docs/architecture.md, Thermocouples).

## Rebuilding the .wasm

Only needed after changing a `.chip.c` file. With clang, wasm-ld, a
[WASI sysroot](https://github.com/WebAssembly/wasi-sdk/releases) and the wasm32 `libclang_rt.builtins` from the
same release (this is what Wokwi's own build action uses):

```sh
clang --target=wasm32-unknown-wasi --sysroot /path/to/wasi-sysroot -isystem wokwi/chips \
  -nostartfiles -Wl,--import-memory -Wl,--export-table -Wl,--no-entry \
  -Wall -Wextra -Werror -O2 -o wokwi/chips/max31855.chip.wasm wokwi/chips/max31855.chip.c
```

The same command with `tpic8101` in place of `max31855` builds the knock model.
