# Testing in Wokwi (Windows + VS Code)

Every change is tried in the Wokwi simulator before it's merged. Here's how to do it on Windows with VS Code and PlatformIO. You only do part 1 once.

Before you start, check the PR page on GitHub: the green tick means GitHub has already built the firmware and run the PC tests for you ([[How Checks Work|How-Checks-Work]]). If it's red, wait for the fix before testing.

## 1. One-time setup

1. Install **VS Code**, then the **PlatformIO IDE** and **Wokwi Simulator** extensions (Extensions icon on the left, search by name, click Install).
2. Get a Wokwi licence: press **F1**, type **Wokwi: Request a New License**, and follow the browser prompt.
3. Clone the project: **F1** > **Git: Clone** > paste `https://github.com/pilkeja/ESP32Porsche914` > pick a folder > **Open**.

## 2. Switch to the pull request you want to test

Each pull request on GitHub has a number (for example **PR 6**). In VS Code, open the terminal (**Terminal > New Terminal**) and type, replacing `6` with the PR number:

```
git fetch origin pull/6/head:pr6
git checkout pr6
```

If the PR gets updated later, pull the new changes with:

```
git pull origin pull/6/head
```

To go back to the main code: `git checkout main`, then `git pull`.

## 3. Build

Click the **✓** (checkmark) in the blue bar at the bottom of VS Code. The first build downloads the toolchain and takes a few minutes. It should finish with **SUCCESS** in green. Yellow warnings from our own files are worth reporting.

## 4. Run the simulator

1. Press **F1** > **Wokwi: Select Config File** > `wokwi/node_a/wokwi.toml`. (Every node has its own folder under `wokwi/`, so you tell Wokwi which one to run. Once is enough per node.)
2. Press **F1** and choose **Wokwi: Start Simulator**.
3. The serial monitor opens at the bottom.

## 5. What you should see (current main)

At start-up, a short banner like:

```
=== P914 Telemetry Node A - RPM, analog, thermocouples, oil temp, fuel level, SD log / CAN Loopback ===
Protocol version 14, node 1, bench mode
CAN: started (500000 bit/s, TX=GPIO4 RX=GPIO5, ...)
Thermocouples: SPI2 started (...)
Oil temp / fuel level: I2C0 started (SDA=GPIO17 SCL=GPIO18, 400000 Hz), ADS1115 at 0x48
Sensors: 16/16 initialized
SD logger: started, looking for a card (SPI3 SCK=GPIO39 MOSI=GPIO40 MISO=GPIO41 CS=GPIO42)
[LOG] writing /P914/LOG00001.LOG (... KiB free)
```

Then, once a second, one summary line per message received, for example:

```
[RX] 0x100 x50 ENGINE ... rpm=3000(ok) ...
[RX] 0x101 x10 RPM_DETAIL ...
```

That means: the engine message 0x100 arrived 50 times in the last second with RPM at 3000 (from the 100 Hz clock generator in the diagram), and 0x101 arrived 10 times. No CAN error lines should appear. Each PR description tells you anything extra to look for.

## 6. Try a different RPM

Stop the simulator, click the clock generator in the diagram and change its frequency. RPM = frequency x 30 (two sparks per turn on a four-cylinder), so 200 Hz should read 6000. To test a real board the same way, see [[Bench RPM Test|Bench-RPM-Test]].

## 7. Try the analog sensors

The diagram has one slider per analog sensor, to the right of the board: from top to bottom **5 V supply, throttle (TPS), MAP, oil pressure, fuel pressure, air/fuel ratio, battery**. Hover over a slider to see its name. All sensors start switched off, so first switch them on: click in the serial monitor, type `install all on` and press Enter. This is saved, so you only do it once per simulator (it survives restarts). Type `sensors` at any time to see every channel at once.

The values show up in the `[RX]` lines once a second (`0x100` for throttle and MAP, `0x102` for oil, fuel and AFR, `0x104` for the battery). Left untouched, the sliders read about: 5 V supply 5000 mV (OK), throttle 10 %, MAP 35 kPa, oil 40 psi, fuel 2.7 psi, AFR 14.7, battery 13800 mV. The simulator's analog readings are not perfectly exact, so expect a few percent either way. (Wokwi's analog input reads about 13 % higher than the slider position suggests, so the slider starting points are set to match what Wokwi actually reads.) Moving a slider all the way down simulates a broken wire, all the way up a short to 5 V. For the first minute after start-up, the AFR slider all the way down reads "not ready" instead of a fault, because a real wideband sits at 0 V while it warms up.

## 8. Try the thermocouples

Wokwi has no thermocouple chip, so the project brings its own pretend MAX31855: the small chips to the left of the board, from top to bottom **CHT1, CHT2, EGT1**, with a fourth, **EGT 2**, further left beside EGT 1. They start at 185 C, 195 C, 650 C and 610 C.

1. Switch them on (skip if you already typed `install all on`): type `install cht1 on`, `install cht2 on`, `install egt1 on`, `install egt2 on`.
2. Watch the `[RX] 0x103 x5 TEMPS cht1_c=185(ok) cht2_c=195(ok) egt1_c=650(ok)` line and the `[RX] 0x105 x5 TEMPS2 egt2_c=610(ok)` line, or type `sensors`.
3. Click a chip while the simulation runs to get its sliders: **Probe temperature**, **Chip temperature** and **Fault** (0 none, 1 probe open, 2 shorted to ground, 3 shorted to the supply, 4 no answer).
4. Set a Fault and, within about a second, that channel reads `--(fault)` in the 0x103 line, and `sensors` names the fault (`chip=open`, `short-gnd`, `short-vcc`, `no-response`). Set it back to 0 and the temperature returns at once.
5. Push CHT1 above 350 C, or a chip's own temperature above 125 C: that is a fault too (the CHT value is still shown).

Every fourth second a `THERMO_DIAG` line shows one thermocouple's details. The pretend chip is perfect, so it can't show real-world problems like ignition noise or a slightly inaccurate probe: those get checked on the real board.

## 9. Try oil temperature and fuel level

Wokwi has no ADS1115 either, so the project brings a pretend one: the chip below the thermocouples, to the left of the board. Instead of real senders it has sliders for the senders' resistance.

1. Switch them on (skip if you already typed `install all on` after this update): type `install oiltemp on`, `install fuellevel on` and `install transtemp on`.
2. Watch the `[RX] 0x104` line: about **90 C** oil temperature and **50 %** fuel, and the `[RX] 0x105` line: about **80 C** transmission temperature (`trans_temp_c=80.0(ok)`), or type `sensors`.
3. Click the chip while the simulation runs to get its sliders: **Oil temp sender (ohms)**, **Fuel sender (ohms)**, **Trans temp sender (ohms)** and **Fault**. The transmission sender uses the GM curve: 332 ohms is 80 C, 177 ohms is 100 C, 667 ohms is 60 C.
4. Oil (default `bosch` sender): 186 ohms reads 100 C, 1175 ohms reads 40 C. Fuel (default `240-33` sender): 240 ohms is empty (0 %), 33 ohms full (100 %). The fuel value moves slowly on purpose (about 5 seconds to settle).
5. Set **Fault** to 1-4 (oil or fuel sender open or shorted) or 6-7 (transmission sender open or shorted): within about half a second that value shows as a fault. 5 makes the chip stop answering: all three show a fault and `sensors` says "no answer from the ADS1115". Back to 0 and the values return at once.
6. Try another sender type: type `sender` to list them, then `sender fuellevel 0-90`. Now 0 ohms is empty, 45 half and 90 full. Back with `sender fuellevel 240-33`.

## 10. Try the SD card logger

The diagram has a pretend microSD card below the pretend ADS1115 chip. Node A records every CAN message on it ([[SD Card Logging|SD-Card-Logging]]). You need Wokwi for VS Code 4.0.0 or newer (Extensions icon > Wokwi Simulator shows the version).

1. Start the simulator. Within a second of the banner you should see three lines: `[LOG] card: FAT16, cluster ... bytes, ...` (how the card is laid out), `[LOG] card check: OK (...)` (Node A wrote a small test file, read it back and deleted it), and `[LOG] writing /P914/LOG00001.LOG` (a higher number if the card already has logs from earlier runs).
2. Every 5 seconds a line like this appears; `frames` and `bytes` keep climbing and `dropped` stays at 0:
   ```
   [LOG] state=logging (ok) file=LOG00001.LOG frames=2104 dropped=0 bytes=95120 free=7000KiB write_err=0 deleted=0
   ```
   A `[MEM]` line comes with it, showing how much memory is left and the lowest it has been. On a long run these numbers should settle and stay level as new log files start. If they keep shrinking, the memory is getting chopped up.
   ```
   [MEM] internal free=...KiB lowest=...KiB largest_block=...KiB smallest_largest_block=...KiB | psram free=...KiB lowest=...KiB
   ```
3. Type `log` and press Enter for the same information laid out in full.
4. In the `[RX] 0x1F0` node health line, `logger=1` means logging (before this change it showed 255, "not fitted").
5. Let it run for about 20 seconds, then **stop the simulator** (the square stop button on the simulator tab, or F1 > Wokwi: Stop Simulator). Wokwi copies the card into the project.
6. In VS Code's file list on the left, open `wokwi/sdcard/P914/`. You'll find `LOG00001.LOG` and `LOG00001.TXT`. Click the `.LOG` file: one line per message, like `(0000000003.120000) can0 100#B80B... T` followed by the same message as `R` (on the bench Node A hears itself). Click the `.TXT` file to see which boot it came from.
7. Start the simulator again: a new file, `LOG00002.LOG`, begins. Each run is a new "drive".

The last second or so before you pressed stop may be missing from the file: that's the crash-safety design (the card is made safe once a second), and the same thing a sudden power cut would do in the car. To start with an empty card, delete the `wokwi/sdcard/P914` folder. Git ignores it, so the logs never end up in a commit.

Wokwi's card can't be pulled out mid-run, so "no card", "card full" and real power cuts get checked on the real board after its self-test. The file naming, cleanup and retry rules are covered by the PC unit tests.

## 11. Try Node C (security board)

Node C has its own firmware and its own simulator set-up. It is built for the LILYGO T-SIM7080G (an ESP32-S3). The simulator has no modem and no power chip, so only the immobilizer and the pretend text messages can be tried here. The BN-220 GPS moved to its own node, so Node C has no GPS and no speed.

1. In the blue bar at the bottom, click the environment name (it says `Default` or `env:node_a`) and pick **env:node_c_wokwi** (the simulator build of Node C; `env:node_c` is the one for the real board). Click **✓** to build. It should end with **SUCCESS**.
2. Press **F1** > **Wokwi: Select Config File** > `wokwi/node_c/wokwi.toml`.
3. **F1** > **Wokwi: Start Simulator**.

You should see the board check, then `CAN: started`, `Immobilizer: mode DISARMED ...`, and every 5 seconds a line like:

```
[NODE C] state=1 relay=OFF | CAN RUNNING tx=5 ... | heartbeats rx=5 from [C]
```

`heartbeats rx` going up from `[C]` means Node C hears its own 0x703 heartbeat through the jumper. `state=1` means running.

The simulator only partly copies the CAN part of the chip. If the board check shows `[WARN] can_loopback ... simulator: CAN not fully modelled`, that's the simulator, not the firmware: Node C carries on, the `[NODE C]` line shows `state=2` (degraded) and `heartbeats rx=0`, and the immobilizer still works. On the real board the same check is strict and blocks live operation if it fails.

**Shift light:** above the board is a row of 28 LEDs. Type `leds test` in the serial monitor and press Enter: it fills from both ends for about a second, green, then yellow, then red. It stays dark otherwise, because the simulator has no Node A sending RPM.

**The immobilizer:** next to the board there is a slide switch (the ignition key), a relay module (the kill relay), an orange LED ("coil fed": lit means the engine could run), a black push button (the hidden release button) and a slider labelled "Car 12 V (scaled)" (not used by the firmware: the low-battery rule is off until the real divider is wired). Every 5 seconds you'll also see:

```
[IMMOB] mode=DISARMED relay=OFF key=OFF circuit=dead keyoff=5s button=NOT SET blocked=0 fault=none
```

If it says `key=ON` at the start, slide the switch to the other side. Click in the serial monitor to type commands, and press Enter after each one. Try this:

1. **Turn the key on and off** with the slide switch. The orange LED follows the key, and nothing else happens (Disarmed).
2. **Arm and "kill" while the key is on:** key ON, then type `immob arm`, then `immob kill`. The answer is `block pending`. The relay stays OFF and the LED stays lit: a running engine is never cut.
3. **Release with the button:** type `button set`, then type a 4-digit code using digits 1 to 9 (for example one you make up just for the simulator) and press Enter. With the key ON, click the button: tap the number of the first digit, wait about a second, tap the second digit, and so on. After the last digit and a short pause: `button code OK: RELEASE done`. A wrong code says `wrong button code (1 of 3)`; three in a row lock it for 15 minutes.
4. **Power cut:** stop and start the simulator. The mode comes back from memory (`Immobilizer: mode ... from NVS`). Type `immob disarm` when you're done.

5. **Block a start:** type `immob arm`, key OFF, wait 2 minutes, type `immob kill`: `immobilized`. Turn the key ON: the relay clicks and the LED stays dark. Off and on again: still blocked. Type `immob release` to let it start.

**Pretend text messages:** type `phone add`, then a made-up number such as `+447700900001`. Type `secret set`, then a made-up passphrase. Now `sms +447700900001 kill yourpassphrase` prints a reply asking for `YES` and a number; send that with `sms +447700900001 YES 1234` (using the number shown).

`immob status` prints the status line straight away, and `help` lists the commands. The relay check (the "circuit" in the status line) is wired through the relay too, so it agrees with the relay and never shows a fault in the simulator; the fault cases are covered by the PC unit tests.

**The Node C self-test:** pick **env:node_c_bringup_wokwi**, build, then **F1** > **Wokwi: Select Config File** > `wokwi/node_c_bringup/wokwi.toml`, and start the simulator. It ends with a box saying `NODE C RESULT: PASS` (or PASS with warnings: `can_bus` always warns, because there is no other node, and the simulator may warn on `efuse` or `adc`). `gpio`, `pmu` and `modem` say SKIP: they need the real board. The simulator never records a pass.

When you're done, switch the environment back to **env:node_a** and select `wokwi/node_a/wokwi.toml` to go back to Node A.

## 12. Try the knock node (Node E)

Node E is a separate firmware with its own simulator setup.

1. **Build it:** in the blue bar at the bottom, click the environment name (it says `Default` or `env:node_a`) and pick **env:node_e_wokwi**. Click **✓** to build. It should end with **SUCCESS**.
2. **Pick its simulator setup:** press **F1** > **Wokwi: Select Config File** > `wokwi/node_e/wokwi.toml`.
3. **F1** > **Wokwi: Start Simulator**.

You should see:

```
=== P914 Node E - knock monitor ===
Protocol version 14, node 5, bench mode
Board check: PASS ...
CAN: started (500000 bit/s, TX=GPIO4 RX=GPIO5, self-test loopback)
Knock: TPIC8101 answered (filter 5.48 kHz, gain 1.000, window 20-80 deg, threshold 2.0x, 1500-7000 rpm)
```

Then every 5 seconds a line like:

```
[KNOCK] level=none rpm=3000 monitoring | bank1 ok bg=205 ev=0 | bank2 ok bg=205 ev=0 | chip=ok windows=... missed=0 | frames sent=... dropped=0
```

The clock generator makes 100 sparks a second (3000 RPM). The small chip to the left is the pretend knock chip. Click it while the simulation runs for its sliders: **Engine noise**, **Knock on bank 1**, **Knock on bank 2** and **Fault**.

| Try this | You should see |
|---|---|
| Just start it | Both banks `ok` with `bg` about 205 (they learn the normal noise level in well under a second) |
| Knock on bank 1 to 30 | `level=KNOCK`, then after about 2 s `level=HEAVY`; bank 1 `ev=` climbs, bank 2 stays 0 |
| Knock on bank 1 back to 0 | `level=none` again within about 2 s |
| Fault 2 (sensor 1 off) | Within about 2 s bank 1 shows `fault`; type `knock` and it says `NO SIGNAL` |
| Fault 1 (chip not answering) | Within a second or two `chip=NO ANSWER`, both banks `fault`. Back to 0 and it recovers within 2 s |
| Clock generator to 20 Hz (600 RPM) | `idle`, both banks `stale`: below the 1500 RPM range |
| Type `knock` | Both banks, the learned noise and all settings |
| Type `threshold 3` | `Saved.`; the same knock slider now needs to go higher to count |

**What Wokwi can't show:** real engine vibration, the chip's filter and gain, the 8 MHz chip clock (switched off in the simulator build) and how well a sensor hears through the case. Those get tuned on the real engine, after the board self-test.

When you're done, switch the environment back to **env:node_a** and select `wokwi/node_a/wokwi.toml` to go back to Node A.

## 13. Try switching sensors from the dash (CAN command)

The dash's Sensors screen switches sensors on and off by sending Node A a "set installed" command over CAN. There's no dash board in Wokwi, so on the bench Node A can send that same command to itself: the CAN loopback brings it back and Node A answers it exactly as it would answer the dash. This uses the normal Node A setup (env **node_a** and `wokwi/node_a/wokwi.toml`).

1. **Refused while the engine turns.** The clock generator makes the "engine" run at 3000 RPM, so type `dash install oil on`. Within a second you should see:

   ```
   dash: sent 0x602 set installed change=0x0008 on=0x0008; watch for the [CMD] and [RX] 0x681 lines
   [RX] 0x602 x1 CMD from=2 to=1 SET_INSTALLED change=0x0008 on=0x0008 token=1
   [CMD] from node 2: set installed change=0x0008 on=0x0008 -> engine running, installed now 0x....
   [RX] 0x681 x1 REPLY from=1 to=2 SET_INSTALLED result=engine running installed=0x.... token=1
   ```

   Node A said no, and oil pressure is unchanged (`sensors` shows it as before).
2. **"Stop the engine".** Type `install rpm off` (Node A can no longer see the engine turning, so it treats it as stopped), then `dash install oil on`. This time: `-> ok`, `result=ok`, and the installed number now includes the `0x0008` bit. `sensors` shows `oil ON`, and the `[RX] 0x102` line shows `oil_psi` at about 40 psi.
3. Type `dash install oil off`: `result=ok`, `sensors` shows `oil off`, and the `[RX] 0x102` line shows `oil_psi=--(n/f)` (not fitted, no warning).
4. Type `dash install all off`, then `sensors`: every channel is off. Then `install all on` (or `install rpm on` plus the ones you had) to put things back.
5. Within 4 seconds of each change the `[RX] 0x1F0 ... SENSOR_SETUP installed=0x....` line shows the same list: that's what the dash reads.
6. Stop and start the simulator: the last change is still there (it's saved in Node A's memory).

What the codes mean: `0x0001` RPM, `0x0008` oil pressure, `0x1FFF` everything. The full bit list is in [the CAN map](https://github.com/pilkeja/ESP32Porsche914/blob/main/docs/can_map.md#commands).

## 14. Try garage Wi-Fi (download the logs in your browser)

Wokwi can't make a Wi-Fi hotspot, so in the simulator Node A joins Wokwi's own pretend network instead, and Wokwi passes its web page through to your PC at `http://localhost:8180/`. This uses the normal Node A setup (env **node_a** and `wokwi/node_a/wokwi.toml`). Make sure the simulator has run at least once before, so there are a few logs on the pretend SD card.

There's a small **slide switch** above the clock generator: left = engine running (3000 RPM, as before), right = engine stopped. Next to it is the **key switch**: left = key on (the default), right = key off. A session needs both the engine stopped and the key off.

1. Start the simulator and type `wifi status`. You should see `Garage Wi-Fi: off` and `passwords Wi-Fi NOT SET, web page NOT SET`.
2. Type `wifi webpass set`, press Enter, then type a password of 8 or more characters (it isn't shown) and press Enter. You should see `Web password saved (only a salted hash is kept).` It's remembered after a restart.
3. Type `wifi on wokwi`. Because the key is on, you should see `[WIFI] session waiting: key on`. Wi-Fi stays off.
4. Slide the engine switch to the **right** (engine stopped). Nothing changes yet: the key is still on. Now slide the key switch to the **right** (key off): `[PWR] key off`, `[LOG] key off: LOG000nn.LOG closed` and `[PWR] key off, garage Wi-Fi: supply held` (the green **Supply held** LED stays on). About 5 seconds later: `[WIFI] session on`, `[WIFI] joining Wokwi-GUEST (Wokwi)...`, then `[WIFI] joined Wokwi-GUEST as 10.13.37.2. In Wokwi open http://localhost:8180/ on your PC` (the number may differ).
5. Open `http://localhost:8180/` in your browser. You get a login page. Try a wrong password first: `Wrong password.` Then the right one: a list of logs, newest first, with sizes. The newest says `recording`.
6. Click a `.LOG` name: it downloads (the newest log is no longer marked `recording`, because it was closed at key-off). Open it in VS Code: candump lines like `(0000000012.345678) can0 100#... T`. Click `.TXT` for the note. The console shows `[WIFI] download LOG000nn.LOG (... bytes)`.
7. Click **Delete** next to an older log and confirm: `Deleted LOG000nn.LOG.` The `recording` one has no Delete button.
8. Slide the **engine** switch back to the **left** (engine running). Straight away: `[WIFI] session off: engine turning` and `[WIFI] radio off`. Reloading the page fails. That's the safety rule: Wi-Fi never stays on with the engine turning. A second later `[PWR] supply released (garage session ended)` and the green LED goes out. Slide the key switch back to the left (key on) and a new log starts.
9. Type `wifi status` again: it shows how many sessions, downloads and wrong passwords there were since boot.

Also worth a try: `wifi on wokwi` and then `wifi off` (`[WIFI] session off: switched off`); or leave the page alone for 15 minutes with the engine stopped and the session closes by itself (`no device for 15 min`).

**Try the dash's switch:** first set both passwords (`wifi pass set` and `wifi webpass set`), then slide the engine switch to the **right** (stopped), leave the key switch on the **left** (key on) and type `dash wifi on`. Node A sends itself the message the dash would send: `[CMD] from node 2: garage Wi-Fi on -> ok`, then `[WIFI] session waiting: key on`. `dash wifi off` ends it: `[WIFI] session off: switched off`. With the engine switch on the left (running), "on" is refused instead: `-> engine running`. Leave the key on for this test, because this switch asks for the real hotspot, which Wokwi can't make.

**What Wokwi can't show:** the real hotspot (`wifi on` without `wokwi`, with a Wi-Fi password set using `wifi pass set`), joining it from your phone, and real download speed. Those wait for a real board after its self-test. In the car it also needs the latched supply (built after the board self-test).

## 15. Try a signed firmware update over Wi-Fi

This uses the same setup as section 14 (env **node_a**, `wokwi/node_a/wokwi.toml`, web password already set).

**Once: make your signing key.** In the PlatformIO sidebar (the ant icon) open **node_a > Custom > OTA: make signing key**. The terminal ends with `OTA: new signing key made.` and the two file locations (a `.p914` folder in your home folder, outside the project). Then build with the ✓ button. The build output should include `OTA: firmware will accept updates signed with ...` and `OTA: signed update file: ...firmware_signed.bin`.

Don't rebuild while the simulator runs in the steps below: Wokwi restarts with the new build and you lose the test.

1. Start the simulator. Near the top of the console: `[OTA] running p914-node-a build 2026-12-.. ..:.. UTC from app0`. (If it says `no signing key built in`, the key step above didn't run before the build.)
2. Type `wifi on wokwi`, slide both switches to the **right** (engine stopped, key off), wait for `[WIFI] joined Wokwi-GUEST`, open `http://localhost:8180/` and log in.
3. Under **Firmware**, choose `firmware_signed.bin` from your project's `.pio\build\node_a\` folder and press **Upload**. It's the same build that's already running, so after the upload you should see `Not installed: not newer than the running firmware (ota allow-downgrade to allow).` That's the "no accidental downgrades" rule working. The console shows `[OTA] refused: ...`.
4. In the console type `ota allow-downgrade`, then upload `firmware_signed.bin` again. The console counts up (`[OTA] 262144 of ... bytes` and so on; it can take a minute in the simulator) and ends with `[OTA] installed build ..., signature OK. It starts at the next restart.` The page shows a **Restart now** button.
5. Press **Restart now**. The console shows `[OTA] restarting into the new firmware`, Node A restarts, and then `[OTA] running p914-node-a build ... from app1 (new: confirming after 60 s)`. Note it now says **app1**, the other slot. Also `Power: ... hold already on (kept through the restart)` and `[PWR] key off, new firmware confirming: supply held`: the green LED never goes out.
6. Wait a minute: `[OTA] new firmware confirmed: it ran 60 s ...`, then `[PWR] supply released (new firmware confirmed)` and the LED goes out. Type `ota status` to see it confirmed.
7. Now try a file without your signature: type `ota allow-downgrade`, start Wi-Fi again (`wifi on wokwi`, both switches still right, log in) and upload plain `firmware.bin` from the same folder. You should get `Not installed: bad signature: not signed with your key, or the file was changed.` Nothing is installed.

**What Wokwi can't show:** a real crash after an update rolling back to the old firmware (that's tested on a real board after its self-test), and real upload speed.

## 16. Try key-off power handling

This uses the normal Node A setup again. There's a **key switch** (left = key on, the default) and a green **Supply held** LED on the MCP23008 expander chip below the SD card. Wokwi can't really switch the power off, so the LED shows what would happen in the car.

1. Start the simulator with the key switch on the **left**. You should see `Power: ignition sense GPIO47 (low = key on), supply hold expander MCP23008 at 0x20 found`, then `[PWR] key on` and `[PWR] key on: supply held`. The LED is on and the logger writes `[LOG] writing /P914/LOG000nn.LOG`.
2. Type `power`: `Power: key on, key on for .. s, supply hold on` and `expander MCP23008 at 0x20 answering, 0 errors`.
3. Slide the key switch to the **right** (key off). Within a fraction of a second: `[PWR] key off`, `[LOG] key off: LOG000nn.LOG closed`, then `[PWR] supply released (log closed). In the car the telemetry nodes switch off now; on the bench Node A keeps running.` The LED goes out.
4. Slide it back to the **left**: `[PWR] key on`, the LED comes on and a new log file starts (`[LOG] writing ...` with the next number).
5. Click the expander chip and set **Fault** to 1 (no answer). Within a second or two: `[PWR] supply hold expander (MCP23008 at 0x20) NOT answering: the supply follows the key`. Set it back to 0: `... answering`. Nothing else stops: missing power board = no hold, nothing worse.

**What Wokwi can't show:** the real latched relay, the car supply and real ignition noise. Those get checked on the bench once the board has passed its self-test.

## 17. Try the air sensor and the fuel blend

The diagram has a pretend BME280 air sensor at the bottom left (below the supply hold chip). It has sliders for **Air temperature**, **Air pressure** and **Humidity**, and a **Fault** slider.

1. Start the simulator. The first air line comes right at the start and shows dashes (`baro_hpa=--(n/f)`, the chip hasn't measured yet). About 10 seconds in you should see `[RX] 0x106 x1 AIR baro_hpa=1013.2(ok) air_c=22.5(ok) humidity%=45.0(ok) seq=1`; it repeats every 10 s. Type `air` for `air: BME280 at 0x76 (chip ID 0x60)` and the latest reading.
2. Click the chip while the simulation runs and move **Air pressure** to 950 and **Air temperature** to 35. Within about 10 seconds the next `AIR` line follows, and `air` shows it at once (give it 2 seconds).
3. Set **Fault** to 2: the chip pretends to be a BMP280. Within 10 seconds `air` says `no humidity` and the AIR line shows `humidity%=--(n/f)`. Set it to 1 (no answer): after about 6 seconds `air` shows `last read FAILED` and the next AIR line shows `(fault)` on the values. Back to 0 and within a few seconds it recovers and shows `(ok)` again.
4. Fuel: you will see `[RX] 0x107 x1 FUEL not set seq=0` at the start (it repeats every 30 s). Type `fuel` for `fuel: not set`. Type `fuel 25 110 93`: `fuel: 75% 93 + 25% 110 ... estimate 97.3 octane`, and a `[RX] 0x107 ... FUEL 25% of octane 110 + 75% of octane 93, est 97.3 octane` line right away (not 30 s later).
5. Try the dash's way: type `install rpm off` (so Node A sees the engine stopped), then `dash fuel 100 110 93`. You get `[CMD] from node 2: set fuel 100% of 110 / 93 -> ok` and an `[RX] 0x681 ... SET_FUEL result=ok` line. Do it with the engine "running" (`install rpm on`) and the answer is `engine running` and the blend does not change.
6. Check the log: stop the simulator and open `wokwi/sdcard/P914/LOG00001.TXT` (a later number if you ran before). It ends with a `[p914_log_info]` block with `fuel_set=1`, `fuel1_pct=100` ..., `baro_hpa=` and `air_temp_c=`. Stop and start the simulator: the fuel is still set (it's saved in Node A's memory), and the new note shows it from the start.

What Wokwi can't show: the real chip's accuracy, heat in the engine bay and the mounting spot. Those get checked on the real board.

## 18. Try the GPS node (Node F)

1. In the blue bar at the bottom, click the environment name and pick **env:node_f_wokwi**. Click **✓** to build. It should end with **SUCCESS**.
2. Press **F1** > **Wokwi: Select Config File** > `wokwi/node_f/wokwi.toml`.
3. **F1** > **Wokwi: Start Simulator**.

You should see `=== P914 Node F - GPS ===`, the board check, `GPS: started ...`, and every 5 seconds a line starting with `[GPS] link=`. After a few seconds it should show a 3D fix, satellites and a speed. Click the pretend GPS while it runs for its sliders: change **Speed**, **Satellites** or **Fix** and the next line follows. Set **Fault** to 1 (unplugged) and the fix goes away; back to 0 and it returns by itself.

When you're done, switch back to **env:node_a** and `wokwi/node_a/wokwi.toml`.

## 19. Try the supply monitor (volts and amps feeding the nodes)

This uses the normal Node A setup (**env:node_a**, `wokwi/node_a/wokwi.toml`). A pretend INA226 module sits at the bottom left, below the air sensor, with sliders for **Supply volts**, **Current** and **Fault**.

1. Start the simulator. Within a couple of seconds you should see, once a second, `[RX] 0x108 x2 SUPPLY supply_mv=13800(ok) current_ma=1500(ok)`.
2. Type `ina`: `ina: INA226 at 0x40 (die ID 0x2260), shunt 10 mOhm`, then `ina: 13.80 V  1.500 A  20.7 W`.
3. Click the module and move **Supply volts** to 12 and **Current** to 3: the next line shows `supply_mv=12000(ok) current_ma=3000(ok)`.
4. Move **Current** to 10: `current_ma=8192(fault)`. That's the module's limit, about 8.2 A. The volts stay `(ok)`. Move it back.
5. Set **Fault** to 1 (no answer): within about a second both values say `(fault)` and keep their last numbers. Back to 0 and they return to `(ok)` by themselves.
6. Stop the simulator, set `"fault": "1"` for `feed_ina` in `wokwi/node_a/diagram.json` and start again: `supply_mv=--(n/f) current_ma=--(n/f)`, and `ina` says `not fitted`. Nothing counts it as a fault. Put it back to `"0"`.

## Things that are normal in Wokwi