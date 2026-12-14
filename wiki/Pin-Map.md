# Pin map (Node A)

Node A is an ESP32-S3 DevKitC-1 with 16 MB flash and 8 MB PSRAM. In the code, every pin number lives in one file, `src/pins.h`, and the build refuses any pin that's on the off-limits list below.

## Pins in use or planned

| GPIO | Connected to | Status |
|---|---|---|
| 4 / 5 | CAN transmit / receive (to the transceiver) | In use |
| 21 | RPM signal from the ignition | In use |
| 1 | Oil pressure | In use (M3) |
| 2 | Fuel pressure | In use (M3) |
| 6 | Wideband air/fuel ratio | In use (M3) |
| 7 | Manifold pressure (MAP) | In use (M3) |
| 8 | Throttle position (TPS) | In use (M3) |
| 9 | Battery voltage | In use (M3) |
| 10 | 5 V sensor supply check | In use (M3) |
| 11 / 12 / 13 | Thermocouple bus (SPI): 12 clock, 13 data from the chips, 11 kept for the bus | In use (M6) |
| 14 / 15 / 16 | Thermocouple chip selects: CHT1, CHT2, EGT1 | In use (M6) |
| 17 / 18 | I2C bus (17 data, 18 clock) for the ADS1115 converter that reads oil temperature and fuel level | In use (M5) |
| 39 / 40 / 41 / 42 | SD card (its own SPI bus): 39 clock, 40 data to the card, 41 data from the card, 42 chip select | In use (M4) |
| 47 | Ignition on/off sense, so the logger can close its files | Planned (later) |

The analog sensors all use pins 1-10 because those are the pins whose analog converter keeps working when Wi-Fi is on. Each 0-5 V sender goes through a resistor divider so the pin never sees more than about 2.9 V.

## Off limits

These pins are wired to something on the module itself, so we never use them:

| GPIO | Why |
|---|---|
| 0, 3, 45, 46 | Control how the chip boots |
| 19, 20 | USB |
| 26-32 | Internal flash memory |
| 33-37 | Internal PSRAM |
| 43, 44 | Serial console |
| 38, 48 | The on-board RGB LED (avoid) |

This plan uses every free pin, so any extra inputs later will go on I2C or SPI expander chips.

## In the simulator

In Wokwi, a jumper wire connects GPIO 4 to GPIO 5 so Node A hears its own CAN messages, and a clock generator on GPIO 21 pretends to be the ignition at 100 pulses per second, which reads as 3000 RPM. A slider on each analog pin (1, 2, 6, 7, 8, 9, 10) stands in for each sensor, three pretend MAX31855 chips on the thermocouple bus stand in for the CHT and EGT probes, and a pretend microSD card sits on GPIO 39-42.
