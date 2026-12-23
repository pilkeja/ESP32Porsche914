// main.cpp - Bench RPM generator (env:rpm_gen).
//
// A spare ESP32-S3 that makes the ignition pulse train an engine would, so
// Node A's RPM input, the CAN link, the Node B dash and the shift light can be
// tested on the bench. No CAN, no sensors. Output: GPIO rpm_gen_pins::kPulseOut
// (3.3 V square wave) to Node A GPIO 21. Commands over USB serial: type "help".
//
// One task (the Arduino loop) runs every cfg::kLoopPeriodMs with
// vTaskDelayUntil and feeds the task watchdog.
#include <Arduino.h>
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

void applyOutput() {
  g_hz = rpmgen::rpmToHz(g_rpm, g_pulses_per_rev);
  if (g_hz == 0) {
    ledcWrite(rpm_gen_pins::kPulseOut, 0);  // steady low: no pulses
    return;
  }
  if (ledcChangeFrequency(rpm_gen_pins::kPulseOut, g_hz, cfg::kPwmResolutionBits) == 0) {
    Serial.printf("ERROR: cannot make %u Hz\r\n", static_cast<unsigned>(g_hz));
    g_hz = 0;
    ledcWrite(rpm_gen_pins::kPulseOut, 0);
    return;
  }
  ledcWrite(rpm_gen_pins::kPulseOut, cfg::kPwmDutyHalf);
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
  if (rpmgen::rpmToHz(rpm, g_pulses_per_rev) != g_hz) setRpm(rpm);
  g_rpm = rpm;
}

}  // namespace

void setup() {
  Serial.begin(115200);
  if (!ledcAttach(rpm_gen_pins::kPulseOut, cfg::kPwmInitHz, cfg::kPwmResolutionBits)) {
    Serial.print("ERROR: cannot start the pulse output\r\n");
  }
  ledcWrite(rpm_gen_pins::kPulseOut, 0);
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
