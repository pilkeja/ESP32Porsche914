#include "shift_light_task.h"

#include <Arduino.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>

#include <p914_dash.h>

#include "config.h"
#include "remote_task.h"
#include "shift_leds.h"

namespace shift_light_task {
namespace {

// Written by can_rx and the console, copied by the shift light task. Shared
// through this spinlock.
portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;
dash::ShiftRemote g_remote;
bool g_running = false;

void task(void*) {
  if (esp_task_wdt_add(nullptr) != ESP_OK) {
    Serial.println("WARNING: task 'shift_light' could not subscribe to the watchdog");
  }
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(cfg::kShiftPeriodMs);
  static dash::ShiftRemote remote;  // this task only; static to keep it off the stack
  dash::LedFrame frame;
  uint32_t failures = 0;
  int64_t last_print_us = 0;
  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    esp_task_wdt_reset();
    if (remote_task::onCell()) continue;  // the strip has no supply then
    const int64_t now_us = esp_timer_get_time();
    portENTER_CRITICAL(&g_mux);
    remote = g_remote;
    portEXIT_CRITICAL(&g_mux);
    remote.render(now_us, frame);
    if (!shift_leds::show(frame)) {
      ++failures;
      if (now_us - last_print_us >= static_cast<int64_t>(cfg::kShiftErrorPrintMs) * 1000) {
        last_print_us = now_us;
        Serial.printf("[LEDS] write to the strip failed (%lu so far)\r\n",
                      static_cast<unsigned long>(failures));
      }
    }
  }
}

}  // namespace

bool begin() {
  if (!shift_leds::begin()) return false;
  g_running = xTaskCreatePinnedToCore(task, "shift_light", cfg::kShiftTaskStack, nullptr,
                                      cfg::kShiftTaskPrio, nullptr,
                                      ARDUINO_RUNNING_CORE) == pdPASS;
  return g_running;
}

bool onFrame(const p914::CanFrame& frame, int64_t now_us) {
  portENTER_CRITICAL(&g_mux);
  const bool used = g_remote.onFrame(frame, now_us);
  portEXIT_CRITICAL(&g_mux);
  return used;
}

bool test() {
  if (!g_running) return false;
  const int64_t now_us = esp_timer_get_time();
  portENTER_CRITICAL(&g_mux);
  g_remote.startSweep(now_us);
  portEXIT_CRITICAL(&g_mux);
  return true;
}

}  // namespace shift_light_task
