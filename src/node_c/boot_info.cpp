// Node C copy of src/node_a/boot_info.cpp (same code, built against Node C's config.h and pins.h).
// Keep the two in step until the driver moves into a shared library.
#include "boot_info.h"

#include <Preferences.h>
#include <esp_system.h>

#include <selftest.h>

#include "config.h"

// lib/p914_selftest classifies resets by these numbers.
static_assert(selftest::reset::kPowerOn == ESP_RST_POWERON, "reset code mismatch");
static_assert(selftest::reset::kSoftware == ESP_RST_SW, "reset code mismatch");
static_assert(selftest::reset::kPanic == ESP_RST_PANIC, "reset code mismatch");
static_assert(selftest::reset::kIntWdt == ESP_RST_INT_WDT, "reset code mismatch");
static_assert(selftest::reset::kTaskWdt == ESP_RST_TASK_WDT, "reset code mismatch");
static_assert(selftest::reset::kOtherWdt == ESP_RST_WDT, "reset code mismatch");
static_assert(selftest::reset::kBrownout == ESP_RST_BROWNOUT, "reset code mismatch");
static_assert(selftest::reset::kUsb == ESP_RST_USB, "reset code mismatch");
static_assert(selftest::reset::kEfuse == ESP_RST_EFUSE, "reset code mismatch");
static_assert(selftest::reset::kPowerGlitch == ESP_RST_PWR_GLITCH, "reset code mismatch");
static_assert(selftest::reset::kCpuLockup == ESP_RST_CPU_LOCKUP, "reset code mismatch");

BootInfo readBootInfo() {
  BootInfo info;
  const esp_reset_reason_t reason = esp_reset_reason();
  const int raw = static_cast<int>(reason);
  info.reset_reason = (raw >= 0 && raw < 0xFF) ? static_cast<uint8_t>(raw) : 0xFF;

  Preferences prefs;
  if (prefs.begin(cfg::kNvsNamespace, false)) {
    info.boot_count = prefs.getUInt(cfg::kNvsKeyBootCount, 0) + 1;
    info.reset_streak =
        selftest::nextResetStreak(prefs.getUChar(cfg::kNvsKeyResetStreak, 0), info.reset_reason);
    info.brownouts = prefs.getUInt(cfg::kNvsKeyBrownouts, 0);
    if (selftest::isSupplyReset(info.reset_reason)) ++info.brownouts;
    info.bringup_version = prefs.getUChar(cfg::kNvsKeyBringUpVer, 0);

    // Write only what changed (flash wear); the boot counter changes every boot.
    bool ok = prefs.putUInt(cfg::kNvsKeyBootCount, info.boot_count) == sizeof(uint32_t);
    if (prefs.getUChar(cfg::kNvsKeyResetStreak, 0) != info.reset_streak) {
      ok = prefs.putUChar(cfg::kNvsKeyResetStreak, info.reset_streak) == sizeof(uint8_t) && ok;
    }
    if (selftest::isSupplyReset(info.reset_reason)) {
      ok = prefs.putUInt(cfg::kNvsKeyBrownouts, info.brownouts) == sizeof(uint32_t) && ok;
    }
    info.nvs_ok = ok;
    prefs.end();
  }
  return info;
}

bool recordBringUpResult(uint8_t version) {
  Preferences prefs;
  if (!prefs.begin(cfg::kNvsNamespace, false)) return false;
  bool ok = prefs.putUChar(cfg::kNvsKeyBringUpVer, version) == sizeof(uint8_t);
  if (version != 0) ok = prefs.putUChar(cfg::kNvsKeyResetStreak, 0) == sizeof(uint8_t) && ok;
  prefs.end();
  return ok;
}

const char* resetReasonName(uint8_t reason) {
  switch (static_cast<esp_reset_reason_t>(reason)) {
    case ESP_RST_UNKNOWN: return "unknown";
    case ESP_RST_POWERON: return "power-on";
    case ESP_RST_EXT: return "external pin";
    case ESP_RST_SW: return "software";
    case ESP_RST_PANIC: return "panic";
    case ESP_RST_INT_WDT: return "interrupt watchdog";
    case ESP_RST_TASK_WDT: return "task watchdog";
    case ESP_RST_WDT: return "other watchdog";
    case ESP_RST_DEEPSLEEP: return "deep sleep";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_SDIO: return "SDIO";
    case ESP_RST_USB: return "USB";
    case ESP_RST_JTAG: return "JTAG";
    case ESP_RST_EFUSE: return "efuse";
    case ESP_RST_PWR_GLITCH: return "power glitch";
    case ESP_RST_CPU_LOCKUP: return "CPU lockup";
    default: break;
  }
  return "?";
}
