# Third-party material

| What | Where | License |
|---|---|---|
| LVGL 9.6.0 (graphics library) | Downloaded by PlatformIO at build time (`platformio.ini`); not copied into this repository | MIT |
| Arduino-ESP32 and ESP-IDF | Downloaded by PlatformIO through `espressif32 @ 9.0.0`; not copied into this repository | LGPL 2.1 / Apache 2.0 |
| Chakra Petch font | `tools/fonts/` (used to make the dash fonts) | SIL Open Font License 1.1, text in `tools/fonts/OFL-ChakraPetch.txt` |
| Wokwi chip API header | `wokwi/chips/wokwi-api.h` (used to build the simulator chip models) | Copied from Wokwi's published chip examples; carries no license header. It is only used for the simulator, never in firmware. |
| XPowersLib (AXP2101 power chip driver, Node C) | Downloaded by PlatformIO at build time (`platformio.ini`); not copied into this repository | MIT |
| `break-ui` Claude skill by Emil Kowalski, from [emilkowalski/skills](https://github.com/emilkowalski/skills) at `82d613b` (unchanged) | `.claude/skills/break-ui/` | MIT, text in `.claude/skills/break-ui/LICENSE` |
| `verification-before-completion` and `systematic-debugging` Claude skills by Jesse Vincent, from [obra/superpowers](https://github.com/obra/superpowers) at `522986d` (unchanged; no plugin or hooks) | `.claude/skills/verification-before-completion/`, `.claude/skills/systematic-debugging/` | MIT, text in each folder's `LICENSE` |
| `lvgl-v9` Claude skill, from [lordofthesticks0/lvgl-v9-skill](https://github.com/lordofthesticks0/lvgl-v9-skill) at `35d37c3` (unchanged) | `.claude/skills/lvgl-v9/` | Apache 2.0, text in `.claude/skills/lvgl-v9/LICENSE` (the upstream README says MIT) |
| Unity test framework | Downloaded by PlatformIO for `pio test` | MIT |
| GitHub Actions used in CI | `.github/workflows/` | Their own licenses; not copied |

Everything else is original work by the project's contributors under [LICENSE](LICENSE) (code) and
[LICENSE-DOCS.md](LICENSE-DOCS.md) (docs and graphics).
