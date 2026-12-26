#include "board_checks.h"

#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_timer.h>

#include "../shared/check_tools.h"
#include "config.h"
#include "pins.h"

namespace board_checks {

using selftest::Outcome;
using selftest::Report;
namespace bc = p914::board_check;

void gpio(Report& r) {
  ItemList pull_bad;
  ItemList shorts;

  for (uint8_t pin : pins::kBringUpGpioPins) {
    pinMode(pin, INPUT_PULLUP);
    settle();
    const bool high = digitalRead(pin) == HIGH;
    pinMode(pin, INPUT_PULLDOWN);
    settle();
    const bool low = digitalRead(pin) == LOW;
    if (!high || !low) pull_bad.add("%u%s", pin, !high ? "(stuck low)" : "(stuck high)");
  }
  feedWatchdog();

  // Pin-to-pin shorts (solder bridges): with every pin pulled up, drive one
  // low at a time; any other pin that follows it is shorted to it.
  for (uint8_t pin : pins::kBringUpGpioPins) pinMode(pin, INPUT_PULLUP);
  settle();
  constexpr size_t n = sizeof(pins::kBringUpGpioPins);
  for (size_t i = 0; i < n; ++i) {
    const uint8_t driven = pins::kBringUpGpioPins[i];
    pinMode(driven, OUTPUT);
    digitalWrite(driven, LOW);
    settle();
    for (size_t j = i + 1; j < n; ++j) {
      const uint8_t other = pins::kBringUpGpioPins[j];
      if (digitalRead(other) == LOW) shorts.add("%u-%u", driven, other);
    }
    pinMode(driven, INPUT_PULLUP);
  }
  for (uint8_t pin : pins::kBringUpGpioPins) pinMode(pin, INPUT);  // leave them floating
  feedWatchdog();

  const bool ok = pull_bad.count() == 0 && shorts.count() == 0;
  if (ok) {
    emit(r, bc::kGpio, Outcome::kPass, "%u pins: pulls work, no shorts",
         static_cast<unsigned>(n));
  } else {
    emit(r, bc::kGpio, Outcome::kFail, "pull fail GPIO [%s] shorts [%s]", pull_bad.str(),
         shorts.str());
  }
}

void adc(Report& r) {
  ItemList bad;
  float worst_low = 0.0f;
  float worst_high = 1.0e6f;
  for (uint8_t pin : pins::kBringUpAdcPins) {
    const gpio_num_t g = static_cast<gpio_num_t>(pin);
    averageMv(pin);  // first read sets the pin up as an ADC input
    gpio_pullup_dis(g);
    gpio_pulldown_en(g);
    settle();
    const float low = averageMv(pin);
    gpio_pulldown_dis(g);
    gpio_pullup_en(g);
    settle();
    const float high = averageMv(pin);
    gpio_pullup_dis(g);
    if (low > worst_low) worst_low = low;
    if (high < worst_high) worst_high = high;
    if (selftest::judgeAdcPulls(low, high, cfg::kAdcPullLowMaxMv, cfg::kAdcPullHighMinMv) !=
        Outcome::kPass) {
      bad.add("%u(%.0f/%.0f)", pin, static_cast<double>(low), static_cast<double>(high));
    }
  }
  feedWatchdog();
  if (bad.count() == 0) {
    emit(r, bc::kAdc, Outcome::kPass, "%u ADC1 pins: pull-down max %.0f mV, pull-up min %.0f mV",
         static_cast<unsigned>(sizeof(pins::kBringUpAdcPins)), static_cast<double>(worst_low),
         static_cast<double>(worst_high));
  } else {
    emit(r, bc::kAdc, Outcome::kFail, "GPIO(mV down/up) [%s]", bad.str());
  }
}

void canPinsDiagnosis() {
  // Same jumper test as Node B's GPIO19-GPIO20 check, on GPIO4/5.
  const uint8_t ends[2][2] = {{pins::kCanTx, pins::kCanRx}, {pins::kCanRx, pins::kCanTx}};
  bool follows[2] = {false, false};
  for (size_t i = 0; i < 2; ++i) {
    const uint8_t out = ends[i][0];
    const uint8_t in = ends[i][1];
    pinMode(in, INPUT);
    pinMode(out, OUTPUT);
    digitalWrite(out, LOW);
    settle();
    const bool reads_low = digitalRead(in) == LOW;
    digitalWrite(out, HIGH);
    settle();
    const bool reads_high = digitalRead(in) == HIGH;
    pinMode(out, INPUT);
    follows[i] = selftest::judgeJumper(reads_low, reads_high) == Outcome::kPass;
  }
  feedWatchdog();
  Serial.printf("  [INFO] can_pins        plain GPIO test: GPIO%u->GPIO%u %s, GPIO%u->GPIO%u %s\r\n",
                static_cast<unsigned>(pins::kCanTx), static_cast<unsigned>(pins::kCanRx),
                follows[0] ? "follows" : "does NOT follow", static_cast<unsigned>(pins::kCanRx),
                static_cast<unsigned>(pins::kCanTx), follows[1] ? "follows" : "does NOT follow");
  if (follows[0] && follows[1]) {
    Serial.println("         The pins are connected, so the CAN controller path failed. "
                   "Send this log to the project.");
  } else {
    Serial.println("         The jumper (or transceiver) is not connecting GPIO4 and GPIO5: "
                   "check the header solder joints or try another jumper.");
  }
}

void supply(Report& r, bool battery_installed, bool supply_installed) {
  if (!battery_installed) {
    skip(r, bc::kSupplyBatt, "battery sensor not installed");
  } else {
    float batt_mv = 0.0f;
    const float pin_mv = averageMv(pins::kBatterySense);
    Outcome ob = selftest::judgeSupply(pin_mv, cfg::kBatteryDividerRatio, cfg::kBatteryMinMv,
                                       cfg::kBatteryMaxMv, cfg::kSupplyOpenBelowPinMv, batt_mv);
    // A weak battery or a cranking dip is not a board defect: warn and run.
    // An open divider still fails.
    if (ob == Outcome::kFail && pin_mv >= cfg::kSupplyOpenBelowPinMv) ob = Outcome::kWarn;
    emit(r, bc::kSupplyBatt, ob, "%.2f V (%.1f-%.1f V)", static_cast<double>(batt_mv / 1000.0f),
         static_cast<double>(cfg::kBatteryMinMv / 1000.0f),
         static_cast<double>(cfg::kBatteryMaxMv / 1000.0f));
  }
  if (!supply_installed) {
    skip(r, bc::kSupply5v, "5 V supply monitor not installed");
    return;
  }
  float sup_mv = 0.0f;
  const Outcome os = selftest::judgeSupply(
      averageMv(pins::kSensorSupplySense), cfg::kSensorSupplyDividerRatio, cfg::kSensorSupplyMinMv,
      cfg::kSensorSupplyMaxMv, cfg::kSupplyOpenBelowPinMv, sup_mv);
  emit(r, bc::kSupply5v, os, "%.2f V (%.2f-%.2f V)", static_cast<double>(sup_mv / 1000.0f),
       static_cast<double>(cfg::kSensorSupplyMinMv / 1000.0f),
       static_cast<double>(cfg::kSensorSupplyMaxMv / 1000.0f));
}

Report runBootCheck(const BootInfo& boot, bool battery_installed, bool supply_installed) {
  Report r;
  Serial.println("--- Board check (every boot) ---");
  const int64_t t0 = esp_timer_get_time();
  chip(r);
  flashSize(r);
  psramSize(r);
  psramPattern(r, cfg::kBootPsramTestBytes, false);
  internalRam(r);
  nvsFromBoot(r, boot);
  canLoopback(r);
  supply(r, battery_installed, supply_installed);
  resetHistory(r, boot);
  bringUpRecord(r, boot, cfg::kRequireBringUpPass);
  printVerdict(r, t0);
  return r;
}

}  // namespace board_checks
