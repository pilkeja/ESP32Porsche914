# Security and GPS (Node C)

> **Plan approved on 14 Dec 2026, reworked on 16 Dec 2026.** Steps 1, 2 and 3 were built on the first board. The detailed spec is in `docs/node_c.md`.

## What changed on 16 December

- **New board:** Node C becomes a **LILYGO T-SIM7080G**, in its own hidden module. It has a newer ESP32-S3 chip (the same family as the engine node and the dash), an LTE-M / NB-IoT cellular modem, and its own GPS.
- **The BN-220 GPS moves out.** It's the GPS that gives the dash its MPH and the logs their clock, and it now gets a small node of its own: [[GPS Node|GPS-Node]].
- **Why:** the T-SIM7080G's own GPS can't run while the modem is connected, and it takes far too long to get a fix to be useful for telemetry. It's good enough to tell you where the car is parked, so that's all it does.
- **No 2G:** this modem only does LTE-M and NB-IoT, so the SIM card has to support texting on LTE-M.
- **Pins:** the new board wires its pins differently. The pin plan was agreed on 18 Dec 2026 after James's bench test showed the modem and power chip working ([[Pin Map|Pin-Map]]). The code follows in the board-move step.

## What Node C does

1. **Cellular:** the built-in modem lets you text the car and get answers back.
2. **Remote immobilizer:** if the car is stolen, you can text it a command that stops it from being restarted.
3. **Where is my car:** `LOCATE` briefly pauses the modem, takes a GPS fix and texts you a map link. A few minutes after you park, it also remembers where the car is.
4. **Tracking:** after a `KILL`, or when you text `TRACK`, it sends you the car's position on its own.

It works on its own: if Node C is missing, every other node carries on, and the car drives normally.

It also drives the **shift-light strip**, using the RPM from the CAN bus. That is display only and has no part in the immobilizer.

## The safety promise

The immobilizer is built around one rule: **it never stops a running or moving car.**

- It only ever acts at the moment the key is turned on, when the engine can't be running. The relay then keeps the ignition circuit open, so the engine won't start.
- If you send the stop command while the car is being driven, nothing happens to the engine. Node C waits until the key has been turned off and the car is standing still, and blocks the *next* start.
- The relay is wired so that "off" means "car runs normally". If Node C loses power, crashes or develops a fault, the car simply drives as if Node C weren't there.
- Nothing on the CAN bus can trigger it. The dash can show the security state but can never change it.

## How you control it

You text the car from your own phone. Because a text's sender can be faked, a command needs three things:

- it comes from one of your allowed numbers (others are ignored without a reply),
- it includes your secret passphrase (you set it on the board over USB; it's never written down anywhere in the project),
- and you confirm with a second text ("reply YES 4821"). That reply goes to your real phone, so someone faking your number never sees it.

Wrong tries are limited, and you get an alert:

- **Three wrong passphrases:** for an hour, wrong ones get no answer at all. The right passphrase still works, so you can always reach your car.
- **Three wrong "YES" numbers** while a confirmation is waiting: all texts are ignored for an hour. A stray "YES" when nothing is waiting doesn't count.

You also get a text whenever someone changes the passphrase or the allowed numbers over USB. It goes to the numbers that were allowed before the change.

The car sends at most 20 texts an hour, and part of that is always kept for confirmations and alerts. Tracking texts have their own allowance (36 an hour), so they never use these up.

To release the block you can text `RELEASE` with your passphrase, or (if chosen) use a hidden button with a tap code, so you're never stranded somewhere without signal.

| Text | What it does |
|---|---|
| `STATUS` | Tells you whether security is on, when the position was last saved, and signal (battery volts once its monitor is wired) |
| `LOCATE` + passphrase | Sends you a map link to the car |
| `TRACK` + passphrase | Sends you the car's position again and again, without blocking the car |
| `STOP` + passphrase | Ends tracking. A block stays on |
| `ARM` / `DISARM` + passphrase | Turns security on or off (off for the workshop or valet) |
| `KILL` + passphrase | Blocks the next restart, once it is safe, and starts tracking. If there's a fault, the reply says the car is **not** blocked |
| `RELEASE` + passphrase | Lets the car start again and ends tracking |

On the dash, the shield icon at the top shows the state: green when armed and working, a red lock when the restart is blocked, a red lock with "!" while a block is waiting for a safe moment, amber when something needs a look.

## Tracking

- **While the car moves:** a text about every 2 minutes with a map link, speed and heading.
- **Once it has stopped** (under 5 km/h for 10 minutes): a text every 3 hours.
- **After a `KILL` with the car's power still on:** no texts while the car stands still. It quietly checks its position every 15 minutes and texts you when it moves.
- **Who gets them:** only the phone that asked.
- **No signal:** it keeps the newest position and sends it when the signal is back.
- **It ends** with `STOP` or `RELEASE`. The modem can't use GPS and the phone network at the same time, so the 2 minutes are a target, not a promise.

## When the car's power is off

The board has its own rechargeable battery, so it goes on working without the car's power.

| Time without car power | What it does |
|---|---|
| First 6 hours | Fully awake, answers texts |
| Next 24 hours | Sleeps, and wakes every 3 hours for at least 5 minutes to read texts |
| After that, or when its battery is low | Texts a last position and switches off |

- While it is tracking a car without power it keeps going until its battery is low.
- After any text it stays awake at least 10 minutes, so your YES gets through.
- Turning the key or giving the car power wakes it at once. Once it has switched off, only the car's power starts it again.
- A text sent while it sleeps is answered at the next wake-up, up to 3 hours later.

None of this has been tried with a real battery or SIM card yet.

## The four modes

| Mode | What it means |
|---|---|
| Disarmed | Security off (workshop, valet). A stop command is refused |
| Armed | On guard. A stop command can block the car |
| Block pending | A stop command arrived while the car was running or moving. Nothing happens to the engine; Node C waits until the key is off and the car is standing still |
| Immobilized | Every time the key is turned on, the relay opens the ignition circuit, so the engine won't start |

The mode is remembered through power cuts, and a block works from the first turn of the key afterwards. On top of these, "Fault" means the relay check found something wrong (for example a stuck relay or a blown fuse): the relay is held off, so the car runs, and you get an alert.

## How Node C knows the car is parked

- **The engine can't be running** when the key has just gone from off to on. Node C watches the key itself; it never relies on another node or on CAN.
- **The car is standing still** when the key has been off for at least 2 minutes, or when the block has held ever since (so turning the key off and straight on again doesn't get a thief anywhere). You can't drive with the key off, and turning the key off and on again while rolling takes seconds, not minutes. Node C works this out from the key alone: no GPS, and nothing from the CAN bus (chosen on 16 Dec 2026).
- A running engine is never cut, also not after a restart of Node C.
- It sleeps only with the key off. If the key wakes it, that counts as the key just being turned on.

## The hidden button

A small button hidden in the cabin lets you release the block without phone signal. With the key on, you tap a 4-digit code: each digit is a group of taps (three taps = 3), with a short pause (about a second) between digits. The right code lets the car start straight away. Three wrong codes lock the button for 15 minutes. You choose the code yourself over USB; the board stores only a scrambled fingerprint of it (a salted hash), never the code itself.

## How it will be tested

Wokwi can simulate the ESP32, the key switch and the relay. It **can't** simulate the cellular modem, so in the simulator (or on the real board without a SIM) you type pretend text messages into the serial monitor and see the replies. The real modem, your SIM card, and the relay timing are tested on the bench only after the board has passed its own self-test, like every other board.

## Status

The plan was approved on 14 Dec 2026: the relay cuts the ignition coil feed, commands use a passphrase plus a YES confirmation, and there's a hidden release button. The SIM card and carrier are still to be picked (needed before the modem step).

Built so far: the board self-test and heartbeat, the immobilizer (relay, key and relay-check inputs, hidden button, USB commands), the 2-minute key-off rule, and since 25 Dec the texting side: commands, alerts, the parked position, `LOCATE` and tracking, and sleeping on its own battery. Sleeping, waking up and switching off have been tested on the real board (25 Dec), and so has the immobilizer. **Texting has not been tried on a real network**, because there is no SIM card yet.

### Setting it up over USB

| Type | What it does |
|---|---|
| `secret set` | Set your passphrase (typed on the next line) |
| `phone add` | Allow a number to text the car (up to 3) |
| `sms +447700900001 STATUS` | Pretend that text arrived and see the reply (the number here is made up) |
| `gps fix` / `gps last` | Take a position now / show the saved one |
| `power` | Car power, battery, tracking, and what happened lately |
| `modem status` | Modem, signal, and whether a passphrase and numbers are set |
