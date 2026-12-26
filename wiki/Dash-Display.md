# Dash display (Node B)

Node B is the round 2.8" touch screen on the dash (Waveshare ESP32-S3-Touch-LCD-2.8C) plus the settings for a 28-LED shift light. It only listens to the CAN bus and shows what the other nodes measure. It can never affect how the engine runs. The design was agreed on 14 Dec 2026; the full detail is in `docs/node_b_ui.md`.

## Screens

Five main screens, so everything you need while driving is close at hand. Swipe left or right to move between them. Dots along the bottom show where you are. The start-up check is not part of that loop: it only shows when the dash powers up.

**Start-up check:** after the splash, the dash lists every node and sensor with a status (green OK, grey waiting, red lost or fault, grey N/A for anything you haven't fitted). It takes 5 seconds by default (change it in Settings, 3 to 20 s) and then opens Home. If something is lost or faulty it stays on that page until you tap.

| # | Screen | Shows |
|---|---|---|
| 1 | Home | RPM gauge with the gradient sweep, MPH in the centre ring, fuel, oil temperature, cylinder head temperature (the hotter pair, named 1-2 or 3-4) and battery |
| 2 | Critical | Oil pressure and temperature, fuel pressure, both cylinder head temperatures (cylinders 1-2 and 3-4) and exhaust temperature. Trans temp and the second exhaust temperature (cylinders 3-4) show up once those sensors are switched on. The exhaust warning watches whichever of the two exhaust temperatures is hotter. |
| 3 | Engine tuning | Air/fuel ratio, manifold pressure and throttle position |
| 4 | Peaks | Knock for each side of the engine at the top (a knock matters), then highest RPM (an over-rev past 8500 counts too), speed and temperatures and lowest and highest oil pressure. Hold 2 s to reset. |
| 5 | Diagnostics | Which nodes are online, security state, faults, GPS satellites, volts and amps feeding the nodes, CAN counters |

Settings (screen brightness, shift light, start-up check time, which sensors are fitted and the fuel blend that goes into the logs) open only when the car is stopped. Changing the shift point, units and alert limits there is planned. Units are MPH, psi and Fahrenheit.

## How it looks

James drew the look he wants: a dark round face with a red ring of tick marks, a title tab at the top, big white numbers, and bars made of small segments that fade from green to amber to red. These pictures guide the screen design; the written design in `docs/node_b_ui.md` still decides what each screen shows.

| Home | Engine tuning |
|---|---|
| ![Home gauges](https://raw.githubusercontent.com/pilkeja/ESP32Porsche914/main/docs/graphics/home-gauges.jpeg) | ![Engine tuning](https://raw.githubusercontent.com/pilkeja/ESP32Porsche914/main/docs/graphics/engine-tuning.jpeg) |
| **Critical** | **Diagnostics** |
| ![Critical](https://raw.githubusercontent.com/pilkeja/ESP32Porsche914/main/docs/graphics/critical-screen.jpeg) | ![Diagnostics](https://raw.githubusercontent.com/pilkeja/ESP32Porsche914/main/docs/graphics/diagnostics.jpeg) |

The Sensors settings screen is in [`docs/graphics`](https://github.com/pilkeja/ESP32Porsche914/tree/main/docs/graphics) too. The screens now follow these pictures; the few places where James chose something different are listed in `docs/node_b_ui.md` under "Design references".

## The screens as built

These screens were redesigned to match James's pictures and approved by him in chat (20 Dec 2026).

These are the real dash screens, drawn by the actual dash code with made-up car data. The simulator can't run this display, so GitHub draws them on every change instead (see [[How Checks Work|How-Checks-Work]]). Colours and brightness will be fine-tuned on the real screen.

| Home | Start-up check | Critical |
|---|---|---|
| ![Home](https://raw.githubusercontent.com/pilkeja/ESP32Porsche914/main/docs/screens/02_home_rpm.png) | ![Start-up check](https://raw.githubusercontent.com/pilkeja/ESP32Porsche914/main/docs/screens/00_startup_check_2.png) | ![Critical](https://raw.githubusercontent.com/pilkeja/ESP32Porsche914/main/docs/screens/04_critical.png) |
| **Engine tuning** | **Peaks** | **Diagnostics** |
| ![Engine tuning](https://raw.githubusercontent.com/pilkeja/ESP32Porsche914/main/docs/screens/07_tuning.png) | ![Peaks](https://raw.githubusercontent.com/pilkeja/ESP32Porsche914/main/docs/screens/08_peaks.png) | ![Diagnostics](https://raw.githubusercontent.com/pilkeja/ESP32Porsche914/main/docs/screens/09_diagnostics.png) |
| **Settings > Sensors** | **Critical alert** | **After a tap** |
| ![Sensors](https://raw.githubusercontent.com/pilkeja/ESP32Porsche914/main/docs/screens/10_settings_sensors.png) | ![Critical alert](https://raw.githubusercontent.com/pilkeja/ESP32Porsche914/main/docs/screens/11_alert_critical.png) | ![Acknowledged](https://raw.githubusercontent.com/pilkeja/ESP32Porsche914/main/docs/screens/12_alert_acknowledged.png) |
| **Warning banner** | **Sensor fault** | **Key-on, engine node not heard yet** |
| ![Node lost](https://raw.githubusercontent.com/pilkeja/ESP32Porsche914/main/docs/screens/13_node_lost.png) | ![Sensor fault](https://raw.githubusercontent.com/pilkeja/ESP32Porsche914/main/docs/screens/06_critical_fault.png) | ![Waiting](https://raw.githubusercontent.com/pilkeja/ESP32Porsche914/main/docs/screens/01_home_waiting.png) |
| **Settings** | **Settings > Fuel** | **Settings > Wi-Fi** |
| ![Settings](https://raw.githubusercontent.com/pilkeja/ESP32Porsche914/main/docs/screens/15_settings.png) | ![Fuel](https://raw.githubusercontent.com/pilkeja/ESP32Porsche914/main/docs/screens/16_settings_fuel.png) | ![Wi-Fi](https://raw.githubusercontent.com/pilkeja/ESP32Porsche914/main/docs/screens/22_wifi_on.png) |

All of them, including the start-up splash and the boot-check failure screen, are in [`docs/screens`](https://github.com/pilkeja/ESP32Porsche914/tree/main/docs/screens). The repository only holds a plain "914" splash. Your own Porsche start-up picture stays on your PC: save it as `Graphics/porsche_splash.png` and your own builds show it for 3 seconds. It is never uploaded.

## Sensors you haven't fitted yet

Not every sensor will be there on day one, and that's fine. Each sensor has an **installed** switch on a Sensors screen (in Settings, so only when stopped). A sensor that's switched off is simply hidden: no dashes, no warnings. Once you fit a sensor and switch it on, losing it later raises a warning that names it. The list is stored on the engine node, so the log and the dash always agree. Tapping Save sends the change to the engine node, which only accepts it with the engine stopped; the line above the switches says **SAVED**, or tells you why not. The same screen has switches for the other boards (security, GPS, knock, chassis); those are remembered by the dash itself, and a board that starts talking is added on its own.

## Shift light

The strip is driven by the [[security board|Security-and-GPS]], because the dash board has no pin that can. The dash tells it over CAN whether the lights are on, how bright, and when to flash for an alert.

The big round RPM dial on the Home screen uses the same scale as the strip: 0 to 7500 RPM, yellow from about 5000, and the red zone and red ticks from 6500.

The LEDs fill from both ends like a bar graph, one pair per 464 RPM from 1000 RPM, and meet in the middle at 7500 RPM (your distributor limiter): green up to 5000 RPM, yellow up to 6500, then red. The next pair fades in smoothly as the RPM rises. They switch off if the RPM reading is lost or the engine stops, and sweep once at start-up so you can see every LED works.

## Alerts

- **Critical** (low oil pressure, very hot heads, engine oil or transmission fluid, overcharging): a thick red ring flashes around the edge of the screen, the alert and its value show in big type, the buzzer beeps and the shift light flashes red. A tap stops the flashing and the beeps; the ring turns thin, so you can read the whole screen, and stays until the problem is gone. If more than one critical problem is active, low oil pressure is always the one shown.
- **Warning** (things like low fuel, not charging, a lean mixture, a sensor fault or a node going quiet): an amber banner at the top, placed so it doesn't cover any readings. Over-rev is a warning too, but only above 7600 RPM. The distributor stops the engine at 7500, so the red zone up to 7500 is normal driving; a warning means the limiter is not doing its job or the reading is wrong.
- A broken or missing sensor shows grey dashes, never a believable but wrong number, and never sets off a false alarm.
- **Transmission temperature** warns above 250 F, where the fluid starts to degrade, and turns critical above 275 F, where it breaks down and can damage the seals. It has to stay that hot for 5 seconds first.
- **Knock** (from the knock node): an amber **KNOCK** banner naming the side, for example "KNOCK CYL 1-2", or a red-ring **HEAVY KNOCK** alert when it keeps knocking. The dash only shows it; nothing changes the ignition timing. See [[Knock Sensing|Knock-Sensing]].
- If the engine node goes quiet, the banner says so and stays up. The car's analog gauges remain the backup for everything critical.

## Security indicator

A small shield at the top of every screen tells you at a glance whether the immobilizer is on guard:

| Shield | Meaning |
|---|---|
| Green with a tick | Armed and working: the security node is healthy and connected |
| Grey outline | Disarmed |
| Red with a lock | The immobilizer is blocking a restart |
| Red with a lock and "!" | A stop command is waiting: the next restart will be blocked once the car is parked |
| Amber with "!" | Security can't be confirmed: the security node has gone quiet, reports a problem, or has lost its phone connection |
| Dim grey | The security node is still starting up |
| No shield | No security node fitted yet |

The Diagnostics screen also shows the security board's **cell signal** as four small bars in the SECURITY panel. One amber bar is weak, all dark means no network (texts won't get through), and no bars at all means the board hasn't reported a signal.

It only shows status. The dash can't arm, disarm or trigger the immobilizer, and it never stops the engine. Node C now reports its immobilizer state; until the modem step, "Armed" shows amber because there's no phone connection yet.

## Knock bars

On the Peaks screen each side of the engine gets a segmented bar, in the same style as the manifold pressure and throttle bars on Engine tuning. The bar shows how loud that side is compared with its normal noise. The knock threshold sits in the middle; the bar goes green, then amber, then red, and a small marker holds the loudest reading for a second so a short knock doesn't vanish before you see it. When the knock node isn't listening (engine stopped, or below 1500 RPM) the bar shows grey dashes; that's normal, not a fault.

## Speed (MPH)

The CAN counters on Diagnostics shorten big numbers (100k, 1.2M) so they stay readable on a long drive.

Speed and the satellite count come from the BN-220 GPS on its own small board, the [[GPS Node|GPS-Node]]. Until that board is on the bus, MPH shows dashes and Diagnostics says NOT FITTED under GPS satellites. When you plug it in, the dash finds it by itself: nothing to change or upload.

## Node supply (volts and amps)

Diagnostics shows **NODE SUPPLY** next to the GPS satellites: the voltage and current feeding the engine, knock and GPS nodes, measured by a small module on the engine node ([[Sensors]]). It says NOT FITTED until that module is wired in, then appears by itself. It is only information and never raises an alert.

## What is built and what is left

The "brains" of the dash are done and tested on the PC: the alert rules, the red ring and buzzer timing, the shift light pattern, the security shield, the knock bars, the peaks, the unit conversions, and how every value looks (white when fine, amber or red with its alert, grey dashes when the sensor is silent, hidden when not fitted). They're checked by automatic tests that feed in a pretend car (low oil, overheating, a sensor unplugged, a node going quiet and so on) and check the dash reacts the right way.

The screens themselves are built too, and GitHub draws pictures of them on every change (above). They run on the real board as well (see "Running the screens on the board" below). The shift-light LEDs are driven by the security board (wiring on [[Build Node C|Build-Node-C]]). What's left: setting the shift RPM, units and alert limits on the dash, and remembering the last screen. The details are in `docs/node_b_ui.md`.

## Testing the board (self-test)

Like every board, the dash gets a self-test before anything else runs on it. It's a small separate firmware, `node_b_bringup`, that checks the chip, its memory, the pins we use, the CAN controller, the board's own chips (touch, clock, motion sensor, I/O expander), and then asks you to help with the parts only a person can judge:

1. **Look:** the screen fades in showing red, green, blue and white bands.
2. **Listen:** two short beeps.
3. **Tap:** a yellow square appears in the middle; tap it.

At the end the screen turns **green** (pass) or **red** (fail), and you can draw on it with a finger to try the touch everywhere. The same result is printed on the serial monitor every 10 seconds and saved on the board.

You need the board on its own, the USB-C cable in the socket marked **UART**, and one jumper wire on the 12-pin header from **D-** to **D+**. Step-by-step instructions are in `docs/node_b_ui.md` ("Board bring-up").

## Running the screens on the board

Once the board has passed its self-test, the dash firmware `node_b` puts the real screens on it, with the redesigned look. It listens on CAN and shows whatever the other nodes send.

Every time it starts, it first runs a short version of the self-test (memory, CAN, screen, touch, and a check that the full self-test passed on this board). If anything fails, the screen shows **BOOT CHECK FAILED** with the reason and the dash doesn't run, so a faulty board never shows numbers you might trust.

Then your start-up picture (or a plain "914") shows for 3 seconds, the start-up check runs by itself and the Home screen opens. To go through the check by hand, touch the screen, then tap (or swipe left) for the next page, swipe right to go back, or hold your finger down to skip to Home. Swipe left or right to change screen, tap to acknowledge an alert, hold 2 seconds on Peaks to reset them, and hold 2 seconds on Diagnostics (with the car stopped) to open Settings; a line at the bottom of that screen reminds you. Buttons and touch hints are yellow so you can spot what you can press. There you can dim or brighten the screen itself, untick the SHIFT LIGHT box to switch the shift light off, slide its brightness up or down and set how long the start-up check takes; the dash remembers all four. The screen never goes completely dark, and while a critical alert is flashing it brightens to at least its normal level. The SENSORS button opens the Sensors screen, and WI-FI opens the switch for the garage Wi-Fi ([[Wi-Fi and Updates|Wi-Fi-and-Updates]]): it tells you what it is waiting for, then which network to join. A critical alert still flashes the strip at full brightness even if you have switched the lights off.

**On the bench, with no other node:** nothing is sending data, so every value shows grey dashes, the amber banner says **ENGINE NODE LOST**, and Diagnostics shows the engine node as lost and the dash itself as running. The Critical and Engine tuning screens say **NO SENSORS FITTED**, but you can still swipe to all five screens. That's all normal: the values come alive once Node A is connected over CAN. Keep the D- to D+ jumper on until a CAN transceiver is fitted: the start-up check needs it.

Step-by-step flashing instructions are in `docs/node_b_ui.md` ("Dash firmware").

## Setting the fuel blend

Settings > Fuel is where you tell the system what is in the tank: two fuels, each with an octane number (start points 110 and 93), and a slider for how much of the first one. The screen shows the mix in words ("75% 93 + 25% 110") and a rough octane estimate. Tap Save and the engine node remembers it and writes it into every log from then on. It only saves with the engine stopped, and you only need to touch it when the tank changes. The dash does not show air pressure or temperature; those are only logged.
