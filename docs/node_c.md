# Node C: security board, cellular and remote immobilizer (spec)

**Status: approved by James on 2026-12-14; reworked 2026-12-16** (see [The 2026-12-16 rework](#the-2026-12-16-rework)). C1 and C5 are his own picks; every other choice takes the recommendation below. Two items are information still to come, not design: C6 (the allowed phone numbers, entered on the device) and C12 (SIM and carrier, needed before the modem step). This file is the source of truth for Node C, the same way [node_b_ui.md](node_b_ui.md) is for the dash.

Node C is a stand-alone security board in its own hidden module on the shared CAN bus. It owns the cellular modem and the remote immobilizer. Since the rework it no longer owns the telemetry GPS: the BN-220 moved to its own GPS node, Node F ([node_f_gps.md](node_f_gps.md)). The system design is in [architecture.md](architecture.md); the CAN layouts are in [can_map.md](can_map.md); the coding rules are in [../CLAUDE.md](../CLAUDE.md).

## The 2026-12-16 rework

James decided on 2026-12-16:

1. **Board swap.** The security board is a **LILYGO T-SIM7080G** (ESP32-S3 with a SIMCom SIM7080G modem and its own GNSS), not the T-SIM7000G that steps 1 to 3 were built for.
2. **The BN-220 leaves Node C.** It is the telemetry GPS (dash MPH, logging, clock) and lives on a new small GPS node, Node F ([node_f_gps.md](node_f_gps.md)).
3. **Stationary rule = key-off timer only.** Node C judges "the car is stationary" from its own ignition input alone: the key has been off for at least 2 minutes. The SIM7080G's own GNSS is used only for `LOCATE` and the parked position, never for the block, and Node C uses no speed from CAN.

Why the GNSS can't judge "stationary": LilyGO's README states that the SIM7080G cannot use the cellular network and GNSS positioning at the same time, and any GNSS needs seconds to minutes for a fix after it starts, while the immobilizer must decide within 100 ms of key-on.

What already exists and what changes:

| Built part | After the rework |
|---|---|
| Step 1: envs, bring-up, boot check, heartbeat (classic ESP32, T-SIM7000G pins) | Redone for the ESP32-S3 and the T-SIM7080G pins, after James's schematic check |
| Step 2: BN-220 driver, 0x050 / 0x300 / 0x301 | Moves to Node F unchanged in its logic (`lib/p914_gps`, `gps_receiver`) |
| Step 3: immobilizer logic, relay, inputs, button, console | Kept. Only the stationary condition changes (timer instead of GPS speed), and the state goes out in a new frame 0x310 instead of 0x301 |
| Step 4 (not built): modem and SMS | Written for the SIM7080G: LTE-M / NB-IoT only, power through the AXP2101 power chip, GNSS shared with the modem |

## What is already decided

| Topic | Decision | Where |
|---|---|---|
| Kill behaviour | Immobilizer only: block a restart at a fresh key-on after the key was off long enough. Never stop a moving car | architecture.md decision 1 |
| Node C failure | The car still runs: relay de-energized = normal | architecture.md decision 2 |
| Who decides | The immobilizer is decided locally on Node C. Nothing received over CAN may cut ignition or fuel | architecture.md, CLAUDE.md |
| SMS security | Sender numbers can be spoofed, so commands need a changing code, a confirmation reply, and a lockout after 3 bad codes. James chose a fixed passphrase (C5, 2026-12-14), so the changing element is the confirmation number Node C sends back | architecture.md, C5 below |
| GPS | The BN-220 telemetry GPS is on Node F (rework 2026-12-16). Node C has only the SIM7080G's own GNSS, used for `LOCATE` and the parked position | [node_f_gps.md](node_f_gps.md) |
| CAN frames | 0x310 security status and 0x703; 0x050 / 0x300 / 0x301 moved to Node F (protocol 11) | can_map.md, [CAN on Node C](#can-on-node-c) |
| Dash | Shows the immobilizer as a shield icon; it can never arm, disarm or trigger it | node_b_ui.md |

## Hardware

### Board: LILYGO T-SIM7080G (ESP32-S3)

Facts from the [LilyGO README](https://github.com/Xinyuan-LilyGO/LilyGo-T-SIM7080G); every pin here is **to be confirmed on the schematic** of James's board before the pin plan is written:

- **ESP32-S3** with Octal PSRAM (GPIO 35-37 are not usable), the same chip family as Nodes A, B and E. The bring-up firmware confirms the real flash and PSRAM sizes.
- **SIMCom SIM7080G** modem: LTE Cat-M1 and NB-IoT only. **No 2G, 3G or 4G fallback.** The SIM and carrier must support SMS on Cat-M1 (choice C12).
- **The modem can't use the cellular network and GNSS at the same time.** GNSS use pauses the cellular link (incoming texts wait at the network and arrive after the pause).
- **AXP2101 power chip** (I2C SDA 15, SCL 7, IRQ 6) switches the modem and other rails, charges an 18650, and takes a solar input. Modem power key on GPIO 41.
- Modem UART: GPIO 4 (ESP RX) / 5 (ESP TX), RI on GPIO 3 (a strapping pin), DTR on GPIO 42.
- microSD: CMD 39, CLK 38, DATA 40. A camera connector shares many pins; without a camera those pins are free.
- USB-C for flashing and the console; a separate micro-USB is for SIM7080G firmware updates.
- The external 5 V input is a pad on the PMU version, not a fitted pin.

**Schematic checks for James** (before the pin plan):

1. The board name and version printed on the PCB, and whether a camera connector is fitted.
2. The modem, power-chip and SD pins listed above.
3. Which header pins are really free for: CAN RX and TX, relay drive, relay feedback, ignition sense, hidden button, and the car 12 V monitor (an ADC1 pin, GPIO 1-10).
4. Which AXP2101 rails feed the modem, the GNSS antenna and the 3.3 V header pin.
5. Where an external 5 V feed can go, and whether the board runs with no 18650 fitted.
6. Whether the USB-C port is the ESP32-S3's native USB (GPIO 19/20) or a USB-serial chip.

### GNSS

The SIM7080G's own GNSS, with its antenna on the board's GPS connector. Used only for `LOCATE` replies and the parked position (see [GNSS use on Node C](#gnss-use-on-node-c)). The BN-220 is on Node F.

### Relay and inputs (to build, all opto-isolated from the 12 V side)

- **Kill relay:** automotive changeover relay (30/40 A class). The circuit to interrupt goes through its **normally-closed** contact (30 to 87a), so with the coil off the car runs normally. Node C switches the coil through an optocoupler and a low-side MOSFET, with a flyback diode across the coil. The coil is fed from the **switched ignition** line (choice C2), so it can draw current only while the key is on.
- **Relay feedback:** an opto senses voltage on the load side of the relay contact. With the key on, it tells Node C whether the circuit is actually live, so a welded contact, a broken coil wire or a blown fuse shows up as an immobilizer fault.
- **Ignition sense:** opto on the switched ignition line (key on / key off). This is what triggers the block, and it wakes Node C from sleep.
- **Car 12 V monitor:** divider plus clamp into an ADC1 pin, for the low-battery rule (choice C13).
- **Hidden release button** (choice C10): a momentary button, hidden in the cabin, for releasing the block without phone signal.
- **CAN transceiver:** SN65HVD230 (3.3 V), same as the other nodes.

### Power

Node C and the dash share one 12 V to 5 V step-down converter (40 V-rated input) on the permanent, fused 12 V feed (James, 2026-12-25; [supply_board.md](supply_board.md)). Its 5 V enters Node C at the USB-C port or the VBUS pad, so the AXP2101 power chip sees it as VBUS, charges the cell from it and tells the firmware when it goes. A 3500 mAh 18650 cell on the board carries Node C through cranking and while the battery terminal is open.

**Never plug a computer into Node C's USB-C port while the car's 5 V is connected to the same VBUS:** the two supplies would feed each other. Disconnect the car's 5 V first.

**Lithium cell in a hot car:** summer temperatures in a parked car can be outside what lithium cells tolerate. Check the temperature rating of the cell before fitting it, keep it out of direct sun and away from heater outlets, and check it now and then for swelling. Not yet tested on the bench: that the board rides through a cranking dip on the battery without a reset.

### Pin plan (agreed by James, 2026-12-18)

The T-SIM7000G pin plan (classic ESP32) is retired with the board swap. This plan is for the T-SIM7080G V1.0 and was agreed on 2026-12-18 from the header labels on James's own board (photos of both sides) and his bench probe (`AXP2101` answered on I2C 15 / 7, the modem answered `AT` on 4 / 5, PWRKEY 41 powered it; the cellular side is untested until the SIM arrives). It follows the ESP32-S3 rules in CLAUDE.md, with a Node C exception for the pins the board itself wires (RI on strapping pin 3, for example), the same way Node B has one.

**Header pins on this board** (labels as printed; left and right as seen from the component side with the antenna sockets at the bottom): left IO17, IO18, IO8, IO3, IO46, IO9-IO14, GND; right DC1, IO1, IO2, TXD, RXD, IO37, IO36, IO35, IO0, IO45, IO48, IO47, IO21, GND, VSYS; the back also marks IO16 and a 4-pin JST (GND, DC1, TXD, RXD) that is the console UART. A camera connector is fitted.

**Wired on the board (avoid):**

| GPIO | Used by | Status |
|---|---|---|
| 4 / 5 | Modem UART (ESP RX / ESP TX) | Bench probe: works |
| 15 / 7 (6) | AXP2101 I2C SDA / SCL (and its interrupt) | Bench probe: works (6 from the README) |
| 41 | Modem PWRKEY | Bench probe: works |
| 3, 42 | Modem RI, DTR | README, unchecked. 3 is a strapping pin |
| 38 / 39 / 40 | microSD | README, unchecked |
| 0, 3, 45, 46 | Strapping | Avoid |
| 35, 36, 37 | Octal PSRAM (on the header, not usable) | Avoid |
| 43 / 44 | Console UART (labelled TXD / RXD, and the JST) | Avoid |
| 19 / 20 | Native USB | Not on the header |
| 1 / 2 | Camera I2C (SCL / SDA), each with a 2k pull-up (R12, R14) to the AXP2101 rail ALDO2 | Schematic; bench 2026-12-24: stuck high with no camera fitted. Avoid |
| 8-14, 16, 17, 18, 21, 47, 48 | Shared with the camera connector. Free while no camera is fitted | Schematic: no pull-ups on these |

**Node C's pins:**

| Use | GPIO | Why this pin |
|---|---|---|
| CAN TX | 47 | Any pin works for CAN. 47 / 48 are adjacent and near GND |
| CAN RX | 48 | As above |
| Kill relay drive | 17 | Plain output. Needs the external 10k pull-down so the relay is off during reset |
| Relay feedback | 18 | Next to 17, so the bring-up jumper is short |
| Ignition sense | 11 | RTC pin, so it can wake Node C from sleep (the spec requires this) |
| Car 12 V monitor | 10 | ADC1 (1-10), as the spec requires. Next to 11, so the bring-up jumper is short |
| Hidden release button | 21 | Next to GND, so a button to ground is easy |
| Status LED (optional) | 14 | Spare |
| Shift light data | 9 | Unused header pin (shared with the empty camera connector), in the bring-up pull test |

**Moved 2026-12-24 (agreed by James):** ignition sense and the 12 V monitor were on 2 and 1. The first bring-up on the real board failed with GPIO 2 stuck high, also with the jumper off. LILYGO's schematic (V1.0, sheet 1) shows why: 1 and 2 are the camera's I2C lines with 2k pull-ups. They would swamp the 12 V divider and tie the ignition input to the camera supply.

**Bring-up jumpers** (a bare board): 47 to 48 (CAN loopback), 17 to 18 (relay drive to feedback), 11 to 10 (ignition pin driven as an output, so the 12 V monitor input can be checked). Every new GPIO goes in Node C's `kBringUpGpioPins` (and `kBringUpAdcPins` for the 12 V monitor) so bring-up tests it.

**Confirmed 2026-12-18 (James, multimeter, board on USB):** the DC1 header pin reads 3.3 V against GND, so it is the 3.3 V source for the CAN module.

**Still to confirm (the pin check is the first thing to run on the real board):**

1. **Pin check.** `node_c_bringup` version 3 or later does this: its pull, short and jumper tests catch a pin that is tied to something on the board. Passing means each pin behaves as a plain GPIO with nothing fitted.
2. **Board supply from the car.** 5 V goes in at the USB-C port or the VBUS pad, not VSYS: only VBUS tells the power chip that car power is there.
3. **Camera pins (read from the schematic 2026-12-24).** Only 1 and 2 have pull-ups. Node C's other header pins are camera signals too, so no camera can be fitted.

The GPS UART pins from the old plan are not needed (the BN-220 is on Node F). `src/node_c/pins.h` holds this plan (built in step 6, see [Step 6 as built](#step-6-as-built)).

## Shift light

Node C drives the dash's 28-LED shift light strip (decided 2026-12-24: the dash board has no pin that can). What the strip shows and the driver's settings are in [node_b_ui.md](node_b_ui.md) "Shift light"; the 0x400 frame is in [can_map.md](can_map.md). This is display only: it never affects the immobilizer, whose task has a much higher priority.

A WS2812B strip run from 5 V wants a data "high" of at least 3.5 V, so GPIO 9 goes through one gate of a **SN74AHCT125N** (DIP-14, powered from 5 V, accepts 3.3 V inputs).

| From | To |
| --- | --- |
| Node C header **IO9** | 74AHCT125 pin 2 (1A) |
| Node C **GND** | driver board GND (star ground) |
| 74AHCT125 pin 3 (1Y) | 330 ohm resistor, then strip **DIN** |
| 74AHCT125 pin 1 (1OE, active low) | GND |
| 74AHCT125 pin 14 (VCC) | +5 V, with a 100 nF ceramic capacitor from pin 14 to pin 7 right at the chip |
| 74AHCT125 pin 7 (GND) | GND |
| Unused gates: pins 4, 10, 13 (OE) and 5, 9, 12 (A inputs) | GND (inputs must never float) |
| Strip **+5V** | +5 V straight from the shared buck converter, with a 220 uF or larger electrolytic (16 V or more) across strip +5V and GND |
| Strip **GND** | GND |

- **Supply:** the driver board and strip take their 5 V straight from the shared buck converter, through their own 2 A fuse, never from a pin of the Node C board. With the battery terminal open the strip has no power, and Node C's cell cannot feed it. With the terminal closed the strip is always powered, also with the car parked: dark LEDs still draw a little (about 1 mA each is typical, so roughly 30 mA; not measured). Leave the terminal open when parked, or put a switch in the strip's +5 V.
- Connect to the strip end marked **DIN**. The firmware caps the strip at 2 A, so fuse the +5 V feed at 2 A with 18 AWG wire.
- Bring-up (`node_c_bringup`) pull-tests GPIO 9, which also checks that nothing on the board is tied to it.

Firmware: `src/node_c/shift_light_task.*` renders `dash::ShiftRemote` (`lib/p914_dash`, native tests) every 10 ms and `shift_leds.*` sends it with one RMT channel. It starts only after a passed board check. `leds test` on the USB console plays one sweep without a dash.

**Bench test passed 2026-12-24:** the sweep ran correctly on the real strip through the driver board, from a fused 5 V supply, with a temporary build capped at 300 mA (`max_current_ma`). Later that day the strip also followed RPM from Node A over CAN, matching the dash's dial through full sweeps from the bench RPM generator (same 300 mA cap). Not yet tried: the normal 2 A cap, and the alert flash from the dash.

With no relay circuit fitted, GPIO 18 floats (it relies on its external pull-up), so the console can show the fault "circuit live with key off". The relay stays off.

## Power while parked

Node C keeps working without car power, on its own cell. "Car power" is the 5 V on VBUS, read from the power chip once a second.

| Situation | What Node C does |
|---|---|
| Car power present | Always awake. All timers below are cleared |
| Car power gone (for 10 s, so a cranking dip does not count) | Awake for 6 h on the cell |
| After those 6 h | Asleep, awake every 3 h, for 24 h. Awake at least 5 min each time |
| 30 h after losing car power | Sends a last position, then switches off |
| Cell under 3.6 V for 1 min | Sends a last position, then switches off early |
| Tracking (below), car stopped | Asleep, awake every 3 h to send a position, with no time limit. Off only when the cell is under 3.4 V for 1 min |
| Any text received | Awake for at least 10 min more |
| Key on, or off for less than 2 min | Never asleep and never switched off |
| Power chip not readable | Counts as car power present: Node C stays awake |

- **Waking:** the key (GPIO 11), car power returning (the power chip's interrupt, GPIO 6) or the timer. Texts sent while it sleeps wait at the network and are answered at the next wake.
- **Switched off:** only car power returning starts it again. That start is not reported as a loss of power.
- **The last position** is tried once (up to 90 s for a fix, then up to 3 tries to send it), so a place without signal cannot empty the cell.
- **Kept through a sleep:** the timers, tracking, an unsent position, waiting alerts, the lockouts and the hourly limits. Tracking and the power timers are also in NVS, so a restart keeps them.
- **CAN:** on the cell, Node C stops sending 10 s after it last heard another node.
- **Files:** the rules are in `lib/p914_standby` (`power_plan`, `tracker`; native tests in `test/test_node_c_standby`), the sleep itself in `src/node_c/node_sleep.*`, run by the remote task. All times are in `config.h`.
- **Console:** `power` shows car power, the cell, tracking and a log of the last 24 events. The log survives a sleep and a reset, not a switch-off. `power test on` uses minutes instead of hours until the next restart, for the bench.

**Tested on the board (James, 2026-12-25):** sleep and all three wakes, the switch-off and the start when car power returns. **Not yet tested:** the cell limits, and how long the 3500 mAh cell really lasts.

## How the immobilizer works

### Modes

| Mode | What it means | `immobilizer_state` (0x310) | Dash shield |
|---|---|---|---|
| Disarmed | Security off (workshop, valet, development). KILL is refused. The relay never energizes | 0 | Grey outline |
| Armed | Security on. A confirmed KILL from an allowed phone with the passphrase can block the car | 1 | Green tick (amber "!" if no cell link) |
| Block pending (new) | A KILL was accepted, but the car is running or moving. Nothing happens to the engine. The block starts at the next safe moment | 4 (protocol 6, see [CAN changes](#can-changes)) | Red lock with "!" |
| Immobilized | The restart is blocked: the relay opens the ignition circuit whenever the key is on | 2 | Red lock |
| Fault | Relay feedback disagrees with the command, or the board check failed. The relay is held off, so the car runs | 3 | Amber "!" |

The mode is saved in NVS whenever it changes, so a reset or power cut does not lose it. After a reboot, the saved mode is restored, and a saved block (Immobilized or Block pending) applies from the first key-on.

### The one rule that matters: when the relay may energize

The relay energizes only when **all** of these are true:

1. The mode is Immobilized (or Block pending, and the next two conditions have just become true).
2. **The engine cannot be running, judged locally on Node C:** the key went from off to on (a fresh key-on). With the key off, a carburetted engine with a PerTronix ignition cannot run, so a fresh key-on means the engine is stopped. This needs no CAN data at all.
3. **The car is stationary, judged locally on Node C:** the key has been off for at least 2 minutes before this key-on (choice C4, reworked 2026-12-16: key-off timer only). A car cannot be driven with the key off, and a restart while still rolling (key turned off and on again while coasting) happens well within 2 minutes. No GPS and no CAN data are used. Also stationary: **the relay has held the circuit open at every key-on since the last block**, so the engine has had no chance to run. A block that was saved before a restart needs no new wait either: it applies from the first key-on after power-up, restart or sleep.

The block then holds for as long as the key stays on. The relay drops out when the key goes off (its coil is fed from the key), and Node C energizes it again at the next fresh key-on. Node C has 100 ms from key-on to open the circuit, well before a person can turn the key on to the start position.

What the relay never does:

- It never energizes while the key is on and was already on when the block was accepted. **A running engine is never cut**, whatever the GPS says. Block pending waits for the key to go off.
- It never energizes because of anything on CAN. RPM from Node A is not needed for the rule above. (Choice C3 offers an optional extra case that uses it only as an extra condition, never as a trigger.)
- It never energizes in Disarmed or Fault mode, or while the boot check has failed.

### Releasing the block

Release always makes the car drivable, so it is always allowed at once, whatever the speed: the relay de-energizes and the mode returns to Armed. Ways to release:

- **SMS** `RELEASE <passphrase>` from an allowed number, then the YES reply.
- **Hidden button** (choice C10): with the key on, press a short tap code (for example 4 digits as groups of taps). 3 wrong codes lock the button out for 15 minutes and send an SMS alert.
- **USB console** on the bench (`immob release`), for development.

### As built (steps 3 and 5)

James tested the immobilizer on the board on 2026-12-25 and it worked.

The rule above lives in `lib/p914_immob` (native tests in `test/test_node_c_immob`); `src/node_c/immobilizer_task.*` runs it every 10 ms and drives the relay. Details the build settled:

- **Inputs:** ignition sense GPIO 11 and relay feedback GPIO 18 are opto outputs, low = voltage present. The button on GPIO 21 is low when pressed. The ignition input is debounced for 20 ms, so the relay is on about 30 ms after key-on.
- **Boot:** the key state counts only after a steady 20 ms reading. A key that is already on after a restart is never a fresh key-on, so a restart while the engine runs never blocks it. If the key is off, a saved block applies from the next key-on.
- **Wake from sleep:** Node C sleeps only with the key off, so a key that is on when it wakes was just turned on and counts as a fresh key-on. The relay then follows the same rule.
- **Stationary:** the key-off time is measured from the moment Node C sees the key go off, or from boot if it is off then. A sleep counts as key-off time. A new KILL after a restart waits for the 2 minutes as usual.
- **KILL:** with the key off for 2 minutes, KILL goes straight to Immobilized; otherwise Block pending. Block pending becomes Immobilized when the key has been off for 2 minutes. During a fault the command is saved the same way, but the reply and the console say FAULT and that the car is not blocked: the relay stays off until the fault is fixed and cleared.
- **Immobilized:** blocks at every fresh key-on that meets rule 3. A key-on that does not is reported on the console.
- **Relay feedback:** expected "live" exactly when the key is on and the relay off. After 300 ms of settling, a disagreement lasting 500 ms is a fault: relay off, 0x310 mode 3, heartbeat degraded. Three kinds are reported: relay on but circuit live (welded contact, coil wire), key on but circuit dead (fuse, wiring), live with the key off (ignition sense or feedback wiring). The fault stays until `immob clear` or a reboot; after `clear` the relay waits for the next key-on that meets rule 3. The saved mode is kept through a fault.
- **NVS:** the mode (`immob_mode`) is written on every change, after the relay has been driven. An empty NVS starts Disarmed. The NVS handle is opened once at boot and stays open.
- **Hidden button tap code:** 4 digits, each 1 to 9 taps; a pause of 1 s ends a digit, a pause of 6 s throws away an unfinished entry, more than 9 taps makes the digit wrong. It works only with the key on. A right code releases the block (mode Armed). 3 wrong codes lock the button for 15 minutes. The code is set on USB with `button set` (asked on the next line, not echoed) and kept only as a salted SHA-256 hash (`btn_code`: 16 random salt bytes from `esp_fill_random` plus the hash); `button clear` removes it. No code set = the button does nothing.
- **USB console:** `help`, `immob status | arm | disarm | kill | release | clear`, `button set | clear`. Anyone with USB access can also re-flash the board, so the console needs no passphrase.
- **Alerts** (choice C11) print on the console as `[IMMOB] ALERT: ...` and go to the allowed numbers by SMS (step 7): restart blocked, key on while Armed (at most every 10 minutes), fault, button lockout, boot after a power loss while not Disarmed. A change of the passphrase or numbers has its own notice, see [Modem and texting](#modem-and-texting).
- **0x310:** mode bits from the immobilizer (fault overrides as 3); bit 7 is set while the modem is registered on the network, otherwise the dash shows Armed as amber "no link".
- `lib/p914_auth` holds SHA-256, salted secret records with a constant-time check, the lockout counter and the SMS rules (`sms_gate`).

### Modem and texting

Built 2026-12-25 **without a SIM card, so nothing that needs the network has been tried**: registration, receiving and sending texts, the AT+CMGS exchange and alerts by SMS. The command rules are unit tested, and the console command `sms <number> <text>` runs a pretend message through them on the board: replies are printed, not sent, but the commands are real and move the relay.

- **Files:** `src/node_c/sim_modem.*` (AT commands on UART1), `src/node_c/remote_task.*` (one low-priority task: modem, texts, alerts, position, battery), `lib/p914_modem` (answer parsing, map link, low-battery rule, send limit).
- **Modem:** powered as in the bring-up. Text mode, `IRA` character set, LTE-M only (`AT+CNMP=38`, `AT+CMNB=1`). Every time Node C connects to the modem it first switches the GNSS off and the radio on (`AT+CGNSPWR=0`, `AT+CFUN=1`), because the modem keeps its state through an ESP32 reset. Messages are polled every 5 s, deleted as soon as they are read, and the sender is taken only from the message header. No APN or data connection is set up; if the SIM needs one to register, that is found when it arrives.
- **Limits:** at most 20 texts an hour. Routine replies (`STATUS`, help, "not accepted" and the like) may use 8 of them; the rest is kept for confirmations, command results and alerts. Alerts wait until there is a network and an allowed number; one of each kind is kept. They are kept through a sleep, not through a reset. Tracking texts have their own allowance of 36 an hour and use none of these 20.
- **Passphrase:** `secret set` on USB, 6 to 100 characters. Letters, digits and spaces are safest. It is stored only as a salted hash.
- **Numbers:** `phone add` (with `+` and country code), up to 3, stored on the board. `phone list` shows only the last two digits.
- **Settings changed:** when the passphrase or the numbers are set, added or cleared on USB, the numbers that were allowed **before** the change get a text saying so. It names neither the passphrase nor any number. A failed one is tried again every 5 minutes, up to 5 times per number.
- **Lockout:** wrong passphrases and wrong YES numbers are counted apart, so sending a command again does not give more YES guesses. A YES number counts only while that phone has a confirmation waiting. What each lockout stops is in [Authentication](#authentication).
- **Position:** 3 minutes after key-off, and for `LOCATE` and `gps fix`, the cellular radio is switched off (`AT+CFUN=0`), the antenna rail (BLDO2) on, and `AT+CGNSINF` polled. The last fix and its UTC time are kept in NVS.
- **Car 12 V:** the low-battery rule is built but switched off (`cfg::kCar12vMonitorFitted`) until the divider is wired.
- **Not built:** 0x3F0 and the signal byte in 0x703 (they need a protocol bump).

### Tracking

Positions by text, started by a confirmed `KILL` or `TRACK`. **Not tried on a network or with a real drive.**

| | After KILL | After TRACK |
|---|---|---|
| Car power gone, moving | About every 2 min | About every 2 min |
| Car power gone, stopped | Every 3 h, asleep in between | Every 3 h, asleep in between |
| Car power on, moving | About every 2 min | About every 2 min |
| Car power on, stopped | No texts; a silent position check every 15 min | Every 3 h |
| Blocks the car | Yes, by the rules above | No |

- **To:** only the phone that asked. After `immob kill` on the USB console, or if that phone is no longer allowed: the first allowed number.
- **Text:** a map link, the UTC time, and speed (km/h) and heading (degrees) until the car has stopped.
- **Stopped:** under 5 km/h for 10 min. No fix for 30 min also counts as stopped; the last known position is then sent. Moving again: 5 km/h or more, or more than 200 m from where it stopped.
- **No signal:** the newest unsent position is kept and tried again until it goes; an older one is replaced. While stopped, Node C then wakes every 30 min instead of 3 h.
- **Ends with:** `STOP` (a block stays as it was), `RELEASE` by text, button or console, or the end of the block (`DISARM`). It survives restarts and sleep.
- **One radio:** the cellular link is off during a fix. Between two fixes Node C goes back on the network and reads the waiting texts first (waiting up to 1 min for the network), so 2 min is a target, not a promise.

### What happens when things fail

| Failure | Effect | Why that is safe |
|---|---|---|
| Car power gone | Node C runs on its own cell, see [Power while parked](#power-while-parked) | The immobilizer works the same on the cell |
| Node C has no power at all | Relay off, car runs | Decision 2 |
| Node C crashes or resets | GPIO 23 goes high-impedance, the 10k pull-down turns the relay off. After boot the saved mode is restored | Never a stuck-on relay during a reset |
| Watchdog or brownout resets in a row | Board check blocks live operation after 3 in a row; relay held off, heartbeat state 3 | Same hardware gate as Node A |
| GNSS lost or no fix | No effect on the immobilizer (rule 3 uses only the key-off timer). `LOCATE` replies with the last known position and its age | The block never depended on GNSS |
| Node F (GPS node) missing | No effect on Node C. The dash loses MPH and the logs lose wall-clock time | Node C reads nothing from CAN for its decisions |
| Modem lost, no signal | Mode unchanged. Remote commands can't arrive; the hidden button still releases. Shield goes amber ("no link") | Nothing is triggered by losing the link |
| Relay feedback disagrees | Mode goes to Fault, relay off, SMS alert, amber shield | Fail to "car runs" |
| CAN bus down or Node A missing | No effect on the immobilizer | It uses only local inputs |
| Car battery low (choice C13) | Modem switched off to save the battery; the immobilizer keeps working | Car still starts if not immobilized |

### Authentication

SMS sender numbers can be faked, so a command needs all of these:

1. **Allowed number:** the sender must be on a short list (up to 3 numbers) kept in NVS. Texts from other numbers are ignored silently: no reply (no hint to an attacker, no SMS cost), only a counter.
2. **The passphrase** (choice C5, James's decision): a fixed passphrase that James chooses, in the text after the command word. Matching ignores case and extra spaces.
3. **Confirmation for every command that changes something:** Node C replies "Confirm KILL: reply YES 4821 within 5 min", with a fresh random number, **to the allowed number**. Only that reply, from that number, within 5 minutes, carries the command out. A faked sender never sees the reply (it goes to the real phone), so knowing the passphrase alone is not enough. This also catches typos and texts sent to the wrong person.
4. **Lockout** (1 hour, and every allowed number gets an alert). The hidden button works during both kinds:
   - 3 wrong **passphrases** in a row: wrong passphrases are then ignored without a reply. The right passphrase, `STATUS` and a confirmation that is already waiting still work.
   - 3 wrong **YES numbers** while a confirmation is waiting: all texts are ignored. A YES with nothing waiting is not a wrong try.

**The passphrase is a secret.** It is never written in the repo, the docs, the wiki, a PR, a log, the serial console output or on CAN. It is set on the device over USB (`secret set`, typed without echo), and Node C stores only a salted hash (SHA-256 with a random per-board salt) in NVS, never the passphrase itself. Choice C9 covers encrypting NVS before the car.

**Trade-off of a fixed passphrase:** unlike a one-time code, a passphrase that someone sees (on your phone screen, in your sent messages, or intercepted from the cellular network, where SMS is not strongly encrypted) can be reused. The allowed numbers, the YES confirmation to your real phone and the lockout make that much harder to exploit, because an attacker would also need to receive texts sent to your number. Delete the command texts from your phone after use. One-time codes from an authenticator app can be added later without changing anything else (choice C5b).

### SMS commands (proposed)

| Text | Needs passphrase | Reply |
|---|---|---|
| `STATUS` | No (allowed numbers only, choice C8) | Mode, time of the last position, battery volts, signal strength, whether it is tracking or without car power |
| `LOCATE <passphrase>` | Yes | A map link with a fresh GNSS position (the cellular link pauses for up to about a minute to get it), or the last position and its age if there is no fix |
| `ARM <passphrase>` | Yes, plus YES reply | "Armed" |
| `DISARM <passphrase>` | Yes, plus YES reply | "Disarmed" (also releases a block) |
| `TRACK <passphrase>` | Yes, plus YES reply | "Tracking: ...", then positions ([Tracking](#tracking)). Does not block the car |
| `STOP <passphrase>` | Yes, plus YES reply | "Tracking ended". Does not release a block |
| `KILL <passphrase>` | Yes, plus YES reply | "Block pending: will block the next restart once the key is off and the car is stopped" or "Immobilized"; during a fault, that the car is **not** blocked |
| `RELEASE <passphrase>` | Yes, plus YES reply | "Released, car can start". Also ends tracking |

Commands are not case-sensitive. Node C also sends alerts (choice C11): key turned on while Armed or Immobilized, a restart blocked, a fault, a lockout, a boot after a power loss, and a change of the passphrase or numbers over USB.

## GNSS use on Node C

The BN-220 driver (UBX NAV-PVT at 10 Hz) moved to Node F with the BN-220; see [node_f_gps.md](node_f_gps.md). Node C uses the SIM7080G's own GNSS only:

- **`LOCATE`:** Node C pauses the cellular link, switches on the GNSS, waits for a fix (up to about 60 s), switches it off, reconnects, then replies. With no fix it replies with the last known position and its age.
- **Tracking:** see [Tracking](#tracking).
- **Parked position:** a few minutes after key-off Node C takes one fix the same way and keeps it as the "last known position" for `STATUS` and `LOCATE`.
- Texts that arrive during a pause wait at the network and are handled after it.
- The GNSS is never used for the immobilizer decision.

The exact AT command flow for the SIM7080G is written with the modem step, from SIMCom's current documentation.

## CAN on Node C

Since protocol 11 (2026-12-25, the "GPS moves to Node F" change):

| ID | Rate | Content |
|---|---|---|
| 0x310 (new) | 5 Hz | Security status: [u8 immobilizer_state][u8 rsv 0xFF x6][u8 seq]. `immobilizer_state` keeps today's meaning (mode bits 0-2, bit 7 cellular link) |
| 0x3F0 (new, proposed) | 1 Hz, rotating | Node C diagnostics, same shape as Node A's 0x1F0: modem state and signal, SMS counters (accepted, ignored, bad passphrases), GNSS last fix age, relay feedback, 12 V supply, board check |
| 0x703 | 1 Hz | Heartbeat. `node specific` = cellular signal strength (0-31, 0xFF unknown), built 2026-12-25 |

0x050, 0x300 and 0x301 moved to Node F with the same layouts; byte 6 of 0x301 (once `immobilizer_state`) is reserved (0xFF). Node C sends 0x310-0x3FF; Node F sends 0x050 and 0x300-0x30F.

In this phase Node C receives only heartbeats, to know which nodes are online. It sends no commands, and it never uses CAN data for the immobilizer.

### CAN changes

Mode value 4 (Block pending) came with step 3 (protocol 6). The move of 0x050 / 0x300 / 0x301 to Node F and the new 0x310 came together in one change (protocol 11, 2026-12-25), with the dash's security icon reading 0x310. 0x703's `node specific` byte now carries the signal strength without a protocol bump: the layout is the same and older firmware sent 0xFF, "unknown". The proposed 0x3F0 diagnostics frame would bump the protocol. Each protocol change updates `docs/can_map.md`, `docs/p914.dbc` and `lib/p914_can` in one commit.

## Firmware layout

- PlatformIO envs: `node_c` (board `esp32-s3-devkitc-1` with the N16R8 flash and PSRAM settings, USB CDC on boot, the same pinned `espressif32 @ 9.0.0` platform, 16 MB `default_16MB.csv` partitions), `node_c_wokwi` (the main firmware for Wokwi, `-DP914_NODE_C_WOKWI`), `node_c_bringup` and `node_c_bringup_wokwi`. All four are in the CI matrix. In the two Wokwi builds `cfg::kSimulator` is true: checks of hardware the simulator only partly models (eFuse, flash ID, ADC, CAN loopback) report a failure as a warning, so the rest of the firmware can be tried; a `static_assert` keeps a Wokwi build out of live mode.
- Sources in `src/node_c/` (own `pins.h` with `static_assert`s against the ESP32-S3 reserved list, `config.h` with `namespace cfg`), selected per env with `build_src_filter`; Node A's envs exclude `node_c/`. `can_bus.*` and `boot_info.*` are copies of Node A's files built against Node C's `config.h` and `pins.h`; they move into a shared library once the Node A work in progress has settled. `pmu.*` owns the AXP2101 power chip (see [Libraries](#libraries)).
- Shared code: `lib/p914_can` (frames), `lib/p914_selftest` (pass/fail rules, including `judgePmu`). Pure libraries with native tests: `lib/p914_gps` (UBX parse and setup, now used by Node F), `lib/p914_immob` (the mode state machine and the relay rule above, fed with key, speed and time), `lib/p914_auth` (salted passphrase check, YES confirmation numbers, lockout, SMS command parsing).
- Tasks follow the Node A rules: `vTaskDelayUntil`, every task on the task watchdog, no heap after setup, rate-limited serial, CAN bus-off backoff with a cap. The modem talks over AT commands on UART1 in its own task; a fault there never touches the immobilizer task.
- Hardware gate: Node C is a new board type, so it has its own bring-up firmware and boot check (`src/node_c/board_checks.*`, rules in `lib/p914_selftest`). A failed boot check keeps the node out of live operation: relay held off, heartbeat state 3.

### Libraries

- **XPowersLib** (MIT, `lib_deps = lewisxhe/XPowersLib`) drives the AXP2101. Only `src/node_c/pmu.*` includes it; one mutex covers every call (CLAUDE.md: I2C only through one owner with a mutex). It is **not yet pinned to a version**: pin it after the first bench build. The calls used are the ones James's probe built and ran on 2026-12-18.

### Step 6 as built

The retarget (2026-12-18) changed:

- **Pins:** the plan above in `pins.h`, with a `static_assert` for every rule; the bring-up lists hold every new GPIO.
- **Board checks:** `chip` expects an ESP32-S3; flash 16 MB and PSRAM 8 MB are expected; the jumpers are 47-48, 17-18 and 11-10 (2-1 until 2026-12-24). Two lines that are not among the 16 board-check bits are added to the bring-up: `pmu` (the AXP2101 answers on I2C and sees VBUS) and `modem` (the rails come on, the power key is pulsed, `AT` is answered). A failing `pmu` or `modem` fails the bring-up.
- **Modem power-up:** DC3 at 3.0 V, then BLDO1 at 3.3 V, then the power key low 100 ms and high 1 s (what James's probe used). If the modem already answers `AT` (the power chip keeps its rails through an ESP32 reset), the pulse is skipped, because the key toggles the modem.
- **GPS removed from Node C:** `gps_receiver.*` is deleted. Node C no longer sends 0x050 and 0x300 and its 0x301 carries only the immobilizer state (speed, heading, satellites and fix are "not available"). The dash loses MPH until Node F is built; the dash's security icon still read 0x301 then. No layout changed, so no protocol bump. (0x301 went to Node F and the state to 0x310 with protocol 11, 2026-12-25.)
- **Consequence for the immobilizer:** until step 5 (built 2026-12-25) a `kill` stayed at block pending.
- **Not changed:** the immobilizer logic, the button, the console, the CAN driver.

### Node C board self-test

> Retargeted to the T-SIM7080G in step 6 (see above). The rows below were written for the T-SIM7000G; where they differ, the board-check code and "Step 6 as built" are right: the jumpers are 47-48, 17-18 and 11-10, `chip` expects an ESP32-S3, and the `pmu` check is added.

**Bring-up set-up** (env `node_c_bringup`): bare T-SIM7080G, USB-C only (no SIM, no 18650, nothing on the pins), the LTE antenna fitted, plus three jumper wires: GPIO47 to GPIO48 (CAN), GPIO17 to GPIO18 (relay drive to relay feedback), GPIO11 to GPIO10 (ignition pin to the 12 V monitor ADC).

| Check | Bring-up | Boot | Wokwi bring-up | What it catches |
|---|---|---|---|---|
| chip | yes | yes | yes | Not a dual-core classic ESP32 (prints the chip revision) |
| efuse | yes | | yes (fail shown as warn) | eFuse coding errors, bad MAC CRC |
| flash_size | yes | yes | yes | Under 4 MB |
| flash_rw | yes | | yes | Erase/write/read-back at both ends of the unused `spiffs` partition |
| psram_size, psram_rw | all free PSRAM, 4 patterns | 128 KiB, 2 patterns | 512 KiB | PSRAM missing, under 4 MB mapped, stuck bits, address faults |
| internal_ram, nvs | yes | yes | yes | Heap or SRAM faults, NVS faults |
| gpio | pulls and shorts on 18, 19, 23, 32, 33; jumper 23-34 | | skipped | Dead pulls, solder bridges, a broken relay drive or feedback pin |
| adc | GPIO 39 follows GPIO 32 | | yes (fail shown as warn) | A dead 12 V monitor input |
| can_loopback | yes | yes | yes (jumper) | Controller, GPIO 21/22, transceiver when fitted |
| can_bus | yes | | warns (no other node) | Our frame not acknowledged although other nodes are heard |
| modem | `AT` answered on GPIO 26/27 (power-key pulse if needed) | step 4 | skipped (no SIM7000G) | Dead modem, broken UART. Not one of the 16 board-check bits; printed on its own line, and a fail fails the bring-up |
| reset_history | yes | yes | yes | 3 crash, watchdog or brownout resets in a row block live mode |
| bringup_record | written | live mode | bench: skipped | Live mode needs a bring-up pass on this board |
| supply | | | | The car 12 V check arrives with the 12 V monitor and the low-battery rule (C13) in step 4 |

Bring-up pass is stored in Node C's NVS namespace `p914c` (`bringup_ver`).

### Build order (one change each, after approval)

Built for the T-SIM7000G:

1. **Step 1: bring-up and skeleton (built, PR #16).**
2. **Step 2: GPS (built, PR #19):** moves to Node F in the rework.
3. **Step 3: immobilizer logic (built, PR #24).** See [As built](#as-built-step-3).

After the 2026-12-16 rework:

4. **GPS moves to Node F (protocol 11, built 2026-12-25):** Node F firmware ([node_f_gps.md](node_f_gps.md)), 0x050 / 0x300 / 0x301 from Node F, 0x310 from Node C, the dash shield reads 0x310, GPS code removed from Node C. Needs no new hardware for Node C.
5. **Key-off timer stationary rule (built 2026-12-25):** `lib/p914_immob` uses the 2-minute key-off timer (rule 3) instead of GPS speed; native tests updated.
6. **Retarget to the T-SIM7080G (ESP32-S3):** built 2026-12-18 (this change): new pins, S3 envs, bring-up with the AXP2101 and modem checks, Wokwi diagrams; GPS removed from Node C. First real-board bring-up passed 2026-12-24 (version 3, after ignition sense and the 12 V monitor moved to 11 and 10); the only warning was `can_bus`, with no other node connected.
7. **Modem and SMS (built 2026-12-25 except 0x3F0 and the 0x703 byte; untested on a network, see [Modem and texting](#modem-and-texting)):** SIM7080G power-up through the AXP2101, registration, SMS receive and send, the passphrase (`secret set`) and SMS parts of `lib/p914_auth`, alerts as SMS, GNSS for `LOCATE` and the parked position, the car 12 V monitor and low-battery rule, 0x3F0 and the 0x703 signal byte (protocol bump).
8. **Power while parked, tracking and the first key-on (built 2026-12-25; the modem side is untested without a SIM):** see [Power while parked](#power-while-parked) and [Tracking](#tracking).
9. **Later:** cloud upload, SD card use, any passive arming (choice C17).

## Testing: what Wokwi can and can't do

| Part | Wokwi | How we test it |
|---|---|---|
| ESP32-S3 (after the retarget) | Yes (ESP32-S3 DevKit board) | Wokwi |
| BN-220 GPS (now on Node F) | No part exists | A custom chip model (like the MAX31855 one) that plays UBX messages, with sliders for speed and fix, and checks our setup messages |
| SIM7080G modem and its GNSS | **No** | Not simulated. In Wokwi a "fake modem" build reads SMS lines typed in the serial monitor (for example `sms +44... KILL 123456`) and prints replies, so the command and authentication flow can be tested end to end. The real modem is tested only on the bench, after the bring-up has passed |
| Ignition, relay, feedback, button | Yes | Slide switch (key) on GPIO 33 and the relay's COM, relay module (`pnp`: IN high = energized) on GPIO 23 whose NC contact feeds GPIO 34 (10k pull-up) and an orange "coil fed" LED, push button on GPIO 18 |
| CAN | Wokwi lists TWAI as partly supported on the classic ESP32, as on the S3. The GPIO 22-21 jumper runs the same self-test loopback as Node A, but James's first run (2026-12-15) echoed 0 of 4 frames, so `node_c_wokwi` reports it as a warning; the console line says whether the transmit was refused, never completed, or completed with nothing received | Wokwi where it works, then the bench (strict) |
| Passphrase check, confirmation, lockout, state machine, GPS parsing | n/a | `pio test -e native` |

Bench and car tests that only real hardware can do: modem registration and SMS on James's SIM and carrier, current draw while parked, relay timing at key-on (must open within 100 ms), GPS reception in the car, and EMI from the ignition.

## James's choices

Approved 2026-12-14: ticked items are decided (recommendation taken unless the line says otherwise).

**Relay and wiring**

- [x] **C1 What the relay interrupts.** Decided by James (2026-12-14): the ignition coil feed (coil +, which also powers the PerTronix Ignitor).
- [x] **C2 Relay coil supply.** Recommended: from the switched ignition line, so no battery drain while parked and no way for the relay to be on with the key off. Alternative: permanent 12 V.
- [x] **C3 Also block after a stall?** Recommended: no, block only at a fresh key-on. Alternative: also block when the key is on, the engine has stopped (local RPM sense on Node C, plus Node A's RPM as an extra condition) and the car is stationary for 10 s. Needs a second ignition input on Node C.
- [x] **C4 Stationary rule.** Reworked by James (2026-12-16): key-off timer only. The car counts as stationary when the key has been off for at least 2 minutes. The board's own GNSS is used only for `LOCATE` and the parked position; no speed is taken from CAN. (Earlier: GPS speed under 3 km/h for 10 s, or 2 minutes key-off with a stationary last fix.)

**Authentication and commands**

- [x] **C5 Code type.** Decided by James (2026-12-14): a fixed passphrase that he chooses, set on the device over USB and stored only as a salted hash. Kept with it: allowed numbers, YES confirmation for every change, lockout. See the trade-off under Authentication.
- [x] **C5b One-time codes later?** Recommended: optional later change, adding authenticator-app codes on top of the passphrase.
- [ ] **C6 Allowed numbers.** Which phone numbers (up to 3)? They are stored on Node C only, entered over USB, never in the repo.
- [x] **C7 Lockout.** Recommended: 3 wrong passphrases or YES numbers lock remote commands for 1 hour, with an alert. Since 2026-12-25 the right passphrase still works during a passphrase lockout (see [Authentication](#authentication)).
- [x] **C8 STATUS without the passphrase?** Recommended: yes, from allowed numbers only (it reveals the mode but not the location).
- [x] **C9 Protecting the secret.** Recommended: plain NVS during development; turn on ESP32 flash and NVS encryption before the car (one-way eFuse step, done once per board, separate PR).

**Alerts and local release**

- [x] **C10 Hidden release button with tap code.** Recommended: yes, so you are never stranded without signal (underground garage). Alternative: SMS and USB only.
- [x] **C11 Alerts.** Recommended: key turned on while Armed or Immobilized (at most one per 10 minutes), restart blocked, fault, lockout, boot after a power loss.

**Power and service**

- [ ] **C12 SIM and carrier.** To be decided by James (2026-12-14: not chosen yet; needed before step 4). Which country and carrier? The SIM must support Cat-M1 (LTE-M) and SMS: the SIM7080G has no 2G fallback. Many IoT-only SIMs do not support SMS.
- [x] **C13 Low-battery rule.** Recommended: below 11.8 V for 5 minutes with the key off, the modem switches off (no remote commands) but the block still works at key-on. Back on above 12.6 V.
- [x] **C14 Board supply.** A lithium battery on the board and an ordinary 40 V-rated 5 V step-down from the permanent feed (James, 2026-12-24; this replaces the earlier no-battery recommendation). Since 2026-12-25 the step-down is shared with the dash and its 5 V enters at the USB-C port or the VBUS pad.
- [x] **C15 Tamper hint.** Recommended: an SMS after a boot that followed a power loss while Armed ("Node C lost power"), so a pulled fuse is noticed later. A backup battery for a real-time alert is out of scope. With the cell fitted (C14), Node C itself keeps running without car power.
- [x] **C16 SD card on Node C.** Recommended: unused for now (Node A is the black box).

**Scope**

- [x] **C17 Passive arming** (block every start unless your phone or a tag is present). Recommended: not now; possible later with Bluetooth.
- [x] **C18 Cloud upload.** Recommended: a later change, after SMS works.
- [x] **C19 Block pending on the dash.** Recommended: new mode 4 shown as a red lock with "!", so you can see a block is waiting.
- [x] **C20 Build order:** steps 1 to 3 as built, then steps 4 to 7 of the rework, as listed above.
- [x] **C21 Board (2026-12-16, James):** LILYGO T-SIM7080G (ESP32-S3) as the security board, in its own hidden module.
- [x] **C22 Telemetry GPS (2026-12-16, James):** the BN-220 moves to a new small GPS node, Node F.
