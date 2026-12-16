// Node C copy of src/node_a/boot_info.h (same code, built against Node C's config.h and pins.h).
// Keep the two in step until the driver moves into a shared library.
// boot_info.h - Reset reason, persistent boot counter, reset history and the
// bring-up record, read once at boot.
#pragma once

#include <stdint.h>

struct BootInfo {
  uint8_t reset_reason = 0xFF;  // esp_reset_reason_t, 0xFF if out of range
  uint32_t boot_count = 0;      // 0 if NVS could not be opened
  uint8_t reset_streak = 0;     // abnormal resets in a row, including this one
  uint32_t brownouts = 0;       // brownout / power-glitch resets since NVS was erased
  uint8_t bringup_version = 0;  // bring-up firmware version that passed here, 0 = never
  bool nvs_ok = false;
};

// Read esp_reset_reason(), then update the boot counter, the reset streak and
// the brownout count in NVS. Call once from setup().
BootInfo readBootInfo();

// Bring-up firmware only: record that this board passed (`version`) or
// failed (0, which blocks live mode). A pass also clears the reset streak.
// Returns false if NVS could not be written.
bool recordBringUpResult(uint8_t version);

const char* resetReasonName(uint8_t reason);
