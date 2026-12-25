# Wokwi custom chips

Wokwi has no MAX31855, ADS1115, MCP23008, INA226 or TPIC8101 part, so the project brings small models of them:

- `max31855.chip.*`: used by `wokwi/node_a/diagram.json` (Node A) for the CHT1, CHT2, EGT1 and EGT2 (cylinders 3&4) thermocouple converters.
- `ads1115.chip.*`: used by `wokwi/node_a/diagram.json` (Node A): the ADS1115 slow-sender board (oil temperature on AIN0,
  fuel level on AIN1, the 3.3 V pull-up rail on AIN2, transmission temperature on AIN3, a 1 k pull-up to each sender), at I2C address 0x48.
- `tpic8101.chip.*`: the knock interface, used by `wokwi/node_e/diagram.json` (Node E).
- `bme280.chip.*`: used by `wokwi/node_a/diagram.json` (Node A): the BME280 air sensor at I2C address 0x76. Sliders for air temperature, air pressure and humidity, and a fault slider (0 none, 1 no answer, 2 acts as a BMP280 without humidity). It holds the Bosch datasheet example calibration for temperature and pressure and turns the slider values into the raw numbers the real chip would report, so the firmware's own compensation maths is exercised. It builds like `ads1115.chip.c` (plain clang, no sysroot).
- `ina226.chip.*`: used by `wokwi/node_a/diagram.json` (Node A): the volt and amp monitor of the telemetry 12 V feed, with its 10 mOhm shunt, at I2C address 0x40.
- `mcp23008.chip.*`: used by `wokwi/node_a/diagram.json` (Node A): the I2C GPIO expander on the latched supply board, at
  0x20. Its GP0 (the supply hold output) lights the green "Supply held" LED.

| File | What it is |
|---|---|
| `max31855.chip.c` | The model's source (Wokwi chip API, C) |
| `max31855.chip.json` | Pins (GND, VCC, SCK, CS, SO) and the sliders shown when you click the chip |
| `max31855.chip.wasm` | The compiled model that Wokwi loads (`wokwi/<node>/wokwi.toml`, `[[chip]]`) |
| `ads1115.chip.c` / `.json` / `.wasm` | Same three files for the ADS1115 model (pins GND, VCC, SCL, SDA) |
| `mcp23008.chip.c` / `.json` / `.wasm` | The MCP23008 supply hold expander: source, pins (GND, VCC, SCL, SDA, GP0) and the fault slider (0 none, 1 no answer), compiled model. Builds like `ads1115.chip.c` |
| `ina226.chip.c` / `.json` / `.wasm` | The INA226 12 V feed monitor: source, pins (GND, VCC, SCL, SDA) and sliders, compiled model. Builds like `ads1115.chip.c` |
| `tpic8101.chip.c` / `.json` / `.wasm` | The TPIC8101 knock interface model: source, pins (GND, VDD, SCLK, SI, SO, CS, INT) and sliders, compiled model |
| `wokwi-api.h` | Wokwi's chip API header, copied from [wokwi/inverter-chip](https://github.com/wokwi/inverter-chip) |

The `.wasm` is committed, so nobody needs a WebAssembly compiler to run the simulator.

## Sliders

Click a chip while the simulation runs:

- **Probe temperature (C)**: what the thermocouple measures.
- **Chip temperature (C)**: the MAX31855's own (cold-junction) temperature. Above 125 C the firmware reports a fault.
- **Fault**: 0 none, 1 probe open, 2 probe shorted to GND, 3 probe shorted to VCC, 4 no answer (reads 0xFFFFFFFF, like a missing chip).

## ADS1115 sliders

- **Oil temp sender (ohms)**: with the firmware's default `bosch` preset, 243 = about 90 C (the default), 186 = 100 C,
  1175 = 40 C, 2500 = 20 C.
- **Fuel sender (ohms)**: with the default `240-33` preset, 240 = empty, 136 = half (the default), 33 = full. With
  `sender fuellevel 0-90`: 0 = empty, 45 = half, 90 = full.
- **Trans temp sender (ohms)**: with the firmware's default `gm` preset, 332 = about 80 C (the default), 177 = 100 C,
  667 = 60 C, 3520 = 20 C.
- **Fault**: 0 none, 1 oil sender open, 2 oil sender shorted, 3 fuel sender open, 4 fuel sender shorted,
  5 no answer (the chip does not acknowledge on I2C, like a missing board), 6 trans temp sender open, 7 trans temp sender shorted.

The model converts instantly and has no noise; real sender curves, ground offsets and noise get checked on the
real board.

### INA226 (12 V feed monitor)

- **Supply volts (V)**: 13.8 to start. 0 is a valid reading; above 36 V the firmware reports a fault on the volts.
- **Current (A)**: 1.5 to start. Above about 8.2 A the 10 mOhm shunt is past the chip's range, so the reading stops at 8.19 A and the firmware reports a fault on the amps.
- **Fault**: 0 none, 1 no answer (like a missing module), 2 a different chip answers at this address (set it before starting the simulator: the firmware checks the IDs only when it looks for the chip).

The model takes 141 ms for its first measurement, like the real chip with the firmware's settings. It has no noise or offset.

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

`ads1115.chip.c` uses no C library, so it builds with plain clang 18 and wasm-ld (no WASI sysroot):

```sh
clang --target=wasm32 -ffreestanding -nostdlib -isystem wokwi/chips \
  -Wl,--import-memory -Wl,--export-table -Wl,--no-entry -Wl,--allow-undefined \
  -Wall -Wextra -Werror -O2 -o wokwi/chips/ads1115.chip.wasm wokwi/chips/ads1115.chip.c
```

## BN-220 GPS model (Node F)

`bn220.chip.*` stands in for the Beitian BN-220 (on Node F, `wokwi/node_f/`). Pins GND, VCC, TX
and RX. Like the real receiver it starts at 9600 baud with one NMEA GGA sentence a second. It
answers each UBX CFG-PRT / CFG-RATE / CFG-MSG with an ACK, then follows them: CFG-PRT moves it to 115200 baud,
CFG-RATE sets the update rate, CFG-MSG turns NAV-PVT on. After that it sends a 92-byte UBX-NAV-PVT at the set
rate with a fixed position near Stuttgart and the time 2026-12-15 12:00:00 UTC plus simulation time. Wokwi's
chip UART can't change baud, so the model opens one UART at each speed on the same pins and uses one at a time.

Sliders: **Speed (km/h)**, **Heading (deg)**, **Satellites**, **Fix** (0 none, 2 = 2D, 3 = 3D) and **Fault**
(0 none, 1 silent, like an unplugged cable).

It does not cover real reception, accuracy changes, cold-start time or anything beyond the three CFG messages
Node F sends. It builds like `ads1115.chip.c` (plain clang, no sysroot):

```sh
clang --target=wasm32 -ffreestanding -nostdlib -isystem wokwi/chips \
  -Wl,--import-memory -Wl,--export-table -Wl,--no-entry -Wl,--allow-undefined \
  -Wall -Wextra -Werror -O2 -o wokwi/chips/bn220.chip.wasm wokwi/chips/bn220.chip.c
```
