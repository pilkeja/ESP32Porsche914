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
[MEM] internal free=...KiB lowest=...KiB ...
[MOTION] g x=... y=... z=... (ok) | deg/s x=... y=... z=... (ok)
[DASH] screen=Home engine node=not heard | CAN ...
```

Alone on the bench, every value shows grey dashes and an amber **ENGINE NODE LOST** banner. That's normal: the values come alive when Node A is on the same CAN bus.

**Try the motion sensor:** the `[MOTION]` line repeats every 5 seconds.

1. Lay the board flat and still. One of the three g numbers reads close to 1.00 or -1.00, the other two close to 0, and the deg/s numbers stay near 0 (a few either way is normal).
2. Stand it on an edge. The 1.00 moves to another number.
3. Turn it steadily by hand as a line prints. A deg/s number jumps up.

`no reading (fault)` means the sensor stopped answering. The dash itself keeps working.

## The shift-light LEDs

The strip is **not** wired to the dash. The dash board's only spare pin has a capacitor on it that scrambles the LED signal, so the security board drives the strip: see [[Build Node C|Build-Node-C]]. The dash still has the on/off checkbox and brightness slider, and sends them over CAN.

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

## Updates over Wi-Fi

After one more USB upload with your signing key made, and `wifi pass set` typed in the monitor, this board can also be updated from Node A's Wi-Fi page: see [[Wi-Fi and Updates|Wi-Fi-and-Updates]]. `wifi status` and `ota status` show whether it's ready. Its Wi-Fi is off at all other times.

## Common problems

| What you see | Meaning |
|---|---|
| `[FAIL] can_loopback ... check the GPIO19-GPIO20 jumper or the transceiver` | No jumper, TX and RX swapped, the transceiver isn't powered, or something is plugged into the other USB-C socket |
| **BOOT CHECK FAILED** on the screen | The dash won't run. The monitor says which check failed, and every 5 seconds repeats `Fix the board, then re-run node_b_bringup` |
| `ENGINE NODE LOST` with Node A connected | Both boards pass alone but can't hear each other: check CANH/CANL, the ground wire, the 120 Ω resistors, Node A in live mode, and that both modules are 3.3 V parts |
| Nothing in the monitor | You're on the wrong USB-C socket: use the one marked UART |
