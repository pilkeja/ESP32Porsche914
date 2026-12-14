# Testing in Wokwi (Windows + VS Code)

Every change is tried in the Wokwi simulator before it's merged. Here's how to do it on Windows with VS Code and PlatformIO. You only do part 1 once.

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
=== P914 Telemetry Node A - RPM / CAN Loopback ===
Protocol version 1, node 1
CAN: started (500000 bit/s, TX=GPIO4 RX=GPIO5, ...)
Sensors: 2/2 initialized
```

Then, once a second, one summary line per message received, for example:

```
[RX] 0x100 x50 ENGINE ... rpm=3000(OK) ...
[RX] 0x101 x10 RPM_DETAIL ...
```

That means: the engine message 0x100 arrived 50 times in the last second with RPM at 3000 (from the 100 Hz clock generator in the diagram), and 0x101 arrived 10 times. No CAN error lines should appear. Each PR description tells you anything extra to look for.

## 6. Try a different RPM

Stop the simulator, click the clock generator in the diagram and change its frequency. RPM = frequency x 30 (two sparks per turn on a four-cylinder), so 200 Hz should read 6000.

## Things that are normal in Wokwi

- A "TX unconfirmed" counter going up is a Wokwi quirk, not a bug.
- Wokwi can't simulate the Node B display board, so that one is tested differently.

## Tests on the PC

There are also unit tests (`pio test -e native`). They need a C++ compiler (MinGW-w64) on Windows, so for now they are run automatically on our side and reported in each PR.
