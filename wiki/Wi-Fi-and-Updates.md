# Wi-Fi and Updates (garage only)

> **Plan approved on 15 Dec 2026, all recommendations taken.** Step 1 is built: a garage session and log download on Node A, which you can try in Wokwi ([[Testing in Wokwi|Testing-in-Wokwi]], section 14). Signed firmware updates are next. The detailed spec is `docs/wifi_service.md` in the repository.

Every ESP32 in the car has Wi-Fi built in. This plan uses it for two garage jobs:

1. **Download the logs:** copy the SD card black box files from Node A to your phone or PC, without pulling the card.
2. **Update firmware:** install a new version on a node without plugging in a USB cable.

## The safety promise

- **Wi-Fi is off whenever the car can be driven.** It only comes on in a *garage session* that you start yourself, and only once the key is off and the engine is stopped. Node A checks this with its own wires (the ignition sense and RPM inputs), not with messages from other nodes. Turning the key on ends the session instantly and switches the radio off.
- **Wi-Fi can't change how the car runs.** Nothing on the Wi-Fi page can touch the ignition, the fuel or the immobilizer.
- **Why key off and not just engine off:** PerTronix warns that leaving the key on with the engine stopped can overheat the coil and damage the Ignitor. A garage session can last up to an hour, so it runs with the key off. A small "latched" power supply keeps the telemetry nodes awake for the session and then switches them off by itself.

## How a garage session would work

1. Ask for Wi-Fi: on the dash (Settings > Garage Wi-Fi) once the dash is built, or with the `wifi on` command over USB.
2. Turn the key off. Node A starts its own little Wi-Fi network called `P914-` plus four letters/digits.
3. Join it from your phone or PC with the Wi-Fi password you set on the board, then open `http://192.168.4.1/` and log in with the web password.
4. Download or delete logs, or upload a new firmware file.
5. The session ends by itself after 15 minutes with nothing connected, or 60 minutes in total, or as soon as the key is turned on.

There are no default passwords: Wi-Fi won't start until you've set both passwords over USB (`wifi pass set` for the Wi-Fi, `wifi webpass set` for the page). They're never stored in the project files, and the board only keeps a scrambled (hashed) copy of the web password.

On the page you'll see every log on the card (newest first, the one being recorded marked), and you can download a log or its little note file, or delete an old log after confirming. The log being recorded can be downloaded up to the last second but not deleted. Five wrong passwords lock the page for 15 minutes.

## Keeping updates safe

- **Signed firmware only.** You'll create a signing key on your PC once. Every firmware file you build gets signed with it, and the nodes only accept files with your signature. The private half of the key never leaves your PC (keep a backup on a USB stick), and it's never put in the project.
- **Right file for the right node.** A file built for the knock node can't be installed on Node A by mistake; the node checks before writing anything.
- **No accidental downgrades.** An older version is refused unless you allow it over USB first.
- **Automatic undo.** Each node keeps the previous firmware. A new version has to pass the board self-test and run cleanly for a minute before it's kept. If it fails or crashes, the node goes back to the old version by itself.

## The other nodes

- **Dash (Node B) and knock node (Node E):** later, you'd still only connect to Node A. You upload their firmware there, and Node A hands it to them. Each node checks your signature itself before installing.
- **Node C (immobilizer):** recommended to stay **USB only**, with its Wi-Fi switched off for good. It's the security node, so it shouldn't have a way in over the air.

## Decisions (James chose all the recommendations)

| | Question | Chosen |
|---|---|---|
| W1 | Car's own Wi-Fi network, or join your home Wi-Fi? | The car's own network: works anywhere, no home password stored in the car |
| W2 | Can Node C be updated over Wi-Fi? | No, USB only |
| W3 | How do the nodes stay powered with the key off? | A latched supply for Nodes A, B and E that switches itself off after the session |

## Build plan

1. Garage session and log download on Node A (testable in Wokwi and on the bench). **Built.**
2. Signed firmware updates for Node A.
3. The latched power supply and ignition sense (needed before it works in the car).
4. The dash's Garage Wi-Fi switch and Wi-Fi icon.
5. Updates for the dash and knock node through Node A.

In Wokwi, the simulator can't make a Wi-Fi hotspot, so the test version joins Wokwi's own simulated network instead and you open the page at `http://localhost:8180` in your PC's browser while the simulation runs.
