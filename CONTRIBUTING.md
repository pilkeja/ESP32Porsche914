# Contributing

Thanks for taking an interest! This is a hobby project run by one person, and help is welcome: code, testing, docs, wiring diagrams, or just trying it and telling us what confused you.

## Ways to help

- Look for issues labelled [good first issue](https://github.com/pilkeja/ESP32Porsche914/labels/good%20first%20issue) or [help wanted](https://github.com/pilkeja/ESP32Porsche914/labels/help%20wanted).
- Try the project in the Wokwi simulator (the wiki's [Testing in Wokwi](https://github.com/pilkeja/ESP32Porsche914/wiki/Testing-in-Wokwi) page) and report anything unclear.
- Review a pull request, even just "I read the docs and this part didn't make sense".

## Before you start

1. Open an issue (or comment on one) saying what you'd like to do, so we don't both build the same thing.
2. Read [docs/architecture.md](docs/architecture.md), [docs/can_map.md](docs/can_map.md) and [CLAUDE.md](CLAUDE.md). They are the design and the coding rules.
3. Never put secrets in the repo: Wi-Fi passwords, phone numbers, passphrases, tap codes, signing keys. See [SECURITY.md](SECURITY.md).

## Making a change

- One feature or one sensor per pull request.
- Build with PlatformIO (`pio run -e <env>`) and run `pio test -e native`. CI runs both on every PR and must be green.
- Anything that touches CAN changes `docs/can_map.md`, `docs/p914.dbc` and `lib/p914_can` together.
- Update the matching `wiki/` page in the same PR, in friendly plain language.
- Hardware rule: nothing goes on a real board until that board has passed its self-test (see the README).

By contributing you agree your code is released under the [MIT License](LICENSE) and your docs and graphics under [CC BY 4.0](LICENSE-DOCS.md).
