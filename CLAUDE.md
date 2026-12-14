# Project Rules
- Target **PlatformIO `espressif32 @ 9.0.0` = Arduino-ESP32 4.0.0 on ESP-IDF 6.1**. Keep the platform version pinned in `platformio.ini`; bump it only on purpose and re-test CAN afterwards.
- Use only current, non-deprecated APIs for that version. Never suppress or silence compiler or deprecation warnings to make code build.
- CAN: use the ESP-IDF node driver (`esp_twai.h` / `esp_twai_onchip.h`), never the legacy `driver/twai.h`.
- CAN bus-off recovery must use backoff between attempts and a retry cap, never immediate unlimited recovery.
- Query **Context7** for current library documentation before writing code that uses external libraries.
- Use non-blocking FreeRTOS tasks (`vTaskDelayUntil`, `esp_timer_get_time`)—never `delay()` in tasks.
- Centralize all pin assignments in `src/pins.h` and shared types/structs in `src/sensor_types.h`.
- Keep changes modular and output only new/modified files plus any `diagram.json` updates.
