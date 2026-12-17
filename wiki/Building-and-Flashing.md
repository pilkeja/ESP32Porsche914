# Building and flashing the boards

How to build the firmware and put it on a real board yourself, from VS Code. This page covers what every node has in common; each node has its own page with its exact steps:

| Node | Board | Page |
|---|---|---|
| A, engine | ESP32-S3 DevKitC-1 N16R8 | [[Build Node A\|Build-Node-A]] |
| B, dash | Waveshare ESP32-S3-Touch-LCD-2.8C | [[Build Node B\|Build-Node-B]] |
| C, security | LILYGO T-SIM7000G (moving to the T-SIM7080G) | [[Build Node C\|Build-Node-C]] |
| E, knock | ESP32-S3 DevKitC-1 N16R8 (same as Node A) | [[Build Node E\|Build-Node-E]] |
| F, GPS | ESP32-S3 DevKitC-1 N16R8 | No firmware yet: it's still a plan ([[GPS Node\|GPS-Node]]) |

## Words you'll see

- **Build:** turn the code into firmware on your PC. Nothing touches the board.
- **Upload (flash):** copy the firmware onto the board over USB. It replaces whatever was there before.
- **Serial monitor:** a text window showing what the board prints, where you can also type commands.
- **Env (environment):** which firmware you're building. Each node has a few, such as `node_a` (the real firmware) and `node_a_bringup` (the self-test). You pick one before you build.
- **Bring-up:** the full self-test firmware. Every new board gets it first, and it saves a "passed" record on the board.
- **Boot check:** the short self-test that the real firmware runs at every start. If it fails, the node won't run.

## One-time setup

1. Install **VS Code** and the **PlatformIO IDE** extension (Extensions icon on the left, search, **Install**).
2. Get the project onto your PC and open the folder in VS Code (same as part 1 of [[Testing in Wokwi|Testing-in-Wokwi]]).
3. The first build downloads the tools and takes a few minutes. Later builds are much faster.

## The PlatformIO buttons

They sit in the blue bar along the bottom of VS Code. Hover over any of them to see its name.

| Button | What it does |
|---|---|
| **✓** | Build |
| **→** | Upload (builds first if needed) |
| **🗑** (bin) | Clean: throw away the last build. Use it if a build acts strangely |
| **🔌** (plug) | Serial monitor |
| **>_** | PlatformIO terminal, where you can type `pio` commands |
| **env:…** | The env switcher: click it and pick the firmware you want |

## The same five steps for every node

1. **Pick the env.** Click **env:…** in the blue bar and choose one, for example `env:node_a_bringup`. The node pages tell you which.
2. **Plug in the board** with a cable that carries data (some cheap cables only charge), into the USB port the node page names.
3. **Build:** click **✓**. Wait for **SUCCESS** in green. Yellow warnings from our own files are worth reporting.
4. **Upload:** click **→**. It ends with **SUCCESS** and the board restarts on its own.
5. **Watch it:** click **🔌**. Press the board's **RESET** (or **RST/EN**) button to see the start-up from the beginning. To close the monitor, click in it and press **Ctrl+C**, or click the bin icon on the terminal.

The monitor has to be closed before you can upload. If an upload says the port is busy, close the monitor and try again.

## More than one board plugged in

When you click **→**, PlatformIO picks a USB port by itself. With two boards connected it can pick the wrong one and overwrite the other board's firmware. You have two ways to avoid that:

- **Easiest:** unplug every board except the one you're flashing.
- **Or name the port:** open the PlatformIO terminal (**>_**) and type the commands yourself:

```
pio device list
pio run -e node_b -t upload --upload-port COM4
pio device monitor -p COM4 -b 115200
```

`pio device list` shows each port with a description. Our boards show up as **USB-Enhanced-SERIAL CH343** or **CP210x** (ignore the "Bluetooth" ones). Unplug a board and run it again to see which COM number disappears: that's the one. A board usually keeps its COM number when it goes back in the same USB socket.

Use the PlatformIO terminal (**>_**) for these commands. In a normal terminal Windows may answer "pio is not recognised".

## Which firmware, when

| Situation | Flash this |
|---|---|
| A board you've never used | The node's **bring-up** firmware, every time |
| Bring-up passed | The node's real firmware |
| After a repair, a wiring change on the board, or a scare (a wrong voltage on a pin) | Bring-up again |
| Before the board goes in the car | Bring-up again |

The real firmware checks for the "passed" record. In the car (live mode) a board without one refuses to run.

## Reading the results

Every check prints one line:

- **[PASS]:** fine.
- **[WARN]:** worth knowing, but not a fault. Example: `can_bus` warns on the bench because there's no other node to answer.
- **[FAIL]:** something is wrong. The text at the end of the line says what to look at.
- **[SKIP]:** not tested on this board or in this set-up.

Bring-up finishes with a **RESULT** line that repeats every few seconds. A boot check that fails stops the node from running and keeps printing the reason every 5 seconds.

## The PC tests

The shared logic (CAN messages, the alert rules, the knock maths and so on) has tests that run on your PC, with no board at all. In the PlatformIO terminal:

```
pio test -e native
```

Every test should say **PASSED**. They need a C compiler on the PC. If yours doesn't have one, GitHub runs the same tests on every pull request ([[How Checks Work|How-Checks-Work]]).

## Making a change yourself

Where the code lives:

| What | Where |
|---|---|
| A node's firmware | `src/node_a/`, `src/node_b/`, `src/node_c/`, `src/node_e/` |
| Which pin is wired to what | `pins.h` in that node's folder |
| Settings you might tune (timings, limits) | `config.h` in that node's folder |
| Code every node shares (CAN messages, self-test rules, the dash logic) | `lib/p914_…` |

The order that keeps a board safe:

1. Change the code.
2. **Build** (✓) the env for that node.
3. Run the **PC tests** (`pio test -e native`).
4. Try it in **Wokwi** if the node has a simulator build ([[Testing in Wokwi|Testing-in-Wokwi]]).
5. Only then **upload** it to a board that has passed bring-up.

Changes go into the project through a pull request ([[How We Work|How-We-Work]]).

## When it goes wrong

| What you see | Try this |
|---|---|
| The board doesn't appear in `pio device list` | Another cable (it may be charge-only), the other USB port on the board, or another socket on the PC |
| `Failed to connect to ESP32` during upload | Hold the board's **BOOT** button, tap **RESET**, let go of **BOOT**, then upload again |
| Port busy or "Access is denied" | Close the serial monitor (and any other program that uses the port), then try again |
| Unreadable characters in the monitor | It isn't at 115200. Close it and reopen it with **🔌**, which uses the right speed |
| You flashed, but the board still acts as before | Check the env in the blue bar, and the port if more than one board is plugged in |
| The build fails after switching branches | Click the bin (Clean), then build again |
| `[FAIL]` in a self-test | Read the end of the line: it names the jumper, wire or part to check. Then see the node's page |
