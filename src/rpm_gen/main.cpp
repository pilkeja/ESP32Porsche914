// main.cpp - Bench RPM generator (env:rpm_gen).
//
// A spare ESP32-S3 that makes the ignition pulse train an engine would, so
// Node A's RPM input, the CAN link, the Node B dash and the shift light can be
// tested on the bench. No CAN, no sensors. Output: GPIO rpm_gen_pins::kPulseOut
// (3.3 V square wave) to Node A GPIO 21. Commands over USB serial: type "help".
//
// One task (the Arduino loop) runs every cfg::kLoopPeriodMs with
// vTaskDelayUntil and feeds the task watchdog. A hardware timer flips the pin
// every half period; a new speed only changes the length of the half period in
// progress, so a sweep never cuts a pulse and restarts it.
#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>

#include <rpmgen_math.h>

#include "config.h"
#include "pins.h"

namespace {

enum class Mode : uint8_t { kStopped, kHold, kSweep };

Mode g_mode = Mode::kStopped;
uint32_t g_rpm = 0;
uint32_t g_hz = 0;
uint32_t g_pulses_per_rev = cfg::kDefaultPulsesPerRev;
int64_t g_sweep_start_us = 0;
int64_t g_last_step_us = 0;
int64_t g_last_status_us = 0;
char g_line[cfg::kLineMax];
size_t g_line_len = 0;
bool g_line_overflow = false;
TickType_t g_last_wake = 0;

hw_timer_t* g_timer = nullptr;
bool g_timer_running = false;
portMUX_TYPE g_pin_mux = portMUX_INITIALIZER_UNLOCKED;
bool g_pin_enabled = false;  // guarded by g_pin_mux
bool g_pin_high = false;     // guarded by g_pin_mux

void ARDUINO_ISR_ATTR onHalfPeriodIsr() {
  portENTER_CRITICAL_ISR(&g_pin_mux);
  if (g_pin_enabled) {
    g_pin_high = !g_pin_high;
    gpio_set_level(static_cast<gpio_num_t>(rpm_gen_pins::kPulseOut), g_pin_high ? 1 : 0);
  }
  portEXIT_CRITICAL_ISR(&g_pin_mux);
}

// Pulses on, or off with the pin held low.
void enablePin(bool on) {
  portENTER_CRITICAL(&g_pin_mux);
  g_pin_enabled = on;
  if (!on) {
    g_pin_high = false;
    gpio_set_level(static_cast<gpio_num_t>(rpm_gen_pins::kPulseOut), 0);
  }
  portEXIT_CRITICAL(&g_pin_mux);
}

void applyOutput() {
  const uint32_t half_us = g_timer == nullptr ? 0 : rpmgen::halfPeriodUs(g_rpm, g_pulses_per_rev);
  if (half_us == 0) {
    g_hz = 0;
    enablePin(false);  // steady low: no pulses
    if (g_timer_running) timerStop(g_timer);
    g_timer_running = false;
    return;
  }
  g_hz = rpmgen::rpmToHz(g_rpm, g_pulses_per_rev);
  timerAlarm(g_timer, half_us, true, 0);
  if (!g_timer_running) {
    enablePin(true);
    timerWrite(g_timer, 0);
    timerStart(g_timer);
    g_timer_running = true;
  }
}

void setRpm(uint32_t rpm) {
  g_rpm = rpm;
  applyOutput();
}

void printStatus() {
  const char* mode = g_mode == Mode::kSweep ? "sweep" : (g_mode == Mode::kHold ? "hold" : "stopped");
  Serial.printf("%s rpm=%u  %u Hz  (%u pulses/rev)\r\n", mode, static_cast<unsigned>(g_rpm),
                static_cast<unsigned>(g_hz), static_cast<unsigned>(g_pulses_per_rev));
}

void printHelp() {
  Serial.print(
      "rpm N      hold N rpm (0-30000; above 8500 Node A flags a fault, above 20000 it\r\n"
      "           counts glitches)\r\n"
      "sweep      800 up to 7700 rpm, hold, back down, then stop (about 21 s)\r\n"
      "stop       no pulses (Node A shows 0 rpm after 250 ms)\r\n"
      "pulses N   pulses per revolution (default 2, must match Node A)\r\n"
      "status     print the current output\r\n");
}

void handleLine(const char* line) {
  const rpmgen::Command c = rpmgen::parseCommand(line);
  switch (c.kind) {
    case rpmgen::CommandKind::kNone:
      return;
    case rpmgen::CommandKind::kRpm:
      g_mode = c.value == 0 ? Mode::kStopped : Mode::kHold;
      setRpm(c.value);
      break;
    case rpmgen::CommandKind::kSweep:
      g_mode = Mode::kSweep;
      g_sweep_start_us = esp_timer_get_time();
      g_last_step_us = 0;
      setRpm(cfg::kSweep.start_rpm);
      break;
    case rpmgen::CommandKind::kStop:
      g_mode = Mode::kStopped;
      setRpm(0);
      break;
    case rpmgen::CommandKind::kPulses:
      g_pulses_per_rev = c.value;
      applyOutput();
      break;
    case rpmgen::CommandKind::kHelp:
      printHelp();
      return;
    case rpmgen::CommandKind::kStatus:
      break;
    case rpmgen::CommandKind::kBad:
      Serial.print("?  (type help)\r\n");
      return;
  }
  printStatus();
}

void readSerial() {
  while (Serial.available() > 0) {
    const int ch = Serial.read();
    if (ch == '\r' || ch == '\n') {
      if (g_line_overflow) {
        Serial.print("?  (line too long)\r\n");
      } else if (g_line_len > 0) {
        g_line[g_line_len] = '\0';
        handleLine(g_line);
      }
      g_line_len = 0;
      g_line_overflow = false;
    } else if (g_line_len < cfg::kLineMax - 1) {
      g_line[g_line_len++] = static_cast<char>(ch);
    } else {
      g_line_overflow = true;
    }
  }
}

void stepSweep(int64_t now_us) {
  if (g_mode != Mode::kSweep) return;
  if (now_us - g_last_step_us < static_cast<int64_t>(cfg::kSweepStepMs) * 1000) return;
  g_last_step_us = now_us;
  const uint32_t t_ms = static_cast<uint32_t>((now_us - g_sweep_start_us) / 1000);
  uint32_t rpm = 0;
  if (!rpmgen::sweepRpm(cfg::kSweep, t_ms, rpm)) {
    g_mode = Mode::kStopped;
    setRpm(0);
    Serial.print("sweep done\r\n");
    printStatus();
    return;
  }
  if (rpm != g_rpm) setRpm(rpm);
}

}  // namespace

void setup() {
  Serial.begin(115200);
  pinMode(rpm_gen_pins::kPulseOut, OUTPUT);
  digitalWrite(rpm_gen_pins::kPulseOut, LOW);
  g_timer = timerBegin(cfg::kPulseTimerHz);
  if (g_timer == nullptr) {
    Serial.print("ERROR: cannot start the pulse timer\r\n");
  } else {
    timerStop(g_timer);  // timerBegin starts it; it runs only while there are pulses
    timerAttachInterrupt(g_timer, &onHalfPeriodIsr);
  }
  if (esp_task_wdt_add(nullptr) != ESP_OK) {
    Serial.print("WARNING: loop task not on the watchdog\r\n");
  }
  Serial.print("\r\n=== P914 bench RPM generator ===\r\n");
  Serial.printf("Pulse output: GPIO %u (to Node A GPIO 21, join the GNDs). Type help.\r\n",
                static_cast<unsigned>(rpm_gen_pins::kPulseOut));
  g_last_wake = xTaskGetTickCount();
}

void loop() {
  const int64_t now_us = esp_timer_get_time();
  readSerial();
  stepSweep(now_us);
  if (g_mode != Mode::kStopped && now_us - g_last_status_us >= static_cast<int64_t>(cfg::kStatusPeriodMs) * 1000) {
    g_last_status_us = now_us;
    printStatus();
  }
  esp_task_wdt_reset();
  vTaskDelayUntil(&g_last_wake, pdMS_TO_TICKS(cfg::kLoopPeriodMs));
}
