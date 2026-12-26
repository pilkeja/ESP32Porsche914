// Node C's part of the board checks (ESP32-S3, LILYGO T-SIM7080G): GPIO, ADC,
// power chip and modem. The checks every board shares are in
// src/shared/shared_checks.cpp. Design: docs/node_c.md.
#include "board_checks.h"

#include <string.h>

#include <Arduino.h>
#include <HardwareSerial.h>
#include <esp_timer.h>

#include "../shared/check_tools.h"
#include "config.h"
#include "pins.h"
#include "pmu.h"

namespace board_checks {

using selftest::Outcome;
using selftest::Report;
namespace bc = p914::board_check;

void gpio(Report& r) {
  ItemList pull_bad;
  ItemList shorts;
  ItemList jumper_bad;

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
  for (uint8_t pin : pins::kBringUpGpioPins) pinMode(pin, INPUT);
  feedWatchdog();

  // Jumpers: input-only pins (no pulls) must follow their driven partner.
  for (const auto& j : pins::kBringUpJumpers) {
    const uint8_t out = j[0];
    const uint8_t in = j[1];
    pinMode(in, INPUT);
    pinMode(out, OUTPUT);
    digitalWrite(out, LOW);
    settle();
    const bool reads_low = digitalRead(in) == LOW;
    digitalWrite(out, HIGH);
    settle();
    const bool reads_high = digitalRead(in) == HIGH;
    digitalWrite(out, LOW);
    pinMode(out, INPUT);
    if (selftest::judgeJumper(reads_low, reads_high) != Outcome::kPass) {
      jumper_bad.add("%u-%u", out, in);
    }
  }
  // The relay drive pin ends low, as in the main firmware.
  pinMode(pins::kRelayDrive, OUTPUT);
  digitalWrite(pins::kRelayDrive, LOW);
  feedWatchdog();

  const bool ok = pull_bad.count() == 0 && shorts.count() == 0 && jumper_bad.count() == 0;
  if (ok) {
    emit(r, bc::kGpio, Outcome::kPass, "%u pins: pulls work, no shorts; %u jumpers follow",
         static_cast<unsigned>(n), static_cast<unsigned>(sizeof(pins::kBringUpJumpers) /
                                                         sizeof(pins::kBringUpJumpers[0])));
  } else {
    emit(r, bc::kGpio, Outcome::kFail, "pull fail GPIO [%s] shorts [%s] jumpers not following [%s]",
         pull_bad.str(), shorts.str(), jumper_bad.str());
  }
}

void adc(Report& r) {
  ItemList bad;
  float worst_low = 0.0f;
  float worst_high = 1.0e6f;
  for (uint8_t pin : pins::kBringUpAdcPins) {
    uint8_t driver = 0xFF;
    for (const auto& j : pins::kBringUpJumpers) {
      if (j[1] == pin) driver = j[0];
    }
    pinMode(driver, OUTPUT);
    digitalWrite(driver, LOW);
    settle();
    const float low = averageMv(pin);
    digitalWrite(driver, HIGH);
    settle();
    const float high = averageMv(pin);
    digitalWrite(driver, LOW);
    pinMode(driver, INPUT);
    if (low > worst_low) worst_low = low;
    if (high < worst_high) worst_high = high;
    if (selftest::judgeAdcPulls(low, high, cfg::kAdcJumperLowMaxMv, cfg::kAdcJumperHighMinMv) !=
        Outcome::kPass) {
      bad.add("%u(%.0f/%.0f)", pin, static_cast<double>(low), static_cast<double>(high));
    }
  }
  feedWatchdog();
  if (bad.count() == 0) {
    emit(r, bc::kAdc, Outcome::kPass, "%u ADC1 pin(s) through the jumper: low max %.0f mV, high min %.0f mV",
         static_cast<unsigned>(sizeof(pins::kBringUpAdcPins)), static_cast<double>(worst_low),
         static_cast<double>(worst_high));
  } else {
    emit(r, bc::kAdc, simTolerant(Outcome::kFail),
         "GPIO(mV low/high) [%s] - check the GPIO11-GPIO10 jumper",
         bad.str());
  }
}

// ---------------------------------------------------------------------------
// Power chip and modem
// ---------------------------------------------------------------------------
namespace {

// Send "AT" every kModemAtRetryMs until "OK" comes back or `timeout_ms` ends.
bool modemAnswers(HardwareSerial& port, uint32_t timeout_ms) {
  char line[16] = {};
  size_t len = 0;
  const int64_t deadline = esp_timer_get_time() + static_cast<int64_t>(timeout_ms) * 1000;
  int64_t next_at = 0;
  while (esp_timer_get_time() < deadline) {
    const int64_t now = esp_timer_get_time();
    if (now >= next_at) {
      port.print("AT\r\n");
      next_at = now + static_cast<int64_t>(cfg::kModemAtRetryMs) * 1000;
    }
    while (port.available() > 0) {
      const int c = port.read();
      if (c == '\r' || c == '\n') {
        line[len] = '\0';
        if (strcmp(line, "OK") == 0) return true;
        len = 0;
      } else if (len + 1 < sizeof(line)) {
        line[len++] = static_cast<char>(c);
      }
    }
    vTaskDelay(pdMS_TO_TICKS(10));
    feedWatchdog();
  }
  return false;
}

}  // namespace

selftest::Outcome powerChip(bool required) {
  bool found = pmu::present();
  if (!found) found = pmu::begin();
  pmu::Status st;
  const bool read = found && pmu::status(st);
  const Outcome o = selftest::judgePmu(found, read && st.vbus_in, required);
  if (!found) {
    Serial.printf("  [%s] %-15s AXP2101 did not answer on I2C (SDA %u, SCL %u)\r\n",
                  selftest::outcomeName(o), "pmu", pins::kPmuSda, pins::kPmuScl);
  } else {
    Serial.printf("  [%s] %-15s AXP2101 found: VBUS %s %u mV, battery %s\r\n",
                  selftest::outcomeName(o), "pmu", st.vbus_in ? "in" : "NOT seen",
                  static_cast<unsigned>(st.vbus_mv), st.battery ? "fitted" : "not fitted");
  }
  return o;
}

selftest::Outcome modem(bool required) {
  HardwareSerial& port = Serial1;
  port.begin(cfg::kModemBaud, SERIAL_8N1, pins::kModemRx, pins::kModemTx);
  // The power key toggles the modem, so first see whether it is already on
  // (the power chip keeps its rails on through a reset of the ESP32).
  bool answered = modemAnswers(port, 2000);
  bool pulsed = false;
  bool rails = true;
  if (!answered) {
    rails = pmu::present() && pmu::modemPowerOn();
    if (rails) {
      vTaskDelay(pdMS_TO_TICKS(cfg::kModemRailSettleMs));
      pinMode(pins::kModemPwrKey, OUTPUT);
      digitalWrite(pins::kModemPwrKey, LOW);
      vTaskDelay(pdMS_TO_TICKS(cfg::kModemPwrKeyLowMs));
      digitalWrite(pins::kModemPwrKey, HIGH);
      vTaskDelay(pdMS_TO_TICKS(cfg::kModemPwrKeyPulseMs));
      digitalWrite(pins::kModemPwrKey, LOW);
      pulsed = true;
      answered = modemAnswers(port, cfg::kModemAtTimeoutMs);
    }
  }
  port.end();
  const Outcome o = selftest::judgeModem(answered, required);
  Serial.printf("  [%s] %-15s %s%s\r\n", selftest::outcomeName(o), "modem",
                answered ? "SIM7080G answered AT"
                : !rails ? "modem supply could not be switched on (power chip)"
                         : "no answer to AT on GPIO 4/5",
                pulsed ? " (after a power-key pulse)" : "");
  return o;
}

// ---------------------------------------------------------------------------
// Boot check
// ---------------------------------------------------------------------------
Report runBootCheck(const BootInfo& boot) {
  Report r;
  Serial.println("--- Node C board check (every boot) ---");
  const int64_t t0 = esp_timer_get_time();
  chip(r);
  flashSize(r);
  psramSize(r);
  psramPattern(r, cfg::kBootPsramTestBytes, false);
  internalRam(r);
  nvsFromBoot(r, boot);
  canLoopback(r, /*sim_tolerant=*/true);
  resetHistory(r, boot);
  bringUpRecord(r, boot, cfg::kRequireBringUpPass);
  printVerdict(r, t0);
  return r;
}

}  // namespace board_checks
