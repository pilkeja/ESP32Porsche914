// shift_light.h - 28-LED shift light pattern. Node C drives the strip (see
// shift_remote.h); the settings and alerts come from the dash.
//
// Implements "Shift light" in docs/node_b_ui.md: off below the fill start,
// is a bar graph from both ends inwards towards the middle, one pair per
// 464 rpm from 1000 to 7500 (green to 5000, yellow to 6500, red to 7500); the
// next pair fades in as the rpm moves through its step. It gives way to the
// red critical-alert flash until the driver acknowledges it, even when the
// lights are switched off.
//
// Produces colours only. The RMT/WS2812B output lives in node_c/.
// Pure C++17, no heap, no hardware.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace dash {

// 60 LEDs/m WS2812B strip cut to 28 LEDs (about 18.4 inches). Even, so the two
// halves meet in the middle.
constexpr size_t kLedCount = 28;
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
  float fill_start_rpm = 1000.0f;    // first pair starts to glow here
  float full_rpm = 7500.0f;          // last pair (the middle two LEDs) is full here
  float green_until_rpm = 5000.0f;   // a pair that lights below this is green ...
  float yellow_until_rpm = 6500.0f;  // ... yellow below this, red from here up
  bool enabled = true;               // false: no rpm fill (alerts still flash)
  uint32_t boot_sweep_us = 1000000;
  // Brightness (0-255) and the strip current cap.
  uint8_t day_level = 255;
  uint8_t night_level = 40;
  uint16_t max_current_ma = 2000;
};

// The driver's shift light settings (Settings screen, saved in Node B's NVS):
// the RPM fill on or off, and the brightness from a dim minimum to the
// maximum the strip supply is rated for (ShiftConfig::max_current_ma).
// Critical alerts ignore both: they always flash at full brightness.
constexpr uint8_t kMinBrightnessPct = 5;
constexpr uint8_t kMaxBrightnessPct = 100;
constexpr uint8_t kMinStartupCheckS = 3;
constexpr uint8_t kMaxStartupCheckS = 20;
// Screen backlight. The minimum keeps the picture readable, so the slider
// cannot black out the dash.
constexpr uint8_t kMinScreenPct = 10;
constexpr uint8_t kMaxScreenPct = 100;
constexpr uint8_t kDefaultScreenPct = 80;
struct LightSettings {
  bool enabled = true;
  uint8_t brightness_pct = kMaxBrightnessPct;
  // Not a light: how long the startup check screen takes in all (Settings
  // screen, James 2026-12-20). Kept here so the Settings screen has one
  // struct to load, show and save.
  uint8_t startup_check_s = 5;
  // Screen brightness (James, 2026-12-25), here for the same reason.
  uint8_t screen_pct = kDefaultScreenPct;
};

// Clamp the saved screen brightness to 10..100 %.
uint8_t clampScreenPct(int pct);
// What to drive the backlight with: a flashing (unacknowledged) critical
// alert is never dimmer than the default, like the shift light.
uint8_t backlightPct(uint8_t screen_pct, bool alert_flashing);

// Clamp the startup check time to 3..20 seconds.
uint8_t clampStartupCheckS(int seconds);

// Clamp to the allowed range (a corrupt saved value cannot switch the strip
// to black or past the maximum).
uint8_t clampBrightnessPct(int pct);
// Brightness percent to the 0-255 level used by applyBrightness().
uint8_t brightnessLevel(uint8_t pct);

// LED pattern for an RPM. `valid` = RPM OK and the engine running; otherwise
// every LED is off.
void shiftPattern(const ShiftConfig& cfg, float rpm, bool valid, LedFrame& out);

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
