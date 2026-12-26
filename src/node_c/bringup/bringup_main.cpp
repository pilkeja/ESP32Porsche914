// bringup_main.cpp - P914 Node C board bring-up firmware (hardware gate).
//
// Flash this FIRST on every new LILYGO T-SIM7080G, before the Node C firmware:
//   PlatformIO env "node_c_bringup" (real board) or "node_c_bringup_wokwi".
//
// Set-up for a real board: bare board, USB only (no SIM card needed, no
// 18650, nothing on the pins), the LTE antenna fitted, plus three jumper wires:
//   GPIO47 -> GPIO48  (CAN TX -> RX)
//   GPIO17 -> GPIO18  (relay drive -> relay feedback)
//   GPIO11 -> GPIO10  (ignition pin -> 12 V monitor ADC)
//
// It runs every board check once, prints a PASS/FAIL report, and on a real
// board writes the result to NVS: the Node C firmware will not run live on a
// board without a bring-up pass. The summary repeats every 10 s.
#include <Arduino.h>
#include <esp_task_wdt.h>

#include <selftest.h>

#include "../board_checks.h"
#include "../../shared/boot_info.h"
#include "../config.h"
#include "../pins.h"

namespace {

namespace bc = p914::board_check;
using selftest::Outcome;

selftest::Report g_report;
Outcome g_pmu = Outcome::kSkip;
Outcome g_modem = Outcome::kSkip;
bool g_pass = false;
bool g_recorded = false;
char g_fail_list[96] = {};
char g_warn_list[96] = {};

void printSummary() {
  Serial.printf("[BRINGUP] NODE C RESULT: %s | %u pass, %u warn, %u fail, %u skipped | failed: %s"
                " | warnings: %s | pmu: %s | modem: %s | %s\r\n",
                g_pass ? (g_report.verdict() == p914::BoardVerdict::kPassWithWarnings
                              ? "PASS (with warnings)"
                              : "PASS")
                       : "FAIL",
                static_cast<unsigned>(g_report.count(Outcome::kPass)),
                static_cast<unsigned>(g_report.count(Outcome::kWarn)),
                static_cast<unsigned>(g_report.count(Outcome::kFail)),
                static_cast<unsigned>(g_report.count(Outcome::kSkip)), g_fail_list, g_warn_list,
                selftest::outcomeName(g_pmu), selftest::outcomeName(g_modem),
                cfg::kSimulator ? "simulator: not recorded"
                : g_recorded    ? "recorded in NVS"
                                : "NOT recorded (NVS error)");
}

void reportTask(void*) {
  esp_task_wdt_add(nullptr);
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(1000);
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
  // Relay drive low before anything else, as in the main firmware.
  pinMode(pins::kRelayDrive, OUTPUT);
  digitalWrite(pins::kRelayDrive, LOW);

  Serial.begin(cfg::kSerialBaud);
  Serial.println();
  Serial.printf("=== P914 Node C board bring-up v%u (hardware gate) ===\r\n", cfg::kBringUpVersion);
  if (cfg::kSimulator) {
    Serial.println("Wokwi simulation: pull tests and the modem need a real board and are skipped. "
                   "A simulator pass is never recorded.");
  } else {
    Serial.println("Set-up: bare T-SIM7080G, USB only, LTE antenna on, plus jumpers GPIO47->48, "
                   "GPIO17->18 and GPIO11->10.");
  }

  esp_task_wdt_add(nullptr);
  const BootInfo boot = readBootInfo();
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
    board_checks::skip(r, bc::kGpio, "pull tests need a real board");
  } else {
    board_checks::gpio(r);
  }
  board_checks::adc(r);  // jumper GPIO11 -> GPIO10, also modelled in Wokwi

  Serial.println("--- CAN ---");
  board_checks::canLoopback(r, /*sim_tolerant=*/true);
  board_checks::canBus(r);

  Serial.println("--- Power chip and modem ---");
  if (cfg::kSimulator) {
    Serial.println("  [SKIP] pmu             Wokwi has no AXP2101");
    Serial.println("  [SKIP] modem           Wokwi has no SIM7080G");
    g_pmu = Outcome::kSkip;
    g_modem = Outcome::kSkip;
  } else {
    g_pmu = board_checks::powerChip(true);
    g_modem = board_checks::modem(true);
  }

  Serial.println("--- Power and resets ---");
  board_checks::skip(r, bc::kSupplyBatt, "car 12 V monitor arrives with the modem (step 4)");
  board_checks::skip(r, bc::kSupply5v, "not on Node C");
  board_checks::resetHistory(r, boot);
  board_checks::skip(r, bc::kBringUpRecord, "written by this firmware below");

  g_pass = !r.blocksLiveOperation() && r.verdict() != p914::BoardVerdict::kNotRun &&
           g_pmu != Outcome::kFail && g_modem != Outcome::kFail;
  if (!cfg::kSimulator) g_recorded = recordBringUpResult(g_pass ? cfg::kBringUpVersion : 0);
  board_checks::listChecks(r.failMask(), g_fail_list, sizeof(g_fail_list));
  board_checks::listChecks(r.warnMask(), g_warn_list, sizeof(g_warn_list));
  esp_task_wdt_delete(nullptr);

  Serial.println("==============================================================");
  printSummary();
  if (g_pass) {
    Serial.println("Board OK. Next: flash the Node C firmware (env node_c). Re-run this after any "
                   "repair, a new board, or before moving to the car.");
  } else {
    Serial.println("Board FAILED. Do not use it in the car. Fix or replace it, then run this "
                   "again. The Node C firmware will not run live on this board.");
  }
  Serial.println("==============================================================");

  if (xTaskCreatePinnedToCore(reportTask, "bringup_report", cfg::kBringUpTaskStack, nullptr,
                              cfg::kBringUpTaskPrio, nullptr, ARDUINO_RUNNING_CORE) != pdPASS) {
    Serial.println("FATAL: could not create the report task");
  }
}

void loop() { vTaskDelete(nullptr); }
