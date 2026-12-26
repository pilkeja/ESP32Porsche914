// bringup_main.cpp - P914 Node B (dash) board bring-up firmware (hardware gate).
//
// Flash this FIRST on every new Waveshare ESP32-S3-Touch-LCD-2.8C, before
// any dash firmware: PlatformIO env "node_b_bringup". There is no Wokwi
// build: the simulator has no model of this board.
//
// Set-up: bare board, USB-C cable in the port marked UART (never the other
// one: its GPIO 19/20 are Node B's CAN pins), plus one jumper wire on the
// 12-pin header from D- (GPIO19) to D+ (GPIO20).
//
// It runs every board check once, then the screen, backlight, buzzer and
// touch checks (look, listen, tap), prints a PASS/FAIL report and writes the
// result to NVS. Afterwards the screen stays green (pass) or red (fail) and
// draws a dot wherever you touch it; the summary repeats every 10 s.
#include <Arduino.h>
#include <Wire.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>

#include <selftest.h>

#include "../../node_a/i2c_bus.h"
#include "../board_checks.h"
#include "../../shared/boot_info.h"
#include "../config.h"
#include "../dash_hw.h"
#include "../pins.h"

namespace {

namespace bc = p914::board_check;
using selftest::Outcome;

I2cBus g_i2c(Wire, "dash");
selftest::Report g_report;

// Dash checks that are not among the 16 CAN board-check bits.
struct DashResult {
  const char* name;
  Outcome outcome;
};
DashResult g_dash[] = {
    {"i2c_chips", Outcome::kSkip}, {"display", Outcome::kSkip}, {"backlight", Outcome::kSkip},
    {"buzzer", Outcome::kSkip},    {"touch", Outcome::kSkip},   {"touch_tap", Outcome::kSkip},
};
enum DashIndex : size_t { kI2c, kDisplay, kBacklight, kBuzzer, kTouch, kTouchTap };

bool g_pass = false;
bool g_recorded = false;
char g_fail_list[96] = {};
char g_warn_list[96] = {};
char g_dash_list[96] = {};

void wait(uint32_t ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }

// Wait `ms` while feeding the watchdog (setup() is subscribed).
void waitFed(uint32_t ms) {
  const int64_t end = esp_timer_get_time() + static_cast<int64_t>(ms) * 1000;
  while (esp_timer_get_time() < end) {
    esp_task_wdt_reset();
    wait(50);
  }
}

size_t dashCount(Outcome o) {
  size_t n = 0;
  for (const DashResult& d : g_dash) n += d.outcome == o ? 1u : 0u;
  return n;
}

void listDash(Outcome o, char* buf, size_t len) {
  buf[0] = '\0';
  for (const DashResult& d : g_dash) {
    if (d.outcome != o) continue;
    const size_t used = strlen(buf);
    snprintf(buf + used, len - used, "%s%s", used > 0 ? " " : "", d.name);
  }
  if (buf[0] == '\0') snprintf(buf, len, "none");
}

void printSummary() {
  const bool warnings = g_report.verdict() == p914::BoardVerdict::kPassWithWarnings ||
                        dashCount(Outcome::kWarn) > 0;
  Serial.printf("[BRINGUP] NODE B RESULT: %s | %u pass, %u warn, %u fail, %u skipped | failed: %s"
                " | warnings: %s | dash failed: %s | %s\r\n",
                g_pass ? (warnings ? "PASS (with warnings)" : "PASS") : "FAIL",
                static_cast<unsigned>(g_report.count(Outcome::kPass) + dashCount(Outcome::kPass)),
                static_cast<unsigned>(g_report.count(Outcome::kWarn) + dashCount(Outcome::kWarn)),
                static_cast<unsigned>(g_report.count(Outcome::kFail) + dashCount(Outcome::kFail)),
                static_cast<unsigned>(g_report.count(Outcome::kSkip) + dashCount(Outcome::kSkip)),
                g_fail_list, g_warn_list, g_dash_list,
                g_recorded ? "recorded in NVS" : "NOT recorded (NVS error)");
}

// The interactive touch check: a yellow square in the middle of the screen;
// pass when it is tapped, warn if nobody taps within the timeout (the GT911
// itself already answered in the "touch" check).
Outcome touchTapCheck() {
  if (g_dash[kTouch].outcome != Outcome::kPass || !dash_hw::displayReady()) {
    dash_hw::printOutcome(Outcome::kSkip, "touch_tap", "needs the display and the touch controller");
    return Outcome::kSkip;
  }
  constexpr int cx = cfg::kLcdWidth / 2;
  constexpr int cy = cfg::kLcdHeight / 2;
  constexpr int h = cfg::kTouchTargetHalf;
  dash_hw::fill(dash_hw::kDarkGrey);
  dash_hw::fillRect(cx - h, cy - h, cx + h, cy + h, dash_hw::kYellow);
  Serial.printf(">>> TAP the yellow square in the middle of the screen (%lu s)\r\n",
                static_cast<unsigned long>(cfg::kTouchTestTimeoutMs / 1000));

  const int64_t end = esp_timer_get_time() + static_cast<int64_t>(cfg::kTouchTestTimeoutMs) * 1000;
  uint16_t x = 0;
  uint16_t y = 0;
  while (esp_timer_get_time() < end) {
    esp_task_wdt_reset();
    wait(cfg::kTouchPollMs);
    if (!dash_hw::touchRead(g_i2c, x, y)) continue;
    const int s = cfg::kTouchDotHalf;
    dash_hw::fillRect(x - s, y - s, x + s, y + s, dash_hw::kWhite);
    if (x >= cx - h && x <= cx + h && y >= cy - h && y <= cy + h) {
      dash_hw::printOutcome(Outcome::kPass, "touch_tap", "tap at x=%u y=%u, inside the square", x, y);
      return Outcome::kPass;
    }
    Serial.printf("  touch at x=%u y=%u (outside the square, try again)\r\n", x, y);
  }
  dash_hw::printOutcome(Outcome::kWarn, "touch_tap",
                        "no tap on the square in %lu s - press RESET and try again",
                        static_cast<unsigned long>(cfg::kTouchTestTimeoutMs / 1000));
  return Outcome::kWarn;
}

// After the report: print the summary every 10 s and keep drawing touches.
void reportTask(void*) {
  esp_task_wdt_add(nullptr);
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(cfg::kTouchPollMs);
  uint32_t elapsed_ms = 0;
  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    esp_task_wdt_reset();
    uint16_t x = 0;
    uint16_t y = 0;
    if (dash_hw::touchRead(g_i2c, x, y)) {
      const int s = cfg::kTouchDotHalf;
      dash_hw::fillRect(x - s, y - s, x + s, y + s, dash_hw::kWhite);
    }
    elapsed_ms += cfg::kTouchPollMs;
    if (elapsed_ms >= cfg::kBoardReportIntervalMs) {
      elapsed_ms = 0;
      printSummary();
    }
  }
}

}  // namespace

void setup() {
  Serial.begin(cfg::kSerialBaud);
  Serial.println();
  Serial.printf("=== P914 Node B (dash) board bring-up v%u (hardware gate) ===\r\n",
                cfg::kBringUpVersion);
  Serial.println("Set-up: bare Waveshare 2.8C, USB-C in the UART port, plus one jumper wire "
                 "D- (GPIO19) -> D+ (GPIO20) on the 12-pin header.");

  esp_task_wdt_add(nullptr);  // long checks feed it
  const BootInfo boot = readBootInfo();
  selftest::Report& r = g_report;

  Serial.println("--- Chip and memory ---");
  board_checks::chip(r);
  board_checks::efuse(r);
  board_checks::flashSize(r);
  board_checks::flashReadWrite(r);
  board_checks::psramSize(r);
  board_checks::psramPattern(r, 0, true);
  board_checks::internalRam(r);
  board_checks::nvsReadWrite(r);

  Serial.println("--- Pins ---");
  board_checks::gpio(r);
  board_checks::adc(r);

  Serial.println("--- CAN ---");
  board_checks::canLoopback(r);
  board_checks::canBus(r);

  Serial.println("--- Power and resets ---");
  board_checks::skip(r, bc::kSupplyBatt, "Node B has no car supply monitor (brownouts: reset history)");
  board_checks::skip(r, bc::kSupply5v, "not on Node B");
  board_checks::resetHistory(r, boot);
  board_checks::skip(r, bc::kBringUpRecord, "written by this firmware below");

  Serial.println("--- Dash hardware ---");
  if (!g_i2c.begin(pins::kI2cSda, pins::kI2cScl, cfg::kI2cHz, cfg::kI2cTimeoutMs)) {
    dash_hw::printOutcome(Outcome::kFail, "i2c_chips", "could not start I2C on GPIO15/7");
    g_dash[kI2c].outcome = Outcome::kFail;
  } else {
    g_dash[kI2c].outcome = dash_hw::checkI2cDevices(g_i2c);
  }
  const bool expander = g_i2c.ready() && dash_hw::expanderBegin(g_i2c);
  if (!expander) {
    dash_hw::printOutcome(Outcome::kFail, "display", "needs the I/O expander (LCD reset and CS)");
    g_dash[kDisplay].outcome = Outcome::kFail;
  } else {
    g_dash[kDisplay].outcome = dash_hw::displayBegin(g_i2c);
  }

  if (!dash_hw::backlightBegin()) {
    dash_hw::printOutcome(Outcome::kFail, "backlight", "PWM on GPIO%u did not start",
                          pins::kLcdBacklight);
    g_dash[kBacklight].outcome = Outcome::kFail;
  } else if (dash_hw::displayReady()) {
    Serial.println(">>> LOOK: the screen fades in, showing RED, GREEN, BLUE and WHITE bands, top to "
                   "bottom.");
    dash_hw::colourBars();
    for (uint8_t p = 0; p <= cfg::kBacklightBringUpPercent; p += 4) {
      dash_hw::backlight(p);
      waitFed(cfg::kBacklightRampMs * 4u / cfg::kBacklightBringUpPercent);
    }
    waitFed(cfg::kColourBarsMs);
    dash_hw::printOutcome(Outcome::kPass, "backlight",
                          "faded 0 -> %u %% (if the screen stayed dark, it is NOT ok)",
                          cfg::kBacklightBringUpPercent);
    g_dash[kBacklight].outcome = Outcome::kPass;
  } else {
    dash_hw::backlight(cfg::kBacklightBringUpPercent);
    dash_hw::printOutcome(Outcome::kSkip, "backlight", "no picture to show without the display");
  }

  if (expander) {
    Serial.println(">>> LISTEN: two short beeps.");
    bool ok = true;
    for (int i = 0; i < 2; ++i) {
      ok = dash_hw::buzzer(g_i2c, true) && ok;
      waitFed(cfg::kBuzzerBeepMs);
      ok = dash_hw::buzzer(g_i2c, false) && ok;
      waitFed(cfg::kBuzzerBeepMs);
    }
    g_dash[kBuzzer].outcome = ok ? Outcome::kPass : Outcome::kFail;
    dash_hw::printOutcome(g_dash[kBuzzer].outcome, "buzzer", "%s",
                          ok ? "beeped twice (if you heard nothing, it is NOT ok)"
                             : "I/O expander did not switch the buzzer");
    g_dash[kTouch].outcome = dash_hw::touchBegin(g_i2c);
  } else {
    dash_hw::printOutcome(Outcome::kFail, "buzzer", "needs the I/O expander");
    dash_hw::printOutcome(Outcome::kFail, "touch", "needs the I/O expander (touch reset)");
    g_dash[kBuzzer].outcome = Outcome::kFail;
    g_dash[kTouch].outcome = Outcome::kFail;
  }
  g_dash[kTouchTap].outcome = touchTapCheck();

  g_pass = !r.blocksLiveOperation() && r.verdict() != p914::BoardVerdict::kNotRun &&
           dashCount(Outcome::kFail) == 0;
  g_recorded = recordBringUpResult(g_pass ? cfg::kBringUpVersion : 0);
  board_checks::listChecks(r.failMask(), g_fail_list, sizeof(g_fail_list));
  board_checks::listChecks(r.warnMask(), g_warn_list, sizeof(g_warn_list));
  listDash(Outcome::kFail, g_dash_list, sizeof(g_dash_list));

  // Final screen: green for a pass, red for a fail; touches draw dots.
  dash_hw::fill(g_pass ? dash_hw::kDarkGreen : dash_hw::kDarkRed);
  esp_task_wdt_delete(nullptr);

  Serial.println("==============================================================");
  printSummary();
  if (g_pass) {
    Serial.println("Board OK. The screen is now GREEN: draw on it with a finger to test touch "
                   "anywhere. Re-run this after any repair, a new board, or before the car.");
  } else {
    Serial.println("Board FAILED (screen RED, if it works). Do not use it in the car. Fix or "
                   "replace it, then run this again.");
  }
  Serial.println("==============================================================");

  if (xTaskCreatePinnedToCore(reportTask, "bringup_report", cfg::kBringUpTaskStack, nullptr,
                              cfg::kBringUpTaskPrio, nullptr, ARDUINO_RUNNING_CORE) != pdPASS) {
    Serial.println("FATAL: could not create the report task");
  }
}

void loop() {
  // All work is done; free the Arduino loop task.
  vTaskDelete(nullptr);
}
