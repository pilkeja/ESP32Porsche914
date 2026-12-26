#include "node_sleep.h"

#include <Arduino.h>
#include <Preferences.h>
#include <driver/rtc_io.h>
#include <esp_rtc_time.h>
#include <esp_sleep.h>
#include <esp_timer.h>

#include "config.h"
#include "pins.h"
#include "pmu.h"

namespace node_sleep {

namespace {

static_assert(pins::kIgnitionSense <= 21 && pins::kPmuIrq <= 21,
              "only GPIO 0-21 can wake the ESP32-S3");
constexpr uint64_t kKeyMask = 1ull << pins::kIgnitionSense;
constexpr uint64_t kPmuMask = 1ull << pins::kPmuIrq;

struct Before {
  uint64_t rtc_us = 0;      // when the sleep began
  uint64_t planned_us = 0;
  uint32_t now_ms = 0;
};
RTC_DATA_ATTR Slot<Before> g_kept_before;

struct Entry {
  uint32_t at_s = 0;
  uint32_t value = 0;
  Event event = Event::kStart;
};
struct Log {
  uint32_t next = 0;  // entries written so far
  Entry entry[cfg::kPowerLogLen];
};
RTC_NOINIT_ATTR Slot<Log> g_kept_log;
Log g_log;

Wake g_wake;
uint32_t g_base_ms = 0;

uint32_t rtcSeconds() { return static_cast<uint32_t>(esp_rtc_get_time_us() / 1000000u); }

void releaseWakePins() {
  for (const uint8_t pin : {pins::kIgnitionSense, pins::kPmuIrq}) {
    const gpio_num_t g = static_cast<gpio_num_t>(pin);
    rtc_gpio_hold_dis(g);
    rtc_gpio_deinit(g);
    pinMode(pin, INPUT_PULLUP);
  }
}

const char* eventName(Event e) {
  switch (e) {
    case Event::kStart: return "started, reset reason";
    case Event::kWokeByTimer: return "woke by timer, ms late";
    case Event::kWokeByKey: return "woke by the key";
    case Event::kWokeByPower: return "woke by car power";
    case Event::kSleep: return "sleep, seconds";
    case Event::kOff: return "switching off";
    case Event::kCancelled: return "sleep or switch-off cancelled";
    case Event::kPowerLost: return "car power lost";
    case Event::kPowerBack: return "car power back";
    case Event::kPositionSent: return "position sent";
    case Event::kTrackingOn: return "tracking on";
    case Event::kTrackingOff: return "tracking off";
    case Event::kStopped: return "car stopped";
    case Event::kMoving: return "car moving";
    case Event::kCount: break;
  }
  return "?";
}

}  // namespace

void begin() {
  if (!recall(g_kept_log, g_log)) g_log = Log();
  Before before;
  if (esp_reset_reason() == ESP_RST_DEEPSLEEP && recall(g_kept_before, before)) {
    const uint64_t slept_us = esp_rtc_get_time_us() - before.rtc_us;
    const uint32_t causes = esp_sleep_get_wakeup_causes();
    const uint64_t pins = esp_sleep_get_ext1_wakeup_status();
    g_wake.from_sleep = true;
    g_wake.by_timer = (causes & (1u << ESP_SLEEP_WAKEUP_TIMER)) != 0;
    if (causes & (1u << ESP_SLEEP_WAKEUP_EXT1)) {
      g_wake.by_key = (pins & kKeyMask) != 0;
      g_wake.by_power = (pins & kPmuMask) != 0;
    }
    g_wake.slept_s = static_cast<uint32_t>(slept_us / 1000000u);
    if (g_wake.by_timer && slept_us > before.planned_us) {
      g_wake.latency_ms = static_cast<uint32_t>((slept_us - before.planned_us) / 1000u);
    }
    g_base_ms = before.now_ms + static_cast<uint32_t>(slept_us / 1000u) -
                static_cast<uint32_t>(esp_timer_get_time() / 1000);
  }
  releaseWakePins();
  if (!g_wake.from_sleep) {
    log(Event::kStart, static_cast<uint32_t>(esp_reset_reason()));
  } else if (g_wake.by_key) {
    log(Event::kWokeByKey);
  } else if (g_wake.by_power) {
    log(Event::kWokeByPower);
  } else {
    log(Event::kWokeByTimer, g_wake.latency_ms);
  }
}

const Wake& wake() { return g_wake; }

uint32_t nowMs() { return g_base_ms + static_cast<uint32_t>(esp_timer_get_time() / 1000); }

void sleep(uint32_t sleep_s) {
  const gpio_num_t key = static_cast<gpio_num_t>(pins::kIgnitionSense);
  const gpio_num_t irq = static_cast<gpio_num_t>(pins::kPmuIrq);
  // A power chip line that stays low would wake the board at once, every time.
  // Then only the key and the timer wake it, and the timer runs at most
  // kBlindSleepMaxS.
  const bool irq_ok = pmu::wakeOnCarPower() && digitalRead(pins::kPmuIrq) == HIGH;
  if (!irq_ok && sleep_s > cfg::kBlindSleepMaxS) sleep_s = cfg::kBlindSleepMaxS;

  // Read again now that the wake-up is armed: power that came back just before
  // that would not wake the board.
  pmu::Status st;
  if (!pmu::status(st) || st.vbus_in) {
    Serial.println("[POWER] did not go to sleep (car power)");
    return;
  }

  Before before;
  before.planned_us = static_cast<uint64_t>(sleep_s) * 1000000u;
  esp_err_t err = esp_sleep_enable_timer_wakeup(before.planned_us);
  if (err == ESP_OK) {
    err = esp_sleep_enable_ext1_wakeup_io(irq_ok ? kKeyMask | kPmuMask : kKeyMask,
                                          ESP_EXT1_WAKEUP_ANY_LOW);
  }
  // The pull-ups must stay on while asleep.
  if (err == ESP_OK) err = esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
  if (err == ESP_OK) err = rtc_gpio_pullup_en(key);
  if (err == ESP_OK) err = rtc_gpio_pulldown_dis(key);
  if (err == ESP_OK) err = rtc_gpio_pullup_en(irq);
  if (err == ESP_OK) err = rtc_gpio_pulldown_dis(irq);
  if (err == ESP_OK && digitalRead(pins::kIgnitionSense) == HIGH) {
    log(Event::kSleep, sleep_s);
    Serial.printf("[POWER] asleep for %lu s\r\n", static_cast<unsigned long>(sleep_s));
    Serial.flush();
    before.now_ms = nowMs();
    before.rtc_us = esp_rtc_get_time_us();
    keep(g_kept_before, before);
    err = esp_deep_sleep_try_to_start();  // returns only if a wake-up is already waiting
  }
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  releaseWakePins();
  Serial.printf("[POWER] did not go to sleep (%s)\r\n", esp_err_to_name(err));
}

void notePlannedOff(bool planned) {
  Preferences prefs;
  if (!prefs.begin(cfg::kNvsNamespace, false)) return;
  prefs.putBool(cfg::kNvsKeyPlannedOff, planned);
  prefs.end();
}

bool takePlannedOff() {
  Preferences prefs;
  if (!prefs.begin(cfg::kNvsNamespace, false)) return false;
  const bool planned = prefs.getBool(cfg::kNvsKeyPlannedOff, false);
  if (planned) prefs.putBool(cfg::kNvsKeyPlannedOff, false);
  prefs.end();
  return planned;
}

void log(Event e, uint32_t value) {
  Entry& n = g_log.entry[g_log.next % cfg::kPowerLogLen];
  n.at_s = rtcSeconds();
  n.value = value;
  n.event = e;
  ++g_log.next;
  keep(g_kept_log, g_log);
}

void printLog() {
  const uint32_t now_s = rtcSeconds();
  const uint32_t n = g_log.next < cfg::kPowerLogLen ? g_log.next : cfg::kPowerLogLen;
  for (uint32_t i = g_log.next - n; i != g_log.next; ++i) {
    const Entry& e = g_log.entry[i % cfg::kPowerLogLen];
    Serial.printf("  %6lu s ago: %s", static_cast<unsigned long>(now_s - e.at_s),
                  eventName(e.event));
    if (e.event == Event::kStart || e.event == Event::kSleep || e.event == Event::kWokeByTimer) {
      Serial.printf(" %lu", static_cast<unsigned long>(e.value));
    }
    Serial.println();
  }
}

}  // namespace node_sleep
