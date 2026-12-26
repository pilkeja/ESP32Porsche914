// key_sense.cpp - see key_sense.h.
#include "key_sense.h"

#include <Arduino.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>

#include <atomic>

#include "config.h"
#include "logger.h"
#include "pins.h"

namespace key_sense {
namespace {

// Power task only.
power::Debounce g_ignition(cfg::kIgnitionDebounceSamples);
power::KeyOff g_rules(cfg::kPowerLogCloseMs);

std::atomic<bool> g_key_on{false};
std::atomic<bool> g_started{false};
std::atomic<uint32_t> g_state_word{0};  // state | log close timed out << 8
std::atomic<uint32_t> g_key_offs{0};
std::atomic<uint32_t> g_in_state_s{0};

uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

void publish(uint32_t now) {
  g_state_word = static_cast<uint32_t>(g_rules.state()) |
                 (g_rules.logCloseTimedOut() ? 1u << 8 : 0u);
  g_key_offs = g_rules.keyOffs();
  g_in_state_s = g_rules.inStateMs(now) / 1000;
}

}  // namespace

void begin() {
  pinMode(pins::kIgnitionIn, INPUT_PULLUP);
  Serial.printf("Key: ignition sense GPIO%u (low = key on)\r\n", pins::kIgnitionIn);
}

void task(void*) {
  if (esp_task_wdt_add(nullptr) != ESP_OK) {
    Serial.println("WARNING: task 'power' could not subscribe to the watchdog");
  }
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(cfg::kPowerTaskPeriodMs);
  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    esp_task_wdt_reset();
    const uint32_t now = nowMs();

    const bool key_on = g_ignition.update(digitalRead(pins::kIgnitionIn) == LOW);
    const bool key_changed = !g_started || key_on != g_key_on.load();
    g_key_on = key_on;
    g_started = true;
    if (key_changed) Serial.printf("[KEY] key %s\r\n", key_on ? "on" : "off");

    if (g_rules.update(now, key_on, logger::fileClosed()) &&
        g_rules.state() == power::State::kKeyOff) {
      Serial.printf("[KEY] %s\r\n", g_rules.logCloseTimedOut()
                                        ? "WARNING: the log did not close in time"
                                        : "log closed, safe to switch the power off");
    }
    logger::setRecording(g_rules.recording());
    publish(now);
  }
}

bool keyOn() { return g_started && g_key_on; }

Status status() {
  const uint32_t w = g_state_word;
  Status s = {};
  s.state = static_cast<power::State>(w & 0xFFu);
  s.log_close_timed_out = ((w >> 8) & 1u) != 0;
  s.key_on = keyOn();
  s.key_offs = g_key_offs;
  s.in_state_s = g_in_state_s;
  return s;
}

}  // namespace key_sense
