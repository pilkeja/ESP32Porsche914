// boot_info.h - Reset reason and persistent boot counter, read once at boot.
#pragma once

#include <stdint.h>

struct BootInfo {
  uint8_t reset_reason = 0xFF;  // esp_reset_reason_t, 0xFF if out of range
  uint32_t boot_count = 0;      // 0 if NVS could not be opened
  bool nvs_ok = false;
};

// Read esp_reset_reason() and increment the boot counter in NVS.
// Call once from setup().
BootInfo readBootInfo();

const char* resetReasonName(uint8_t reason);
