# SD card logging

Node A keeps a **black box** of the CAN bus on a microSD card: every message it sends and every message it hears, each with the time it happened. After a drive you pull the card, or download the logs over garage Wi-Fi with the engine stopped ([[Wi-Fi and Updates|Wi-Fi-and-Updates]]), or in the simulator just stop it, and you have a complete record of what every sensor and node said, which you can replay or graph on a PC.

## What gets recorded

- Every message Node A puts on the bus (RPM, pressures, temperatures, diagnostics, heartbeat), marked **T** for "transmitted".
- Every message Node A receives from the other nodes, marked **R** for "received". On the bench, where Node A hears its own messages through the loopback jumper, you'll see each message twice: once as T and once as R.
- The time of each message, in seconds since the board started (to the microsecond). The GPS node, which shares the real date and time, has firmware but no board yet.

It keeps recording even if the board self-test has blocked normal running, so the record of a faulty board's diagnostics isn't lost.

## The files

Everything goes into a folder called `P914` on the card:

| File | What it is |
|---|---|
| `LOG00042.LOG` | The log itself, one line per CAN message. A new file every time the board starts, numbered one higher than the last. Very long drives roll over to the next number every 64 MB. |
| `LOG00042.TXT` | A short note about that log: which boot it came from, why the board last restarted, the CAN protocol version, and whether it was on the bench or in the car. It also says which fuel blend was set (for example "75% 93 + 25% 110") and the air pressure and temperature at the start. Under the readable lines is a block of `key=value` lines that a script, or an AI, can read directly. |

A log line looks like this:

```
(0000000012.345678) can0 100#B80B640190011203 T
```

That reads as: 12.345678 seconds after start-up, message ID 0x100 (engine), these eight data bytes, sent by Node A. It's the standard text format of the Linux CAN tools (`candump`), so free tools can open it directly: **SavvyCAN**, **python-can**, **cantools** and `canplayer`. Load the project's CAN database (`docs/p914.dbc`) alongside it and the tools turn the bytes into RPM, psi and degrees for you.

## Built to survive a car

- **Never slows anything down.** Sensors and the CAN bus hand messages to the logger and move on. If the card ever falls behind, messages are dropped and counted rather than holding up the engine data.
- **Saved every second.** The log is made safe on the card once a second, so if the power is cut (key off, a flat battery, a loose wire) you lose at most about the last second, and the file still opens fine. At a normal key-off it's even better: Node A notices the key going off, finishes writing and closes the file while the telemetry power stays on for a moment, then lets it switch off. The next key-on starts a new log.
- **No card, no problem.** If there's no card, or it's pulled out while driving, everything else keeps running. Node A reports "no card" or "error" and keeps trying the card again by itself, a little less often each time (up to every 30 seconds). Put a card back in and a new log starts.
- **Full card.** When the card gets down to its last 4 MB, the oldest logs are deleted to make room, a few at a time. If that happens at start-up, recording begins once there is enough space. If there's nothing old left to delete, logging stops and Node A reports the card as full.

## How Node A reports it

- The **node health** diagnostics on the bus carry the logger state: logging, off (still starting, or stopped at key-off), error, or no card. An error (card full, write failed, card format not readable) also marks Node A as "running with a problem" in its heartbeat. A missing card doesn't, because you may simply not have fitted one.
- The serial console prints a `[LOG]` line every 5 seconds, and the `log` command shows the full story: current file, messages logged and dropped, bytes written and free space.

## Hardware

A bare 3.3 V microSD socket on its own SPI bus (GPIO 39-42, see [[Pin Map|Pin-Map]]), separate from the thermocouples so a slow card can never delay a temperature reading. Use a plain 3.3 V socket, not a 5 V Arduino module with a level shifter. Any normal microSD card formatted as FAT32 works.

**Format every new card as FAT32 before you use it, even if Windows already says it's FAT32.** On the bench, a 32 GB card that Windows showed as FAT32 wouldn't work in Node A until it was reformatted. Formatting erases the card, so copy anything you need off it first. Cards over 32 GB usually come as exFAT, which Node A can't read.

Then start Node A with the card in and check the serial console:

| `[LOG]` message | Meaning |
|---|---|
| `card check: OK` | The card works |
| `card found but its format cannot be read` | Reformat the card as FAT32 |
| `no card answering` | No card, or a problem with the socket, its power or the wires |
| `stopped at key-off` | Normal: recording starts when the key is on |

## In the simulator

Wokwi has a pretend 8 MB microSD card. When you stop the simulation, Wokwi copies the card's contents into the project folder `wokwi/sdcard/`, so you can open the log files right in VS Code. On such a small card the logs start a new file every 2 MB and old ones are cleared sooner, which is normal. (A bigger pretend card turned out to break as soon as a file passed 4 KB, so we stay at 8 MB.) Step by step: [[Testing in Wokwi|Testing-in-Wokwi]], section 10.

The technical detail (queue sizes, timings, file rules) is in [`docs/architecture.md`](https://github.com/pilkeja/ESP32Porsche914/blob/main/docs/architecture.md#sd-card-logger).

## G-forces and turn rate in the log

The dash's motion sensor is recorded 50 times a second (messages 0x401 and 0x402). See [[Sensors]] for what the numbers mean.

## Fuel and air in the log

For tuning, the log needs to know what the engine was breathing and burning. The note file says it in plain words and in simple `key=value` lines (`fuel1_pct`, `fuel1_octane`, `fuel2_octane`, `fuel_est_octane`, `baro_hpa`, `air_temp_c` and a few more). The log itself also carries the numbers: the fuel blend whenever it changes and every 30 seconds, and the air every 10 seconds. If you change the fuel setting while a log is running, the note is rewritten and says the blend changed during the log. You set the fuel on the dash (Settings > Fuel), see [[Sensors]].
