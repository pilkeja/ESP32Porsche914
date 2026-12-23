# Build Node B (dash)

Node B is the round dash screen. It only listens and displays: nothing it sends can affect the engine. The general steps and the buttons are on [[Building and Flashing|Building-and-Flashing]]. This page has the Node B details. What the screens show is on [[Dash Display|Dash-Display]].

## The board

- **Waveshare ESP32-S3-Touch-LCD-2.8C** (480x480 round touch screen).
- It has two USB-C sockets. **Always use the one marked UART.** Windows shows it as **USB-Enhanced-SERIAL CH343**.
- **Never plug anything into the other USB-C socket.** Its two wires are the same pins as **D−** and **D+** on the 12-pin header, which Node B uses for CAN.

## The envs

| Env | What it is | When |
|---|---|---|
| `node_b_bringup` | Full self-test, including the screen, touch and buzzer | First, on every new board, after repairs, before the car |
| `node_b` | The dash firmware | After bring-up passes |
| `node_b_render` | Draws every screen to picture files on the PC | Never flashed. GitHub does this on every pull request |

There's no Wokwi build: the simulator can't model this board.

## Step 1: bring-up (self-test)

**Set-up:** the bare board, USB-C in the **UART** socket, and **one jumper wire from D− to D+** on the 12-pin header (GPIO19 to GPIO20, the CAN pins).

1. Env: **`env:node_b_bringup`**.
2. **✓** Build, then **→** Upload.
3. **🔌** Monitor, then press the board's reset button.

Stay with the board, because some checks need you:

- **Look:** the screen fades in with red, green, blue and white bands.
- **Listen:** two short beeps.
- **Tap:** a yellow square appears in the middle. Tap it within 30 seconds.

The screen turns **green** for a pass or **red** for a fail, and the monitor repeats:

```
[BRINGUP] NODE B RESULT: PASS (with warnings) | ... | warnings: can_bus | ...
```

The `can_bus` warning is normal with no other node connected. On a green screen you can draw with a finger to test touch everywhere.

## Step 2: the dash firmware

1. Env: **`env:node_b`**. The first build takes a few minutes longer, because it downloads the graphics library.
2. **✓** Build, then **→** Upload.
3. **🔌** Monitor, then press reset.

You should see:

```
=== P914 Node B - dash v0.1.0 ...
Board check: PASS (9 pass, 0 warn, 0 fail, 0 skipped)
CAN: started (500000 bit/s, TX=GPIO19 RX=GPIO20, normal mode)
Dash running. ...
[DRAW] ... frames in 5 s, avg ... ms, max ... ms
[DASH] screen=Home engine node=not heard | CAN ...
```

Alone on the bench, every value shows grey dashes and an amber **ENGINE NODE LOST** banner. That's normal: the values come alive when Node A is on the same CAN bus.

## Step 3: the shift-light LEDs

The 28-LED strip needs a small level-shifter chip, because the board's output is 3.3 V and the strip wants 5 V. Do this with everything **unpowered**, and finish bring-up (step 1) first.

You need: the **SN74AHCT125N** chip, a **330 Ω** resistor, a **100 nF** capacitor (the tiny ceramic one), a **220 µF or bigger** electrolytic capacitor (the stripe on its side marks the minus leg), and a **5 V supply** (the buck converter), a 2 A fuse and 18 AWG wire for the strip feed.

1. Put the chip on the breadboard or solder it to the stripboard with the notch at the top-left. Pin 1 is top-left, pins count down the left side, then up the right (pin 14 is top-right).
2. Wires, one by one: board **IO0** to pin 2; pin 3 to the 330 Ω resistor, then the resistor to the strip's **DIN**; pins 1, 4, 5, 9, 10, 12, 13 and 7 all to **GND**; pin 14 to **+5 V**; the 100 nF capacitor across pin 14 and pin 7.
3. The strip's **+5V** goes to the 5 V supply, its **GND** to GND, with the big electrolytic across them (long leg to +5 V).
4. **Join the grounds**: 5 V supply GND, strip GND, chip GND and the board's GND pin all together. Forgetting this is the usual reason for flickering.
5. Flash `env:node_b` as in step 2. The monitor should say `Shift light: started (28 LEDs on GPIO0)`, and the strip runs a one-second fill sweep at start-up.

The exact pin table is in `docs/node_b_ui.md` ("Shift light wiring").

## The CAN connection

**On the bench alone:** keep the D− to D+ jumper on. The boot check needs it.

**With a transceiver:** take the jumper off and use a **3.3 V** module, such as an SN65HVD230 (chip marked **VP230**):

| Module pin | Node B |
|---|---|
| 3V3 / VCC | 3V3 on Node B |
| GND | GND on Node B |
| TX / CTX / D | D− (GPIO19) |
| RX / CRX / R | D+ (GPIO20) |

- Power the module from **Node B**, never from another node.
- Modules label TX and RX differently. If `can_loopback` fails, unplug, swap the D− and D+ wires, and try again.
- Don't use 5 V modules (TJA1050, MCP2551, ISO1050 boards on 5 V) straight onto D+: their RX output can put 5 V on GPIO20.
- Test each board alone with its module first, then join the boards: CANH to CANH, CANL to CANL, a ground wire between them, and a 120 Ω resistor at each end of the bus.

Node A must be in **live mode** to talk to the dash ([[Build Node A|Build-Node-A]]).

## Common problems

| What you see | Meaning |
|---|---|
| `[FAIL] can_loopback ... check the GPIO19-GPIO20 jumper or the transceiver` | No jumper, TX and RX swapped, the transceiver isn't powered, or something is plugged into the other USB-C socket |
| **BOOT CHECK FAILED** on the screen | The dash won't run. The monitor says which check failed, and every 5 seconds repeats `Fix the board, then re-run node_b_bringup` |
| `ENGINE NODE LOST` with Node A connected | Both boards pass alone but can't hear each other: check CANH/CANL, the ground wire, the 120 Ω resistors, Node A in live mode, and that both modules are 3.3 V parts |
| Nothing in the monitor | You're on the wrong USB-C socket: use the one marked UART |
