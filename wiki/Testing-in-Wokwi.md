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

1. Open `diagram.json` once so Wokwi knows which project you're in.
2. Press **F1** and choose **Wokwi: Start Simulator**.
3. The serial monitor opens at the bottom.

## 5. What you should see (current main)

At start-up, a short banner like:

```
=== P914 Telemetry Node A - RPM, analog sensors, thermocouples / CAN Loopback ===
Protocol version 4, node 1
CAN: started (500000 bit/s, TX=GPIO4 RX=GPIO5, ...)
Thermocouples: SPI2 started (...)
Sensors: 12/12 initialized
```

Then, once a second, one summary line per message received, for example:

```
[RX] 0x100 x50 ENGINE ... rpm=3000(ok) ...
[RX] 0x101 x10 RPM_DETAIL ...
```

That means: the engine message 0x100 arrived 50 times in the last second with RPM at 3000 (from the 100 Hz clock generator in the diagram), and 0x101 arrived 10 times. No CAN error lines should appear. Each PR description tells you anything extra to look for.

## 6. Try a different RPM

Stop the simulator, click the clock generator in the diagram and change its frequency. RPM = frequency x 30 (two sparks per turn on a four-cylinder), so 200 Hz should read 6000.

## 7. Try the analog sensors

The diagram has one slider per analog sensor, to the right of the board: from top to bottom **5 V supply, throttle (TPS), MAP, oil pressure, fuel pressure, air/fuel ratio, battery**. Hover over a slider to see its name. All sensors start switched off, so first switch them on: click in the serial monitor, type `install all on` and press Enter. This is saved, so you only do it once per simulator (it survives restarts). Type `sensors` at any time to see every channel at once.

The values show up in the `[RX]` lines once a second (`0x100` for throttle and MAP, `0x102` for oil, fuel and AFR, `0x104` for the battery). The simulator's analog readings are not perfectly exact, so expect a few percent either way. Moving a slider all the way down simulates a broken wire, all the way up a short to 5 V. For the first minute after start-up, the AFR slider all the way down reads "not ready" instead of a fault, because a real wideband sits at 0 V while it warms up.

## 8. Try the thermocouples

Wokwi has no thermocouple chip, so the project brings its own pretend MAX31855: the three small chips to the left of the board, from top to bottom **CHT1, CHT2, EGT1**. They start at 185 C, 195 C and 650 C.

1. Switch them on (skip if you already typed `install all on`): type `install cht1 on`, `install cht2 on`, `install egt1 on`.
2. Watch the `[RX] 0x103 x5 TEMPS cht1_c=185(ok) cht2_c=195(ok) egt1_c=650(ok)` line, or type `sensors`.
3. Click a chip while the simulation runs to get its sliders: **Probe temperature**, **Chip temperature** and **Fault** (0 none, 1 probe open, 2 shorted to ground, 3 shorted to the supply, 4 no answer).
4. Set a Fault and, within about a second, that channel reads `--(fault)` in the 0x103 line, and `sensors` names the fault (`chip=open`, `short-gnd`, `short-vcc`, `no-response`). Set it back to 0 and the temperature returns at once.
5. Push CHT1 above 350 C, or a chip's own temperature above 125 C: that is a fault too (the CHT value is still shown).

Every fourth second a `THERMO_DIAG` line shows one thermocouple's details. The pretend chip is perfect, so it can't show real-world problems like ignition noise or a slightly inaccurate probe: those get checked on the real board.

## 9. Try the knock node (Node E)

Node E is a separate firmware with its own simulator setup.

1. **Build it:** click the PlatformIO icon (the alien head) on the left, open **Project Tasks > knock_wokwi > General** and click **Build**. Wait for **SUCCESS**.
2. **Pick its simulator setup:** press **F1**, choose **Wokwi: Select Config File** and pick `wokwi/knock/wokwi.toml`. (To go back to Node A later, pick the `wokwi.toml` at the top of the project.)
3. Open `wokwi/knock/diagram.json`, then **F1** > **Wokwi: Start Simulator**.

You should see:

```
=== P914 Node E - knock monitor ===
Protocol version 5, node 5, bench mode
Board check: PASS ...
CAN: started (500000 bit/s, TX=GPIO4 RX=GPIO5, self-test loopback)
Knock: TPIC8101 answered (filter 5.48 kHz, gain 1.000, window 20-80 deg, threshold 2.0x, 1500-7000 rpm)
```

Then every 5 seconds a line like:

```
[KNOCK] level=none rpm=3000 monitoring | bank1 OK bg=205 ev=0 | bank2 OK bg=205 ev=0 | chip=ok windows=... missed=0 | frames sent=... dropped=0
```

The clock generator makes 100 sparks a second (3000 RPM). The small chip to the left is the pretend knock chip. Click it while the simulation runs for its sliders: **Engine noise**, **Knock on bank 1**, **Knock on bank 2** and **Fault**.

| Try this | You should see |
|---|---|
| Nothing, first 2 seconds | Both banks `Stale` (learning), then `OK` with `bg` about 205 |
| Knock on bank 1 to 30 | `level=KNOCK`, then after about 2 s `level=HEAVY`; bank 1 `ev=` climbs, bank 2 stays 0 |
| Knock on bank 1 back to 0 | `level=none` again within about 2 s |
| Fault 2 (sensor 1 off) | Within about 2 s bank 1 shows `Fault`; type `knock` and it says `NO SIGNAL` |
| Fault 1 (chip not answering) | Within a second or two `chip=NO ANSWER`, both banks `Fault`. Back to 0 and it recovers within 2 s |
| Clock generator to 20 Hz (600 RPM) | `idle`, both banks `Stale`: below the 1500 RPM range |
| Type `knock` | Both banks, the learned noise and all settings |
| Type `threshold 3` | `Saved.`; the same knock slider now needs to go higher to count |

**What Wokwi can't show:** real engine vibration, the chip's filter and gain, the 8 MHz chip clock (switched off in the simulator build) and how well a sensor hears through the case. Those get tuned on the real engine, after the board self-test.

## Things that are normal in Wokwi