// bringup_main.cpp - P914 Node A board bring-up firmware (hardware gate).
//
// Flash this FIRST on every new ESP32-S3 board, before the main firmware:
//   PlatformIO env "bringup" (real board) or "bringup_wokwi" (simulator).
//
// Set-up for a real board: bare board, nothing connected except USB and one
// jumper wire from GPIO4 to GPIO5 (or the CAN transceiver fitted instead).
//
// It runs every board check once, prints a PASS/FAIL report, and on a real
// board writes the result to NVS: the main firmware will not run live (car
// mode) on a board without a bring-up pass. The report summary repeats every
// 10 s so it is still on screen when the serial monitor is opened late.
#include <Arduino.h>
#include <esp_task_wdt.h>

#include <selftest.h>

#include "../board_checks.h"
#include "../../shared/boot_info.h"
#include "../config.h"
#include "../settings.h"

namespace {

namespace bc = p914::board_check;
using selftest::Outcome;

selftest::Report g_report;
bool g_recorded = false;
char g_fail_list[96] = {};
char g_warn_list[96] = {};

void printSummary() {
  const p914::BoardVerdict v = g_report.verdict();
  Serial.printf("[BRINGUP] RESULT: %s | %u pass, %u warn, %u fail, %u skipped | failed: %s | "
                "warnings: %s | %s\r\n",
                selftest::verdictName(v), static_cast<unsigned>(g_report.count(Outcome::kPass)),
                static_cast<unsigned>(g_report.count(Outcome::kWarn)),
                static_cast<unsigned>(g_report.count(Outcome::kFail)),
                static_cast<unsigned>(g_report.count(Outcome::kSkip)), g_fail_list, g_warn_list,
                cfg::kSimulator ? "simulator: not recorded"
                : g_recorded    ? "recorded in NVS"
                                : "NOT recorded (NVS error)");
}

void reportTask(void*) {
  esp_task_wdt_add(nullptr);
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(1000);  // well inside the watchdog timeout
  uint32_t seconds = 0;
  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    esp_task_wdt_reset();
    if (++seconds * 1000u >= cfg::kBoardReportIntervalMs) {
      seconds = 0;
      printSummary();
    }
  }
}

}  // namespace

void setup() {
  Serial.begin(cfg::kSerialBaud);
  Serial.println();
  Serial.printf("=== P914 Node A board bring-up v%u (hardware gate) ===\r\n", cfg::kBringUpVersion);
  if (cfg::kSimulator) {
    Serial.println("Wokwi simulation: GPIO, ADC and supply checks need a real board and are "
                   "skipped. A simulator pass is never recorded.");
  } else {
    Serial.println("Set-up: bare board, only USB connected, plus one jumper wire GPIO4 -> GPIO5 "
                   "(or the CAN transceiver).");
  }

  esp_task_wdt_add(nullptr);  // long checks feed it
  const BootInfo boot = readBootInfo();
  settings::begin();
  selftest::Report& r = g_report;

  Serial.println("--- Chip and memory ---");
  board_checks::chip(r);
  board_checks::efuse(r);
  board_checks::flashSize(r);
  board_checks::flashReadWrite(r);
  board_checks::psramSize(r);
  board_checks::psramPattern(r, cfg::kSimulator ? cfg::kBringUpPsramSimBytes : 0, true);
  board_checks::internalRam(r);
  board_checks::nvsReadWrite(r);

  Serial.println("--- Pins ---");
  if (cfg::kSimulator) {
    board_checks::skip(r, bc::kGpio, "needs a real board");
    board_checks::skip(r, bc::kAdc, "needs a real board");
  } else {
    board_checks::gpio(r);
    board_checks::adc(r);
  }

  Serial.println("--- CAN ---");
  board_checks::canLoopback(r);
  if (!cfg::kSimulator && (r.failMask() & bc::kCanLoopback) != 0) {
    board_checks::canPinsDiagnosis();
  }
  board_checks::canBus(r);

  Serial.println("--- Power and resets ---");
  if (cfg::kSimulator) {
    board_checks::skip(r, bc::kSupplyBatt, "needs a real board");
    board_checks::skip(r, bc::kSupply5v, "needs a real board");
  } else {
    // Only the supplies whose sensor channel is installed in NVS; a bare
    // board has none.
    board_checks::supply(r, settings::installed(p914::sensor_channel::kBattery),
                         settings::installed(p914::sensor_channel::kSensorSupply));
  }
  board_checks::resetHistory(r, boot);
  board_checks::skip(r, bc::kBringUpRecord, "written by this firmware below");

  const bool pass = !r.blocksLiveOperation() && r.verdict() != p914::BoardVerdict::kNotRun;
  if (!cfg::kSimulator) g_recorded = recordBringUpResult(pass ? cfg::kBringUpVersion : 0);
  board_checks::listChecks(r.failMask(), g_fail_list, sizeof(g_fail_list));
  board_checks::listChecks(r.warnMask(), g_warn_list, sizeof(g_warn_list));
  esp_task_wdt_delete(nullptr);

  Serial.println("==============================================================");
  printSummary();
  if (pass) {
    Serial.println("Board OK. Next: flash the main firmware (env esp32-s3-devkitc-1). Re-run this "
                   "after any repair, a new board, or before moving to the car.");
  } else {
    Serial.println("Board FAILED. Do not use it in the car. Fix or replace it, then run this "
                   "again. The main firmware will not run live on this board.");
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
