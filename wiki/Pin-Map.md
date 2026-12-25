# Pin map (Node A)

Node A is an ESP32-S3 DevKitC-1 with 16 MB flash and 8 MB PSRAM. In the code, every pin number lives in one file, `src/node_a/pins.h`, and the build refuses any pin that's on the off-limits list below.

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
| 12 / 13 | Thermocouple bus (SPI): 12 clock, 13 data from the chips | In use (M6) |
| 14 / 15 / 16 / 11 | Thermocouple chip selects: CHT1, CHT2, EGT1 (exhaust, cylinders 1&2) and EGT2 (cylinders 3&4, on pin 11, which was free because these chips only send and never receive anything from the board) | In use (M6), EGT2 built |
| 17 / 18 | I2C bus (17 data, 18 clock) for the ADS1115 converter that reads oil temperature, fuel level and transmission temperature, the BME280 air sensor, the INA226 supply monitor, and the expander chip that keeps the telemetry power on after key-off | In use (M5, M11) |
| 39 / 40 / 41 / 42 | SD card (its own SPI bus): 39 clock, 40 data to the card, 41 data from the card, 42 chip select | In use (M4) |
| 47 | Ignition on/off sense (through an optocoupler), so the logger closes its file at key-off and garage Wi-Fi knows the key is off | Built (M11), wiring with the power board |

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

## The board itself

![The Node A board](https://raw.githubusercontent.com/pilkeja/esp32porsche914/main/docs/graphics/node-a-board.jpeg)

Node A and Node E use this board. A few things to know when you handle it:

- **Two USB-C sockets.** Use the one marked **UART** (or COM; the label is often on the back) to load firmware and watch the messages. The other socket can load firmware too, but our firmware doesn't print anything on it.
- **Two buttons.** RST restarts the board. If loading firmware fails, hold BOOT, tap RST, then let go of BOOT, and try again.
- **Leave the little solder jumpers alone.** The "RGB" one turns on the colour LED, which we don't use, and "IN-OUT" is for plugging USB devices into the board, which we don't do either.
- **In the car** the board gets 5 V from the car's power converter on the 5Vin pin, not from USB.
On a real Node A board, the self-test needs one jumper from GPIO 4 to GPIO 5 (or a CAN transceiver) so the board can hear its own CAN messages. If that CAN check fails, the self-test also tries the two pins as plain on/off pins and says whether they reach each other. That tells a loose jumper or a bad solder joint apart from a real CAN fault.

## In the simulator

In Wokwi, a jumper wire connects GPIO 4 to GPIO 5 so Node A hears its own CAN messages, and a clock generator on GPIO 21 pretends to be the ignition at 100 pulses per second, which reads as 3000 RPM. A slider on each analog pin (1, 2, 6, 7, 8, 9, 10) stands in for each sensor, three pretend MAX31855 chips on the thermocouple bus stand in for the CHT and EGT probes, and a pretend microSD card sits on GPIO 39-42.

# Pin map (Node C)

> **Node C is now built for the T-SIM7080G (an ESP32-S3)**, with the pins agreed on 18 Dec 2026. They are in the first table below. The second table is the first board's plan, kept only for reference: that board is retired. The GPS pins are gone: the BN-220 moved to the [[GPS Node|GPS-Node]].

## Node C on the T-SIM7080G

| GPIO | Connected to |
|---|---|
| 47 / 48 | CAN transmit / receive |
| 17 | Kill relay driver (off at start-up, with a pull-down resistor) |
| 18 | Relay feedback: is the ignition circuit really live? |
| 11 | Ignition key on/off (can also wake the board from sleep) |
| 10 | Car 12 V monitor |
| 21 | Hidden release button |
| 14 | Spare, for a status LED |
| 4, 5, 41 | The modem (serial and power key). Checked on the bench |
| 15, 7 | The power chip (I2C). Checked on the bench |
| 38-40 | microSD card, unused |

The board also wires 3, 6 and 42 itself. We avoid the start-up pins (0, 3, 45, 46), the memory pins (35-37) and the console pins (43, 44). The camera connector shares most of the header pins, so don't fit a camera. IO1 and IO2 can't be used at all: the board has pull-up resistors on them for the camera. The ignition and 12 V inputs were moved off them on 24 December. The DC1 header pin measured 3.3 V, so it powers the CAN module. Its pins live in `src/node_c/pins.h`. Details and the open checks are in `docs/node_c.md`.

For the self-test on a bare board, three jumper wires connect 47 to 48, 17 to 18 and 11 to 10.

**IO9** carries the shift-light LED data to the driver board (added 24 December).

## Node C on the first board (T-SIM7000G, retired)

The first Node C board was the LILYGO T-SIM7000G, which has a classic ESP32 (not the S3) and the cellular modem on the same board. Steps 1 to 3 were built on it, and it is no longer in the code. Several pins were already wired on that board, so ours fitted around them. **None of this applies to the current board.**

| GPIO | Was connected to | On the retired board |
|---|---|---|
| 21 / 22 | CAN receive / transmit | Used in step 1 |
| 19 / 32 | Old GPS pins from the first security board. Retired: the BN-220 now belongs to Node F (see [[GPS Node\|GPS-Node]]) | Moved |
| 23 | Kill relay driver (off at start-up, with a pull-down resistor) | Used in step 3: on only to block a restart |
| 34 | Relay feedback: is the ignition circuit really live? | Used in step 3 |
| 33 | Ignition key on/off | Used in step 3 |
| 18 | Hidden release button | Used in step 3 |
| 39 | Car 12 V monitor | Was planned for step 4; not built on this board |
| 4, 25, 26, 27 | The modem (power key, sleep, serial) | Wired on the board |
| 2, 13, 14, 15 | microSD card | Wired on the board, unused |
| 12 | Blue LED | Wired on the board |

Off-limits on that board: 1 and 3 (USB serial), 6-11 (flash), 16 and 17 (PSRAM), and the start-up pins 0, 2, 5, 12, 15 (the board already uses 2, 12 and 15). Pins 34-39 could only read, never drive.

Its self-test used three jumper wires on a bare board: 22 to 21, 23 to 34 and 32 to 39.
In Wokwi, a jumper wire connects GPIO 4 to GPIO 5 so Node A hears its own CAN messages, and a clock generator on GPIO 21 pretends to be the ignition at 100 pulses per second, which reads as 3000 RPM. A slider on each analog pin (1, 2, 6, 7, 8, 9, 10) stands in for each sensor, and three pretend MAX31855 chips on the thermocouple bus stand in for the CHT and EGT probes.

# Pin map (Node B, dash)

Node B is the Waveshare ESP32-S3-Touch-LCD-2.8C: the round touch screen and the ESP32-S3 come on one board. The screen, touch panel and memory card use almost every pin, so only two are ours, all on the board's 12-pin header. Its pins live in `src/node_b/pins.h`; the board check is in `docs/node_b_ui.md`.

| GPIO | Header label | Connected to |
|---|---|---|
| 19 / 20 | D- / D+ | CAN transmit / receive (to the CAN transceiver) |
| 0 | IO0 | Not used: the BOOT button and a capacitor. Leave it unwired |
| 15 / 7 | SDA / SCL | The board's own chips: touch, I/O expander, clock, motion sensor |

GPIO 19 and 20 are also the chip's own USB port, the USB-C socket that is *not* marked UART. Because Node B uses them for CAN, always plug the cable into the **UART** socket to flash it or watch its messages, and never use the other one.

For the Node B self-test, one jumper wire on the 12-pin header connects D- (19) to D+ (20).

# Pin map (Node E, knock)

Node E is the same kind of board as Node A, and it reuses pins Node A's plan already has, so the same bring-up self-test checks it. The knock chip runs on 5 V, so its wires go through a small level-shifter chip (and a resistor divider on the one coming back), because 5 V would damage the ESP32.

| GPIO | Connected to |
|---|---|
| 4 / 5 | CAN transmit / receive |
| 21 | Spark signal from the ignition (same circuit as Node A's RPM input) |
| 11 / 12 / 13 | Knock chip data bus (SPI): 11 data to the chip, 12 clock, 13 data from the chip |
| 14 | Knock chip select |
| 15 | Knock chip "listen now" line (INT/HOLD) |
| 16 | 8 MHz clock for the knock chip |

# Pin map (Node F, GPS)

Node F is the same kind of board as Node A, with its own short list. Details are on [[GPS Node|GPS-Node]].

| GPIO | Connected to |
|---|---|
| 4 / 5 | CAN transmit / receive |
| 17 | GPS data in (from the BN-220's TX) |
| 18 | GPS setup out (to the BN-220's RX) |
