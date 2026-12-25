# Third-party material

| What | Where | License |
|---|---|---|
| LVGL 9.6.0 (graphics library) | Downloaded by PlatformIO at build time (`platformio.ini`); not copied into this repository | MIT |
| Arduino-ESP32 and ESP-IDF | Downloaded by PlatformIO through `espressif32 @ 9.0.0`; not copied into this repository | LGPL 2.1 / Apache 2.0 |
| Chakra Petch font | `tools/fonts/` (used to make the dash fonts) | SIL Open Font License 1.1, text in `tools/fonts/OFL-ChakraPetch.txt` |
| Wokwi chip API header | `wokwi/chips/wokwi-api.h` (used to build the simulator chip models) | Copied from Wokwi's published chip examples; carries no license header. It is only used for the simulator, never in firmware. |
| XPowersLib (AXP2101 power chip driver, Node C) | Downloaded by PlatformIO at build time (`platformio.ini`); not copied into this repository | MIT |
| `break-ui` Claude skill by Emil Kowalski, from [emilkowalski/skills](https://github.com/emilkowalski/skills) at `82d613b` (unchanged) | `.claude/skills/break-ui/` | MIT, text in `.claude/skills/break-ui/LICENSE` |
| `frontend-design` Claude skill by Anthropic, from [anthropics/claude-plugins-official](https://github.com/anthropics/claude-plugins-official) at `c9308d8` (unchanged) | `.claude/skills/frontend-design/` | Apache 2.0, text in `.claude/skills/frontend-design/LICENSE.txt` |
| `esp32-development` Claude skill by Magnus Hedemark, from [magnus919/agent-skills](https://github.com/magnus919/agent-skills) at `6308548` (unchanged) | `.claude/skills/esp32-development/` | MIT, text in `.claude/skills/esp32-development/LICENSE.md` |
| `esp32` Claude skill, from [ziphercx/ESP32-Agent-Skill](https://github.com/ziphercx/ESP32-Agent-Skill) at `b57c80d`, a fork of [ezrover/ESP32-AI-Agent-Skill](https://github.com/ezrover/ESP32-AI-Agent-Skill) (trimmed to `SKILL.md`) | `.claude/skills/esp32/` | MIT, text in `.claude/skills/esp32/LICENSE` |
| Unity test framework | Downloaded by PlatformIO for `pio test` | MIT |
| GitHub Actions used in CI | `.github/workflows/` | Their own licenses; not copied |

Everything else is original work by the project's contributors under [LICENSE](LICENSE) (code) and
[LICENSE-DOCS.md](LICENSE-DOCS.md) (docs and graphics).
