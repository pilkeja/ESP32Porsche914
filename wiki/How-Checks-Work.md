# How the automatic checks work

Every pull request (PR) is built and tested by GitHub on its own computers. You don't need a compiler on your PC to know whether a change is sound: GitHub shows a green tick or a red cross on the PR.

## What gets checked

| Check | What it does | Why it matters |
|---|---|---|
| **Build node_a** | Builds the normal Node A firmware | Proves the code that goes on the board compiles |
| **Build node_a_bringup** | Builds the board self-test firmware | The self-test must always be ready to flash on a new board |
| **Build node_a_bringup_wokwi** | Builds the simulator version of the self-test | Keeps the Wokwi bring-up working |
| **Build node_b_bringup** | Builds the dash board's self-test | The dash board can't be simulated, so this proves its self-test is ready to flash |
| **Build node_b** | Builds the dash firmware (the screens on the real board) | Proves the dash firmware is ready to flash |
| **Native unit tests** | Runs all the PC unit tests (CAN messages, RPM maths, self-test rules, analog scaling, thermocouple and oil temp / fuel level maths, SD log format, dash logic) | Catches logic mistakes without any hardware |
| **Dash screens** | Draws every dash screen to a picture, using the real dash code and pretend car data, and attaches the pictures to the run | The simulator can't run the dash display, so this is how you see the screens before the hardware arrives |
| **CAN database check** | Opens the CAN message file used by PC tools (`p914.dbc`) and compares it with the firmware's message list | Keeps the CAN map, the DBC file and the code in step |

The checks run on every PR, every time new commits are pushed to it, and on every merge into `main`. A full run takes a few minutes; the first run after a toolchain change takes longer because GitHub has to download the ESP32 tools again.

## The Testing panel in VS Code

The unit tests are PC tests: they run on your computer, not on the ESP32. In VS Code's **Testing** panel (the flask icon) they now appear only under **native**; the board setups skip them, so you won't see a wall of red failures there any more.

To run them on your own PC you need a C++ compiler for Windows (**MinGW-w64**), which isn't installed yet, so on your PC they will fail with a "gcc not found" style error. That's expected and harmless. **GitHub's checks are the source of truth**: they run the same tests on every PR, so you don't need to run them locally.

## Where to see the result

- **On the PR page:** scroll to the bottom, above the merge button. A green tick and "All checks have passed" means everything built and every test passed. A red cross means at least one failed; click **Details** next to it to see the log.
- **On the Actions tab:** [github.com/pilkeja/ESP32Porsche914/actions](https://github.com/pilkeja/ESP32Porsche914/actions) lists every run. Click a run, then a job, to read its output.

## Looking at the dash screen pictures

1. On the PR page, click **Checks** (or open the run from the Actions tab).
2. Click **Summary** at the top left of the run.
3. Scroll to **Artifacts** at the bottom and click **dash-screens**. A zip file downloads.
4. Open the zip: there is one picture per screen and `contact_sheet.png` with all of them side by side.

The latest pictures are also kept in [`docs/screens`](https://github.com/pilkeja/ESP32Porsche914/tree/main/docs/screens) and on the [[Dash Display|Dash-Display]] page.

## What green does and doesn't mean

Green means the code compiles for every board setup and all the PC tests pass. It does **not** mean the change has been tried in Wokwi or on a real board. You still follow the [[Testing in Wokwi|Testing-in-Wokwi]] steps for each PR, and the [[hardware gate|Roadmap]] still applies.

## If a check is red

Don't merge. Tell Claude in the PR's thread which check failed (or just "CI is red on PR N"); it reads the log and pushes a fix to the same PR, and the checks run again by themselves.

The details of the setup are in `.github/workflows/ci.yml` and `tools/check_dbc.py` in the repository.
