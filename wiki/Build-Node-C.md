# Build Node C (security)

Node C is the security board: the remote immobilizer and, later, texting the car. The general steps and the buttons are on [[Building and Flashing|Building-and-Flashing]]. This page has the Node C details. What Node C does is on [[Security and GPS|Security-and-GPS]].

> **New board.** Node C now builds for the **LILYGO T-SIM7080G** (an ESP32-S3), with the pins agreed on 18 Dec 2026 ([[Pin Map|Pin-Map]]). The self-test (Step 1) passed on the real board on 24 Dec 2026. The LED sweep (Step 3) worked on the real strip the same day, using a test build with the brightness turned down. The normal build is still to be tried. Don't flash these envs onto the old T-SIM7000G.

## The board

- **LILYGO T-SIM7080G V1.0**: an ESP32-S3 with 16 MB flash and 8 MB extra memory, a cellular modem, and a power chip (the AXP2101) that switches the modem on.
- Flash and monitor through the **USB-C port marked USB**. Leave the micro-USB alone: that one is only for updating the modem itself.
- For bring-up: **LTE antenna on**, **no SIM card needed**, **no 18650 battery**, and nothing on the pins except the jumpers below.
- Cellular (texting) is not built yet, so nothing here needs a SIM.

## The envs

| Env | What it is | When |
|---|---|---|
| `node_c_bringup` | Full self-test | First, on every new board, after repairs, before the car |
| `node_c` | The real security firmware | After bring-up passes |
| `node_c_wokwi` | The real firmware for the simulator | Wokwi only |
| `node_c_bringup_wokwi` | Self-test for the simulator | Wokwi only |

## Step 1: bring-up (self-test)

**Set-up:** the bare board on USB, the LTE antenna clipped on, plus **three jumper wires**:

| From | To | What it tests |
|---|---|---|
| GPIO47 | GPIO48 | CAN (the controller hears itself) |
| GPIO17 | GPIO18 | Relay drive to relay feedback |
| GPIO11 | GPIO10 | The ignition pin to the 12 V monitor input |

Leave **IO9** (the shift-light data pin) unconnected: the self-test checks it is free. If you ran the self-test before 24 December, run it once more. The third jumper also moved that day: it used to be IO2 to IO1, but the board uses those two pins for its camera connector.

The board labels these pins IO47, IO48, IO17, IO18, IO11 and IO10 on its header. The two inputs (18 and 10) are tested through their jumper, not by pulling them up and down.

1. Env: **`env:node_c_bringup`**.
2. **✓** Build, then **→** Upload. If PlatformIO can't find the board, hold **BOOT** on the back, tap **RST**, release **BOOT**, then Upload again.
3. **🔌** Monitor, then press the board's reset button (**RST**).

It ends with a line that repeats:

```
[BRINGUP] NODE C RESULT: PASS ... 
```

A `[FAIL]` line names what to check. Usually it's one of the three jumpers. Two extra lines, `pmu` and `modem`, show that the power chip answers and that the modem wakes up and replies to `AT`.

## Step 2: the real firmware

1. Env: **`env:node_c`**.
2. **✓** Build, then **→** Upload.
3. **🔌** Monitor, then press reset.

Look for `Board check: PASS`. With no relay circuit connected you may see an immobilizer fault, `circuit live with key off`. That's expected on a bare board, and the relay stays off. Type **`help`** and press Enter for the commands, for example **`immob status`**.

## Step 3: the shift-light LEDs

Do this with everything **unpowered**, after the self-test has passed. You need your driver board (SN74AHCT125N, 330 Ω, capacitors, 2 A fuse).

1. Run a wire from the board's **IO9** to the driver board's data input, and one from **GND** to the driver board's ground.
2. Power the driver board and strip straight from the 5 V converter that the dash and the security board share, through the 2 A fuse. **Not from a pin on the security board.** The strip draws a little even when dark, so take the battery terminal off when you park.
3. Join all the grounds.
4. Upload **env:node_c**. The monitor should say `Shift light: started (28 LEDs on GPIO9)`. Type `leds test` to see one sweep.

The exact pin table is in `docs/node_c.md` ("Shift light").

## Bench mode and live mode

Like Node A, the code on `main` runs in **bench mode**: keep the GPIO47 to GPIO48 jumper on, and CAN talks to itself. For a real bus, set `kCanSelfTestLoopback` to `false` in `src/node_c/config.h`, take the jumper off and fit a 3.3 V transceiver (TX on GPIO47, RX on GPIO48, powered from the DC1 pin). Set it back to `true` before you commit anything.

## Things to know

- **No GPS on this board.** The GPS moved to its own node ([[GPS Node|GPS-Node]]), and the immobilizer doesn't need one: it goes by the key alone.
- **One 5 V source at a time.** Never plug a computer into the board's USB while the car's 5 V is connected to it.
- **It's bench firmware**, not for the car yet.
- **The immobilizer relay is safety-critical.** Bench-test the relay on its own before it goes anywhere near the car's wiring. The rules for what it may and may not do are on [[Security and GPS|Security-and-GPS]].
- **Secrets are typed in, never written down.** The hidden button's code is set over USB in the monitor (`button set`, then type the code on the next line). The texting passphrase will work the same way once the modem is built. Neither ever goes in the code or the wiki.
- In Wokwi the CAN check can report a warning instead of a pass. That's the simulator, not the board ([[Testing in Wokwi|Testing-in-Wokwi]], section 11).
