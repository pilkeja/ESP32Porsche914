# How we work

## One change per pull request

Each pull request (PR) adds one sensor or one feature. Every PR:

1. Has **labels** that say what kind of change it is and what it touches.
2. Belongs to a **milestone** from the [[Roadmap]].
3. Updates the **wiki pages** it affects, in the same PR.
4. Includes step-by-step test instructions for Wokwi and what output to expect.
5. Passes the **automatic checks** (green tick on the PR) before it is merged. See [[How Checks Work|How-Checks-Work]].

## Labels

| Label | Meaning |
|---|---|
| `type: feature` | Something new |
| `type: fix` | A correction |
| `type: docs` | Documentation only |
| `type: test` | Tests or test tools |
| `type: chore` | Build, CI and housekeeping |
| `area: can` | CAN driver or message format |
| `area: sensors` | Sensor drivers and the data pipeline |
| `area: display` | Node B dash display |
| `area: gps` | GPS, time sync, Node C |
| `area: self-test` | Board self-test and hardware gate |
| `area: logging` | SD card logger |
| `area: build` | PlatformIO, toolchain, Wokwi setup |
| `node-a` ... `node-f` | Which node the change is for |
| `needs-hardware-test` | Works in the simulator, not yet tried on a real board |
| `verified-in-wokwi` | James has run it in Wokwi |

## How this wiki is updated

The wiki pages live in the `wiki/` folder of the repository. When a PR that changes them is merged into `main`, a GitHub Action copies them here automatically. Please make wiki changes through a PR rather than the **Edit** button here, because edits made on the website are overwritten by the next update.


## Open source, and what stays private

The repository is public. Code is MIT-licensed and the docs, wiki and pictures are CC BY 4.0. Because the project includes an anti-theft immobilizer, **never put secrets in a PR, issue, or wiki page**: passphrases, button codes, phone numbers, Wi-Fi passwords, signing keys, or where the relay sits in a real car. Those are typed into the board over USB. If you find a weakness, report it privately through the repository's Security tab (see `SECURITY.md`). The `.gitignore` already blocks the usual secret file names as a safety net.
