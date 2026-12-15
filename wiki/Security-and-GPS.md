# Security and GPS (Node C)

> **Plan approved on 14 Dec 2026; steps 1, 2 and 3 of 4 built.** The detailed spec is in `docs/node_c.md`.

Node C is a small board of its own (LILYGO T-SIM7000G) that does three jobs:

1. **GPS:** reads the BN-220 GPS ten times a second and puts speed, position and the time of day on the CAN bus. That is where the dash gets MPH, and where the logs get a real clock.
2. **Cellular:** a built-in modem (LTE-M / NB-IoT) lets you text the car and get answers back.
3. **Remote immobilizer:** if the car is stolen, you can text it a command that stops it from being restarted.

It works on its own: if Node C is missing, every other node carries on, and the car drives normally.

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

Three wrong tries lock out remote commands for an hour and alert you. To release the block you can text `RELEASE` with your passphrase, or (if chosen) use a hidden button with a tap code, so you're never stranded somewhere without signal.

| Text | What it does |
|---|---|
| `STATUS` | Tells you whether security is on, GPS, battery and signal |
| `LOCATE` + passphrase | Sends you a map link to the car |
| `ARM` / `DISARM` + passphrase | Turns security on or off (off for the workshop or valet) |
| `KILL` + passphrase | Blocks the next restart, once it is safe |
| `RELEASE` + passphrase | Lets the car start again |

On the dash, the shield icon at the top shows the state: green when armed and working, a red lock when the restart is blocked, a red lock with "!" while a block is waiting for a safe moment, amber when something needs a look.

## The four modes

| Mode | What it means |
|---|---|
| Disarmed | Security off (workshop, valet). A stop command is refused |
| Armed | On guard. A stop command can block the car |
| Block pending | A stop command arrived while the car was running or moving. Nothing happens to the engine; Node C waits until the key is off and the car is standing still |
| Immobilized | Every time the key is turned on, the relay opens the ignition circuit, so the engine won't start |

The mode is remembered through power cuts. On top of these, "Fault" means the relay check found something wrong (for example a stuck relay or a blown fuse): the relay is held off, so the car runs, and you get an alert.

## How Node C knows the car is parked

- **The engine can't be running** when the key has just gone from off to on. Node C watches the key itself; it never relies on another node or on CAN.
- **The car is standing still** when the GPS has shown under 3 km/h for 10 seconds. Indoors without GPS, it is enough that the key has been off for 2 minutes and the last GPS reading was standing still. If the GPS saw the car moving in the last 10 seconds, it never blocks.
- If Node C restarts while the key is on, it waits for the key to go off and on again before it does anything. A running engine is never cut.

## The hidden button

A small button hidden in the cabin lets you release the block without phone signal. With the key on, you tap a 4-digit code: each digit is a group of taps (three taps = 3), with a short pause (about a second) between digits. The right code lets the car start straight away. Three wrong codes lock the button for 15 minutes. You choose the code yourself over USB; the board stores only a scrambled fingerprint of it (a salted hash), never the code itself.

## How it will be tested

Wokwi can simulate the ESP32, the key switch, the relay and (with a small custom model) the GPS. It **can't** simulate the cellular modem, so in the simulator you type pretend text messages into the serial monitor and see the replies. The real modem, your SIM card, and the relay timing are tested on the bench only after the board has passed its own self-test, like every other board.

## Status

The plan was approved on 14 Dec 2026: the relay cuts the ignition coil feed, commands use a passphrase plus a YES confirmation, and there's a hidden release button. The SIM card and carrier are still to be picked (needed before the modem step). It's built in four steps: board self-test and basic firmware, GPS, immobilizer logic, then modem and SMS. Step 1 is done: Node C checks itself at every start, sends its heartbeat on the CAN bus, and holds the relay off. Step 2 is done too: Node C sets up the GPS at every start (fast 10-times-a-second mode), and puts speed, heading, position and the time of day on the CAN bus. If the GPS is unplugged it notices within two seconds, reports it, and sets it up again when it comes back. The simulator has a pretend GPS with sliders for speed, heading, satellites and fix. To try it, see [[Testing in Wokwi|Testing-in-Wokwi]] section 11. Step 3 is done as well: the immobilizer logic, the relay, the key and relay-check inputs, the hidden button and the USB commands all work in the simulator, with alerts printed on the console for now (they become texts in step 4). In the simulator, a slide switch is the ignition key, a relay module is the kill relay, and an orange LED shows whether the ignition coil would get power. Step 4, the modem and texting, is next and needs the SIM card choice.
