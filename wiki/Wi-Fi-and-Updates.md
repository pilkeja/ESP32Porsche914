# Wi-Fi and Updates (garage only)

> **Plan approved on 15 Dec 2026, all recommendations taken.** All five steps are built: a garage session and log download on Node A, signed firmware updates for Node A, the key-off power handling, the checkbox on the dash, and updates for the dash and knock node. On 26 Dec 2026 the hotspot, the page and a wireless dash update worked on the real boards. Wireless updates of Node A and the knock node have not been tried yet. You can try the first three in Wokwi ([[Testing in Wokwi|Testing-in-Wokwi]], sections 14 to 16). The car power supply is designed but not built yet. The detailed spec is `docs/wifi_service.md` in the repository.

Every ESP32 in the car has Wi-Fi built in. This plan uses it for two garage jobs:

1. **Download the logs:** copy the SD card black box files from Node A to your phone or PC, without pulling the card.
2. **Update firmware:** install a new version on a node without plugging in a USB cable.

## The safety promise

- **Wi-Fi is off whenever the car can be driven.** It only comes on in a *garage session* that you start yourself, and only once the key is off and the engine is stopped. Node A checks this with its own wires (the ignition sense and RPM inputs), not with messages from other nodes. Turning the key on ends the session instantly and switches the radio off.
- **Wi-Fi can't change how the car runs.** Nothing on the Wi-Fi page can touch the ignition, the fuel or the immobilizer.
- **Why key off and not just engine off:** PerTronix warns that leaving the key on with the engine stopped can overheat the coil and damage the Ignitor. A garage session can last up to an hour, so it runs with the key off. In the car the telemetry nodes run from your latched relay, so for a session you latch on and leave the ignition and fuel switches off; you switch them off yourself when done.

## How a garage session would work

1. Ask for Wi-Fi: tick **WI-FI** on the dash (Settings > Wi-Fi), or with the `wifi on` command over USB.
2. Turn the key off if it isn't already (the dash tells you if that's what it's waiting for). Node A starts its own little Wi-Fi network called `P914-` plus four letters/digits.
   While Wi-Fi is on or waiting, every dash screen shows a small Wi-Fi symbol next to the security shield: **amber** = waiting for the key or engine, **white** = on, nobody connected, **green** = a phone or PC is connected. It can take about 4 seconds to follow. No symbol means Wi-Fi is off.
3. Join it from your phone or PC with the Wi-Fi password you set on the board, then open `http://192.168.4.1/` and log in with the web password.
4. Download or delete logs, or upload a new firmware file.
5. The session ends by itself after 15 minutes with nothing connected, or 60 minutes in total, or as soon as the key is turned on.

There are no default passwords: Wi-Fi won't start until you've set both passwords over USB (`wifi pass set` for the Wi-Fi, `wifi webpass set` for the page). They're never stored in the project files, and the board only keeps a scrambled (hashed) copy of the web password.

Under **Drive logs** you'll see every log on the card (newest first, the one being recorded marked), and you can download a log or its little note file, or delete an old log after confirming. The log being recorded can be downloaded up to the last second but not deleted. Five wrong passwords lock the page for 15 minutes.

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

1. Build the board: PlatformIO icon (the ant head) > **node_a > General > Build**. Use this rather than the ✓ at the bottom of VS Code: the ✓ may be set to a different board, and then the file you wanted doesn't change. You don't need Clean first.
2. The build puts the finished file in the **updates** folder of your project, named after the board and the time you built it, for example `engine_2026-12-27_11-20-05.bin`. Only the newest file per board is kept there. (Uploading over USB builds too, so it also replaces the file with the one the board now runs. Build again before a wireless update.)
3. Start a garage session and log in. Under **Update a board**, choose that file. The page tells you which board it's for and when it was built, and warns you if it's the wrong kind of file. Press **Install**. The page shows how far it is while Node A writes the file into its spare firmware slot; the current firmware keeps running.
4. Before the new firmware is made bootable, Node A checks that the file is for Node A, is newer than what's running, and carries your signature. Anything else is refused and nothing changes.
5. Press **Restart the engine node**. Node A starts the new firmware, runs its board check, and keeps it only after a minute of running cleanly with CAN up. If the new firmware fails the check, crashes or loses power before that minute, Node A goes back to the old firmware by itself, and the page tells you an update was rolled back.

To go back to an older version on purpose, type `ota allow-downgrade` over USB first; it counts for the next update only. `ota status` shows which build is running, from which slot, and whether it's still waiting to be confirmed.

## Updating the dash and the knock node

You still only connect to Node A. You upload the file there, and Node A passes it to the other board over Wi-Fi. That board checks the signature itself before it installs anything.

**Once per board (Node B and Node E), over USB:**

1. Make your signing key first (see above), then build and upload `node_b` and `node_e` over USB. From then on they know your signature.
2. Open the monitor for that board, type `wifi pass set` and enter the **same Wi-Fi password** as on Node A. It's stored on the board and never sent over CAN.
3. Type `ota status` and `wifi status` to check that the key and the password are there.

**Every update:**

1. Build the board: **node_b > General > Build** for the dash, **node_e > General > Build** for the knock node. The file lands in the **updates** folder as `dash_...bin` or `knock_...bin`.
2. Start a garage session and log in to the page. The board you're updating must be powered and on the CAN bus, with Node A in live mode.
3. Under **Update a board**, choose the file. The button changes to say which board it will update, such as **Install on the dash**. Press it.
4. The page shows each stage: joining, downloading, restarting. It can be slow to answer while the board downloads.
5. The board restarts and keeps the new firmware after a minute of running cleanly. Otherwise it goes back to the old one, and the page says so.

A board turns its own Wi-Fi on only for this, and only while it sees for itself that the engine is stopped (the dash also checks that the car isn't moving). If that changes halfway, it drops the update and keeps what it had.

## Power with the key off

In the car, the engine node, dash, knock and GPS boxes are powered from your **latched relay**, not from the ignition switch ([[Board Layouts|Board-Layouts]] has the plan). So for a garage session you latch on and leave the ignition and fuel switches off: Wi-Fi has power, and the coil and Ignitor stay off. Node A still sees the key on its ignition sense wire, so it closes the SD card log at key-off and ends a session as soon as the key is turned on.

Nothing cuts that power on its own. The session's own time limits end Wi-Fi, but you release the latch yourself when you're done, so the battery doesn't run down.

## The other nodes

- **Dash (Node B) and knock node (Node E):** updated through Node A, as described above.
- **GPS node (Node F):** USB only for now.
- **Node C (immobilizer):** recommended to stay **USB only**, with its Wi-Fi switched off for good. It's the security node, so it shouldn't have a way in over the air.

## Decisions (James chose all the recommendations)

| | Question | Chosen |
|---|---|---|
| W1 | Car's own Wi-Fi network, or join your home Wi-Fi? | The car's own network: works anywhere, no home password stored in the car |
| W2 | Can Node C be updated over Wi-Fi? | No, USB only |
| W3 | How do the nodes stay powered with the key off? | A latched supply. Changed 23 Dec: your latched relay, which you release yourself |

## Build plan

1. Garage session and log download on Node A (testable in Wokwi and on the bench). **Built.**
2. Signed firmware updates for Node A. **Built.**
3. Ignition sense and key-off handling. **Built in the firmware;** the car supply is designed but not built.
4. The dash's Wi-Fi checkbox, which also shows the network name to join. **Built.**
5. Updates for the dash and knock node through Node A. **Built;** the dash worked on the real boards, the knock node is still to try.

In Wokwi, the simulator can't make a Wi-Fi hotspot, so the test version joins Wokwi's own simulated network instead and you open the page at `http://localhost:8180` in your PC's browser while the simulation runs.
