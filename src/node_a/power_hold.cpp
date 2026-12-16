// power_hold.cpp - see power_hold.h.
#include "power_hold.h"

#include <Arduino.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>

#include <atomic>

#include "config.h"
#include "garage_wifi.h"
#include "i2c_bus.h"
#include "logger.h"
#include "ota_update.h"
#include "pins.h"

namespace power_hold {
namespace {

// MCP23008 registers.
constexpr uint8_t kRegIodir = 0x00;  // 1 = input (power-on default 0xFF)
constexpr uint8_t kRegOlat = 0x0A;   // output latch
constexpr uint8_t kHoldMask = static_cast<uint8_t>(1u << cfg::kPowerHoldBit);

I2cBus* g_bus = nullptr;
power::Debounce g_ignition(cfg::kIgnitionDebounceSamples);
power::Hold g_rules(power::Limits{cfg::kPowerLogCloseMs, cfg::kPowerOtaHoldMs, cfg::kPowerGarageMaxMs});

std::atomic<bool> g_key_on{false};
std::atomic<bool> g_started{false};
std::atomic<bool> g_expander_ok{false};
std::atomic<bool> g_held_at_boot{false};
std::atomic<uint32_t> g_expander_errors{0};
std::atomic<uint32_t> g_state_word{0};  // state | release << 8 | hold << 16
std::atomic<uint32_t> g_key_offs{0};
std::atomic<uint32_t> g_in_state_s{0};

// Power task only.
bool g_applied_known = false;
bool g_applied = false;
uint32_t g_next_try_ms = 0;
uint32_t g_next_verify_ms = 0;

uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

// Read the hold as the expander has it now. False if it did not answer.
bool readHold(bool& on) {
  uint8_t iodir = 0;
  uint8_t olat = 0;
  if (g_bus == nullptr || !g_bus->ready() ||
      !g_bus->readReg8(cfg::kPowerExpanderAddress, kRegIodir, iodir, cfg::kI2cLockTimeoutMs) ||
      !g_bus->readReg8(cfg::kPowerExpanderAddress, kRegOlat, olat, cfg::kI2cLockTimeoutMs)) {
    return false;
  }
  on = (iodir & kHoldMask) == 0 && (olat & kHoldMask) != 0;
  return true;
}

// Write the hold: latch first, then make the pin an output, so it never
// glitches the wrong way. Only GP0 is touched.
bool writeHold(bool on) {
  if (g_bus == nullptr || !g_bus->ready()) return false;
  uint8_t iodir = 0;
  uint8_t olat = 0;
  if (!g_bus->readReg8(cfg::kPowerExpanderAddress, kRegIodir, iodir, cfg::kI2cLockTimeoutMs) ||
      !g_bus->readReg8(cfg::kPowerExpanderAddress, kRegOlat, olat, cfg::kI2cLockTimeoutMs)) {
    return false;
  }
  olat = on ? static_cast<uint8_t>(olat | kHoldMask) : static_cast<uint8_t>(olat & ~kHoldMask);
  iodir = static_cast<uint8_t>(iodir & ~kHoldMask);
  if (!g_bus->writeReg8(cfg::kPowerExpanderAddress, kRegOlat, olat, cfg::kI2cLockTimeoutMs) ||
      !g_bus->writeReg8(cfg::kPowerExpanderAddress, kRegIodir, iodir, cfg::kI2cLockTimeoutMs)) {
    return false;
  }
  bool now_on = false;
  return readHold(now_on) && now_on == on;
}

void setExpanderOk(bool ok) {
  if (g_expander_ok.exchange(ok) != ok) {
    Serial.printf("[PWR] supply hold expander (MCP23008 at 0x%02X) %s\r\n",
                  cfg::kPowerExpanderAddress, ok ? "answering" : "NOT answering: the supply follows the key");
  }
}

// Make the expander match the rules: on a change at once, otherwise check it
// every second (an expander that lost power or was disturbed is rewritten),
// and retry a missing one every kPowerExpanderRetryMs.
void applyHold(bool want, uint32_t now) {
  const bool changed = !g_applied_known || want != g_applied;
  if (!g_expander_ok && !changed && now < g_next_try_ms) return;
  if (g_expander_ok && !changed && now < g_next_verify_ms) return;
  g_next_verify_ms = now + 1000;
  bool have = false;
  bool ok = readHold(have);
  if (ok && have != want) ok = writeHold(want);
  if (!ok) {
    g_expander_errors.fetch_add(1);
    g_next_try_ms = now + cfg::kPowerExpanderRetryMs;
    g_applied_known = false;
    setExpanderOk(false);
    return;
  }
  g_applied_known = true;
  g_applied = want;
  setExpanderOk(true);
}

void publish(uint32_t now) {
  g_state_word = static_cast<uint32_t>(g_rules.state()) |
                 (static_cast<uint32_t>(g_rules.lastRelease()) << 8) |
                 (static_cast<uint32_t>(g_rules.holdOn() ? 1u : 0u) << 16);
  g_key_offs = g_rules.keyOffs();
  g_in_state_s = g_rules.inStateMs(now) / 1000;
}

}  // namespace

void begin(I2cBus& bus) {
  g_bus = &bus;
  pinMode(pins::kIgnitionIn, INPUT_PULLUP);
  bool held = false;
  const bool ok = readHold(held);
  g_held_at_boot = ok && held;
  g_expander_ok = ok;
  Serial.printf("Power: ignition sense GPIO%u (low = key on), supply hold expander MCP23008 at "
                "0x%02X %s%s\r\n",
                pins::kIgnitionIn, cfg::kPowerExpanderAddress,
                ok ? "found" : "NOT found (the supply follows the key; no garage sessions)",
                ok && held ? ", hold already on (kept through the restart)" : "");
  if (ok) {
    // Leave the hold as it is until the rules decide (first task cycle).
    g_applied_known = true;
    g_applied = held;
  }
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
    if (key_changed) Serial.printf("[PWR] key %s\r\n", key_on ? "on" : "off");

    const garage_wifi::Status gs = garage_wifi::status();
    power::Inputs in;
    in.now_ms = now;
    in.key_on = key_on;
    in.log_closed = logger::fileClosed();
    in.ota_pending = ota_update::status().pending_verify;
    in.session_wanted = gs.state != garage::State::kOff;
    if (g_rules.update(in)) {
      if (g_rules.state() == power::State::kReleased) {
        Serial.printf("[PWR] supply released (%s). In the car the telemetry nodes switch off now; "
                      "on the bench Node A keeps running.\r\n",
                      power::releaseName(g_rules.lastRelease()));
      } else {
        Serial.printf("[PWR] %s: supply held\r\n", power::stateName(g_rules.state()));
      }
    }
    logger::setRecording(g_rules.recording());
    applyHold(g_rules.holdOn(), now);
    publish(now);
  }
}

bool keyOn() { return g_started && g_key_on; }

bool canHold() { return g_expander_ok; }

Status status() {
  const uint32_t w = g_state_word;
  Status s = {};
  s.state = static_cast<power::State>(w & 0xFFu);
  s.last_release = static_cast<power::Release>((w >> 8) & 0xFFu);
  s.hold_on = ((w >> 16) & 1u) != 0;
  s.key_on = keyOn();
  s.expander_ok = g_expander_ok;
  s.held_at_boot = g_held_at_boot;
  s.key_offs = g_key_offs;
  s.in_state_s = g_in_state_s;
  s.expander_errors = g_expander_errors;
  return s;
}

}  // namespace power_hold
