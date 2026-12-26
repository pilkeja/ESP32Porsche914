# Knock sensing (Node E)

Knock (also called detonation or pinking) is fuel going off with a bang instead of burning smoothly. A little now and then does no harm, but steady knock under load can crack ring lands and hole pistons, and on a hot air-cooled engine you often can't hear it over the noise. Node E listens for it and tells you on the dash, so you can back off, richen up or retard the timing yourself.

**It only watches.** Node E never changes the timing and never cuts anything, and nothing it sends on the CAN bus can.

## Why it has its own little computer

Node A already uses every spare pin, and knock needs two more pins with very precise timing. A second ESP32 board of the same kind costs about $15, runs the same self-test, and keeps the knock timing away from everything else Node A is busy with. Suspension (Node D) is a separate, much later job.

## The parts

| Part | What it does |
|---|---|
| Two Bosch knock sensors (0 261 231 006 type) | Small microphones that bolt to the engine. One on each side: **bank 1** hears cylinders 1 and 2, **bank 2** hears cylinders 3 and 4 |
| TPIC8101 chip | A chip made for exactly this job: it filters the sensor signal down to the knock frequency and measures how loud it is |
| The ESP32 (Node E) | Works out when to listen, learns what normal sounds like, decides what is knock, and puts it on the CAN bus |
| A pickup from the ignition | The same kind of circuit as Node A's RPM input, so Node E knows exactly when each spark happens |

## How it listens

1. **Every spark** tells Node E a cylinder is about to fire.
2. Node E **opens a short listening window** from 20 to 80 degrees of crank rotation after the spark, which is where knock happens. It works out the timing from the current RPM, so the window follows the engine at any speed.
3. The chip **filters for the knock "ring"**. Every cylinder rings at a frequency set by its bore: about 5.4 kHz for your 103 mm bore. The chip listens only around that frequency, which cuts out most valve and fan noise.
4. Node E **compares the result with normal**. It learns how loud the engine normally is, separately for every 500 RPM band (an engine at 5000 RPM is much noisier than at 2000). A reading twice as loud as normal (the threshold) counts as a knock.
5. It **takes turns**: one spark it listens to bank 1, the next to bank 2.

It only listens between 1500 and 7000 RPM. The first time the engine reaches a new RPM band after start-up, Node E spends a moment learning that band before it can flag knock there.

## What you'll see

| What | When |
|---|---|
| A knock bar for each side on the Peaks screen | Always, while the engine is running in range |
| Amber **KNOCK** banner, naming the side | Any knock in the last second |
| Red **HEAVY KNOCK** alert, flashing ring and buzzer | Knock 3 or more times a second, for 2 seconds |
| Highest reading and a knock count per side on the Peaks screen | Until you reset the peaks |

The dash's side of this is now built and tested on the PC: the bars, both alerts, the Peaks numbers and a "KNOCK NODE LOST" warning if Node E goes quiet. The dash screens now run on the real board, but knock hasn't been tried between real boards yet (see the [[Roadmap]]). Node E sends one knock level for the whole engine, so the dash works out the side from which bank's knock count went up in the last 2 seconds; if both did, the banner just says KNOCK. The SD black box records all of it automatically, so you can look back at exactly where and when it knocked.

## What it can and can't tell you

- It tells you **which side** knocked, not which cylinder. That would need an extra sensor on the camshaft.
- The settings are **starting points**. The right filter, gain and threshold for your engine get fine-tuned on the road from logged data.
- If a sensor wire falls off, that side shows a **fault**, not "no knock". If the chip stops answering, both sides show a fault.
- The knock board sits inside the cabin, so each sensor's shielded cable runs through the firewall (a few metres). Keep it away from the spark plug leads, and check the signal for noise once it's on the engine.

## Changing the settings

Type these into Node E's serial monitor (USB or Wokwi). Every change is checked, saved on Node E and used straight away.

| Command | What it does |
|---|---|
| `knock` | Shows both sides, the RPM, the learned noise level and the current settings |
| `install 1 off` / `install 2 on` | A side without a sensor fitted is shown as "not fitted" instead of a fault |
| `window 20 80` | Listening window, degrees after the spark |
| `bore 103` | Sets the filter from your bore size |
| `filter 5.48` | Sets the filter directly, in kHz |
| `gain 1.0` | Raise if quiet readings sit near zero, lower if loud ones max out |
| `threshold 2.0` | How many times louder than normal counts as knock |
| `rpm 1500 7000` | The RPM range it listens in |
| `defaults` | Back to the starting settings |

The detailed design (wiring, pins, timings, fault rules) is in [`docs/architecture.md`](https://github.com/pilkeja/ESP32Porsche914/blob/main/docs/architecture.md#node-e-knock-monitor), and the messages in [`docs/can_map.md`](https://github.com/pilkeja/ESP32Porsche914/blob/main/docs/can_map.md).
