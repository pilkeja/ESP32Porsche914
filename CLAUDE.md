# Project Rules
- Target **Arduino-ESP32 Core 3.x / ESP-IDF v5.x** APIs (no deprecated 2.x APIs).
- Query **Context7** for current library documentation before writing code that uses external libraries.
- Use non-blocking FreeRTOS tasks (`vTaskDelayUntil`, `esp_timer_get_time`)—never `delay()` in tasks.
- Centralize all pin assignments in `src/pins.h` and shared types/structs in `src/sensor_types.h`.
- Keep changes modular and output only new/modified files plus any `diagram.json` updates.