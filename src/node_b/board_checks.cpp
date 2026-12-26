#include "board_checks.h"

#include <Arduino.h>
#include <esp_timer.h>

#include "../shared/check_tools.h"
#include "config.h"
#include "pins.h"

namespace board_checks {

using selftest::Outcome;
using selftest::Report;
namespace bc = p914::board_check;

void gpio(Report& r) {
  ItemList bad;
  // GPIO 19 <-> 20 jumper, driven from each end in turn.
  const uint8_t ends[2][2] = {{pins::kCanTx, pins::kCanRx}, {pins::kCanRx, pins::kCanTx}};
  for (const auto& e : ends) {
    pinMode(e[1], INPUT);
    pinMode(e[0], OUTPUT);
    digitalWrite(e[0], LOW);
    settle();
    const bool reads_low = digitalRead(e[1]) == LOW;
    digitalWrite(e[0], HIGH);
    settle();
    const bool reads_high = digitalRead(e[1]) == HIGH;
    pinMode(e[0], INPUT);
    if (selftest::judgeJumper(reads_low, reads_high) != Outcome::kPass) {
      bad.add("%u->%u", e[0], e[1]);
    }
  }
  // GPIO 0 (BOOT button to ground): high with a pull-up while nobody presses it.
  pinMode(pins::kBootButton, INPUT_PULLUP);
  settle();
  const bool boot_high = digitalRead(pins::kBootButton) == HIGH;
  if (!boot_high) bad.add("%u(low)", pins::kBootButton);
  feedWatchdog();

  if (bad.count() == 0) {
    emit(r, bc::kGpio, Outcome::kPass, "GPIO19<->20 jumper both ways, GPIO0 high");
  } else {
    emit(r, bc::kGpio, Outcome::kFail,
         "failed [%s] - check the GPIO19-GPIO20 jumper; GPIO0 low = BOOT held or shorted",
         bad.str());
  }
}

void adc(Report& r) {
  const float pin_mv = averageMv(pins::kBatteryAdc);
  const float cell_v = pin_mv * cfg::kBatteryDividerRatio / 1000.0f;
  // No cell is fitted in the car, so any reading below the rail is fine: it
  // shows the ADC converts. Stuck at the rail means the divider is open.
  const Outcome o = pin_mv < cfg::kAdcStuckHighPinMv ? Outcome::kPass : Outcome::kFail;
  emit(r, bc::kAdc, o, "battery pin GPIO%u %.0f mV (cell %.2f V, 0 V with no cell)%s",
       pins::kBatteryAdc, static_cast<double>(pin_mv), static_cast<double>(cell_v),
       o == Outcome::kFail ? " - stuck at the rail" : "");
}

Report runBootCheck(const BootInfo& boot) {
  Report r;
  Serial.println("--- Node B board check (every boot) ---");
  const int64_t t0 = esp_timer_get_time();
  chip(r);
  flashSize(r);
  psramSize(r);
  psramPattern(r, cfg::kBootPsramTestBytes, false);
  internalRam(r);
  nvsFromBoot(r, boot);
  canLoopback(r);
  resetHistory(r, boot);
  bringUpRecord(r, boot, cfg::kRequireBringUpPass);
  printVerdict(r, t0);
  return r;
}

}  // namespace board_checks
