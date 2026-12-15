# Wokwi custom chips

Wokwi has no MAX31855 or ADS1115 part, so these are small models of them, used by `diagram.json`:

- `max31855.chip.*`: the CHT1, CHT2 and EGT1 thermocouple converters.
- `ads1115.chip.*`: the ADS1115 slow-sender board (oil temperature on AIN0, fuel level on AIN1, the 3.3 V
  pull-up rail on AIN2, a 1 k pull-up to each sender), at I2C address 0x48.

| File | What it is |
|---|---|
| `max31855.chip.c` | The model's source (Wokwi chip API, C) |
| `max31855.chip.json` | Pins (GND, VCC, SCK, CS, SO) and the sliders shown when you click the chip |
| `max31855.chip.wasm` | The compiled model that Wokwi loads (`wokwi.toml`, `[[chip]]`) |
| `ads1115.chip.c` / `.json` / `.wasm` | Same three files for the ADS1115 model (pins GND, VCC, SCL, SDA) |
| `wokwi-api.h` | Wokwi's chip API header, copied from [wokwi/inverter-chip](https://github.com/wokwi/inverter-chip) |

The `.wasm` is committed, so nobody needs a WebAssembly compiler to run the simulator.

## Sliders

Click a chip while the simulation runs:

- **Probe temperature (C)**: what the thermocouple measures.
- **Chip temperature (C)**: the MAX31855's own (cold-junction) temperature. Above 125 C the firmware reports a fault.
- **Fault**: 0 none, 1 probe open, 2 probe shorted to GND, 3 probe shorted to VCC, 4 no answer (reads 0xFFFFFFFF, like a missing chip).

## ADS1115 sliders

- **Oil temp sender (ohms)**: 51 = about 90 C (the default), 38.5 = 100 C, 291.5 = 40 C, 11.4 = 150 C.
- **Fuel sender (ohms)**: 10 = empty, 95 = half (the default), 180 = full.
- **Fault**: 0 none, 1 oil sender open, 2 oil sender shorted, 3 fuel sender open, 4 fuel sender shorted,
  5 no answer (the chip does not acknowledge on I2C, like a missing board).

The model converts instantly and has no noise; real sender curves, ground offsets and noise get checked on the
real board.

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

`ads1115.chip.c` uses no C library, so it builds with plain clang 18 and wasm-ld (no WASI sysroot):

```sh
clang --target=wasm32 -ffreestanding -nostdlib -isystem wokwi/chips \
  -Wl,--import-memory -Wl,--export-table -Wl,--no-entry -Wl,--allow-undefined \
  -Wall -Wextra -Werror -O2 -o wokwi/chips/ads1115.chip.wasm wokwi/chips/ads1115.chip.c
```

## BN-220 GPS model (Node C)

`bn220.chip.*` stands in for the Beitian BN-220 on Node C (`wokwi/node_c/`). Pins GND, VCC, TX (to ESP32 GPIO19)
and RX (from GPIO32). Like the real receiver it starts at 9600 baud with one NMEA GGA sentence a second. It
answers each UBX CFG-PRT / CFG-RATE / CFG-MSG with an ACK, then follows them: CFG-PRT moves it to 115200 baud,
CFG-RATE sets the update rate, CFG-MSG turns NAV-PVT on. After that it sends a 92-byte UBX-NAV-PVT at the set
rate with a fixed position near Stuttgart and the time 2026-12-15 12:00:00 UTC plus simulation time. Wokwi's
chip UART can't change baud, so the model opens one UART at each speed on the same pins and uses one at a time.

Sliders: **Speed (km/h)**, **Heading (deg)**, **Satellites**, **Fix** (0 none, 2 = 2D, 3 = 3D) and **Fault**
(0 none, 1 silent, like an unplugged cable).

It does not cover real reception, accuracy changes, cold-start time or anything beyond the three CFG messages
Node C sends. It builds like `ads1115.chip.c` (plain clang, no sysroot):

```sh
clang --target=wasm32 -ffreestanding -nostdlib -isystem wokwi/chips \
  -Wl,--import-memory -Wl,--export-table -Wl,--no-entry -Wl,--allow-undefined \
  -Wall -Wextra -Werror -O2 -o wokwi/chips/bn220.chip.wasm wokwi/chips/bn220.chip.c
```
