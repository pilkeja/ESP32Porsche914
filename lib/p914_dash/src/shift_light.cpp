#include "shift_light.h"

namespace dash {
namespace {

constexpr uint32_t kChannelFullMa = 20;
constexpr uint32_t kIdleMa = 1;

void fill(LedFrame& out, Rgb c) {
  for (Rgb& led : out.led) led = c;
}

// Colour of pair k: by the RPM at which it starts to light.
Rgb pairColour(const ShiftConfig& cfg, size_t pair) {
  const float step = (cfg.full_rpm - cfg.fill_start_rpm) / static_cast<float>(kLedPairs);
  const float lights_at = cfg.fill_start_rpm + step * static_cast<float>(pair);
  if (lights_at < cfg.green_until_rpm) return colour::kGreen;
  if (lights_at < cfg.yellow_until_rpm) return colour::kYellow;
  return colour::kRed;
}

// Light pair k: LED k from the left end and LED k from the right end.
void setPair(LedFrame& out, size_t pair, Rgb c) {
  out.led[pair] = c;
  out.led[kLedCount - 1 - pair] = c;
}

uint8_t scale(uint8_t v, uint32_t num, uint32_t den) {
  return static_cast<uint8_t>((static_cast<uint32_t>(v) * num) / den);
}

}  // namespace

void shiftPattern(const ShiftConfig& cfg, float rpm, bool valid, LedFrame& out) {
  fill(out, colour::kOff);
  if (!cfg.enabled || !valid || !(rpm >= cfg.fill_start_rpm)) return;

  // One step per pair. Pairs below the current step are full; the pair at the
  // current step glows in proportion to how far the rpm is through it.
  const float band = cfg.full_rpm - cfg.fill_start_rpm;
  if (!(band > 0.0f) || rpm >= cfg.full_rpm) {
    for (size_t k = 0; k < kLedPairs; ++k) setPair(out, k, pairColour(cfg, k));
    return;
  }
  const float position = (rpm - cfg.fill_start_rpm) * static_cast<float>(kLedPairs) / band;
  const size_t whole = static_cast<size_t>(position);  // pairs completely lit
  const float part = position - static_cast<float>(whole);
  for (size_t k = 0; k < whole && k < kLedPairs; ++k) setPair(out, k, pairColour(cfg, k));
  if (whole < kLedPairs) {
    const Rgb c = pairColour(cfg, whole);
    const uint32_t level = static_cast<uint32_t>(part * 255.0f);
    setPair(out, whole, Rgb{scale(c.r, level, 255), scale(c.g, level, 255), scale(c.b, level, 255)});
  }
}

void shiftLight(const ShiftConfig& cfg, const AlertView& alerts, const DashStore& store,
                int64_t now_us, LedFrame& out) {
  if (alerts.leds_override) {
    fill(out, alerts.leds_red ? colour::kRed : colour::kOff);
    return;
  }
  const Reading rpm = store.read(Sig::kRpm, now_us);
  shiftPattern(cfg, rpm.value, store.engineRunning(now_us), out);
}

uint8_t clampStartupCheckS(int seconds) {
  if (seconds < kMinStartupCheckS) return kMinStartupCheckS;
  if (seconds > kMaxStartupCheckS) return kMaxStartupCheckS;
  return static_cast<uint8_t>(seconds);
}

uint8_t clampBrightnessPct(int pct) {
  if (pct < kMinBrightnessPct) return kMinBrightnessPct;
  if (pct > kMaxBrightnessPct) return kMaxBrightnessPct;
  return static_cast<uint8_t>(pct);
}

uint8_t brightnessLevel(uint8_t pct) {
  return static_cast<uint8_t>((static_cast<uint32_t>(clampBrightnessPct(pct)) * 255u + 50u) / 100u);
}

bool bootSweep(const ShiftConfig& cfg, int64_t elapsed_us, LedFrame& out) {
  fill(out, colour::kOff);
  if (elapsed_us < 0 || elapsed_us >= static_cast<int64_t>(cfg.boot_sweep_us)) return false;
  // Fill pair by pair over the first half, hold full for the second half.
  const int64_t half = static_cast<int64_t>(cfg.boot_sweep_us) / 2;
  size_t pairs = kLedPairs;
  if (half > 0 && elapsed_us < half) {
    pairs = 1 + static_cast<size_t>(elapsed_us * static_cast<int64_t>(kLedPairs) / half);
    if (pairs > kLedPairs) pairs = kLedPairs;
  }
  for (size_t k = 0; k < pairs; ++k) setPair(out, k, pairColour(cfg, k));
  return true;
}

size_t packGrb(const LedFrame& frame, uint8_t* out, size_t capacity) {
  if (out == nullptr || capacity < kLedBytes) return 0;
  for (size_t i = 0; i < kLedCount; ++i) {
    out[i * 3 + 0] = frame.led[i].g;
    out[i * 3 + 1] = frame.led[i].r;
    out[i * 3 + 2] = frame.led[i].b;
  }
  return kLedBytes;
}

uint32_t estimateCurrentMa(const LedFrame& frame) {
  uint32_t sum = 0;
  for (const Rgb& c : frame.led) sum += static_cast<uint32_t>(c.r) + c.g + c.b;
  return sum * kChannelFullMa / 255u + kIdleMa * kLedCount;
}

void applyBrightness(LedFrame& frame, uint8_t level, uint16_t max_ma) {
  for (Rgb& c : frame.led) c = Rgb{scale(c.r, level, 255), scale(c.g, level, 255), scale(c.b, level, 255)};
  const uint32_t idle = kIdleMa * kLedCount;
  if (max_ma <= idle) {
    for (Rgb& c : frame.led) c = colour::kOff;
    return;
  }
  const uint32_t ma = estimateCurrentMa(frame);
  if (ma <= max_ma) return;
  // Scale the colour current (everything above idle) to fit.
  const uint32_t budget = max_ma - idle;
  const uint32_t used = ma - idle;
  for (Rgb& c : frame.led) c = Rgb{scale(c.r, budget, used), scale(c.g, budget, used), scale(c.b, budget, used)};
}

}  // namespace dash
