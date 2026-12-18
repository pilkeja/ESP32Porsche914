// shift_light.h - Node B 16-LED shift light pattern.
//
// Implements "Shift light" in docs/node_b_ui.md: off below the fill start,
// fills from both ends inwards (green, yellow, red) up to the shift point,
// flashes blue at the shift point, solid red over-rev, and gives way to the
// red critical-alert flash until the driver acknowledges it.
//
// Produces colours only. The RMT/WS2812B output lives in node_b/.
// Pure C++17, no heap, no hardware.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "alerts.h"
#include "dash_store.h"

namespace dash {

constexpr size_t kLedCount = 16;
constexpr size_t kLedPairs = kLedCount / 2;
static_assert(kLedCount % 2 == 0, "The strip fills in pairs from both ends");

struct Rgb {
  uint8_t r = 0;
  uint8_t g = 0;
  uint8_t b = 0;
};

constexpr bool operator==(const Rgb& a, const Rgb& b) {
  return a.r == b.r && a.g == b.g && a.b == b.b;
}
constexpr bool operator!=(const Rgb& a, const Rgb& b) { return !(a == b); }

namespace colour {
constexpr Rgb kOff{0, 0, 0};
constexpr Rgb kGreen{0, 255, 0};
constexpr Rgb kYellow{255, 180, 0};
constexpr Rgb kRed{255, 0, 0};
constexpr Rgb kBlue{0, 0, 255};
}  // namespace colour

struct LedFrame {
  Rgb led[kLedCount];
};

struct ShiftConfig {
  float fill_start_rpm = 4800.0f;
  float shift_rpm = 6000.0f;     // flash from here
  float over_rev_rpm = 6200.0f;  // solid red above this
  uint32_t shift_flash_half_us = 62500;  // 8 Hz flash
  uint8_t green_pairs = 3;  // outermost pairs; then yellow ...
  uint8_t yellow_pairs = 3; // ... then the rest red
  uint32_t boot_sweep_us = 1000000;
  // Brightness (0-255) and the strip current cap.
  uint8_t day_level = 255;
  uint8_t night_level = 40;
  uint16_t max_current_ma = 300;
};

// LED pattern for an RPM. `valid` = RPM OK and the engine running; otherwise
// every LED is off.
void shiftPattern(const ShiftConfig& cfg, float rpm, bool valid, int64_t now_us, LedFrame& out);

// The full shift light: the red critical flash while a critical alert is
// unacknowledged, otherwise the RPM pattern.
void shiftLight(const ShiftConfig& cfg, const AlertView& alerts, const DashStore& store,
                int64_t now_us, LedFrame& out);

// Start-up sweep: fills the strip once over boot_sweep_us so every LED is
// seen to work. Returns false (and all off) once the sweep is over.
bool bootSweep(const ShiftConfig& cfg, int64_t elapsed_us, LedFrame& out);

// WS2812B wants each LED as three bytes in green, red, blue order. Writes
// kLedCount * 3 bytes to `out` (LED 0 first) and returns the count, or 0 when
// `capacity` is too small.
constexpr size_t kLedBytes = kLedCount * 3;
size_t packGrb(const LedFrame& frame, uint8_t* out, size_t capacity);

// Estimated strip current in mA (WS2812B: about 20 mA per colour channel at
// full, plus about 1 mA per LED idle).
uint32_t estimateCurrentMa(const LedFrame& frame);

// Scale to a brightness level (0-255), then further down if needed so the
// estimated current stays under max_ma.
void applyBrightness(LedFrame& frame, uint8_t level, uint16_t max_ma);

}  // namespace dash
