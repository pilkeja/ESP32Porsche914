# Wi-Fi and Updates (garage only)

> **Plan approved on 15 Dec 2026, all recommendations taken.** Steps 1 to 4 are built: a garage session and log download on Node A, signed firmware updates for Node A, the key-off power handling, and the switch on the dash (not yet tried on the real boards). You can try them in Wokwi ([[Testing in Wokwi|Testing-in-Wokwi]], sections 14 to 16). The power board itself gets built and checked on the bench after the board self-test. The detailed spec is `docs/wifi_service.md` in the repository.

Every ESP32 in the car has Wi-Fi built in. This plan uses it for two garage jobs:

1. **Download the logs:** copy the SD card black box files from Node A to your phone or PC, without pulling the card.
2. **Update firmware:** install a new version on a node without plugging in a USB cable.

## The safety promise

- **Wi-Fi is off whenever the car can be driven.** It only comes on in a *garage session* that you start yourself, and only once the key is off and the engine is stopped. Node A checks this with its own wires (the ignition sense and RPM inputs), not with messages from other nodes. Turning the key on ends the session instantly and switches the radio off.
- **Wi-Fi can't change how the car runs.** Nothing on the Wi-Fi page can touch the ignition, the fuel or the immobilizer.
- **Why key off and not just engine off:** PerTronix warns that leaving the key on with the engine stopped can overheat the coil and damage the Ignitor. A garage session can last up to an hour, so it runs with the key off. In the car the telemetry nodes run from your latched relay, so for a session you latch on and leave the ignition and fuel switches off; you switch them off yourself when done.

## How a garage session would work

1. Ask for Wi-Fi: on the dash (Settings > Wi-Fi), or with the `wifi on` command over USB.
2. Turn the key off if it isn't already (the dash tells you if that's what it's waiting for). Node A starts its own little Wi-Fi network called `P914-` plus four letters/digits.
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

## Updating Node A, step by step

**Once, on your PC: make your signing key.** In the PlatformIO sidebar open **node_a > Custom > OTA: make signing key**. It creates two files in a `.p914` folder in your home folder (on Windows `C:\Users\<you>\.p914\`), outside the project so they can never end up on GitHub:

- `ota_signing_key.pem` is the **private** key. Keep it secret and put a copy on a USB stick. Whoever has it can make firmware your nodes will accept. If you lose it, each board needs one USB flash with firmware that knows a new key.
- `p914_ota_public_key.h` is the **public** half. Every build picks it up automatically, so the firmware knows which signature to trust. A build without it (for example on GitHub's build server) simply refuses all updates.

**Every update:**

1. Build with the check-mark button. Next to the normal `firmware.bin`, the build now also makes `firmware_signed.bin` in `.pio/build/node_a/`. That's the file to upload.
2. Start a garage session and log in to the page as usual.
3. Under **Firmware**, pick `firmware_signed.bin` and press **Upload**. A progress bar shows how far it is. Node A writes it into its spare firmware slot while the current firmware keeps running.
4. Before the new firmware is made bootable, Node A checks that the file is for Node A, is newer than what's running, and carries your signature. Anything else is refused and nothing changes.
5. Press **Restart now**. Node A starts the new firmware, runs its board check, and keeps it only after a minute of running cleanly with CAN up. If the new firmware fails the check, crashes or loses power before that minute, Node A goes back to the old firmware by itself, and the page tells you an update was rolled back.

To go back to an older version on purpose, type `ota allow-downgrade` over USB first; it counts for the next update only. `ota status` shows which build is running, from which slot, and whether it's still waiting to be confirmed.

## Power with the key off

Today the telemetry nodes are fed from the switched ignition, so they go dark the moment you turn the key off. Step 3 adds a **latched supply** for Nodes A, B and E:

- **Key on** powers them as before, whatever the firmware does.
- **Key off:** Node A sees it on its ignition sense wire, finishes writing the SD card log and closes the file, then lets the power go. That takes a second or two.
- **Garage session or update:** if you asked for Wi-Fi, Node A keeps the power on for the session (up to an hour), and after a firmware update it keeps it on until the new firmware has proven itself.
- **Safety nets:** a small timer chip on the power board cuts the hold about 75 minutes after key-off whatever happens, so a stuck node can never flatten the battery. And the held power can never leak back into the ignition line, so the coil and the Ignitor stay off with the key off.

Node A switches the power hold through a tiny I2C "expander" chip (an MCP23008), because all of its own pins are already in use. Type `power` on the console to see the key, what the hold is doing and why it last let go. The full circuit is in `docs/wifi_service.md` in the repository. Update: in the car, keeping the power on after key-off is now done by a simple timer relay (about 75 minutes), so Node A no longer decides when to let go. The expander code stays in the firmware until a later change removes it.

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
2. Signed firmware updates for Node A. **Built.**
3. The latched power supply and ignition sense (needed before it works in the car). **Built in the firmware;** the power board is next on the bench.
4. The dash's Wi-Fi switch, which also shows the network name to join. **Built,** not yet tried on the boards.
5. Updates for the dash and knock node through Node A.

In Wokwi, the simulator can't make a Wi-Fi hotspot, so the test version joins Wokwi's own simulated network instead and you open the page at `http://localhost:8180` in your PC's browser while the simulation runs.
