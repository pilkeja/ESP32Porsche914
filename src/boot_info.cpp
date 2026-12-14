#include "boot_info.h"

#include <Preferences.h>
#include <esp_system.h>

#include "config.h"

BootInfo readBootInfo() {
  BootInfo info;
  const esp_reset_reason_t reason = esp_reset_reason();
  const int raw = static_cast<int>(reason);
  info.reset_reason = (raw >= 0 && raw < 0xFF) ? static_cast<uint8_t>(raw) : 0xFF;

  Preferences prefs;
  if (prefs.begin(cfg::kNvsNamespace, false)) {
    info.boot_count = prefs.getUInt(cfg::kNvsKeyBootCount, 0) + 1;
    info.nvs_ok = prefs.putUInt(cfg::kNvsKeyBootCount, info.boot_count) == sizeof(uint32_t);
    prefs.end();
  }
  return info;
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
