#include "rpm_math.h"

namespace rpm {

namespace {

size_t clampWindow(size_t n) {
  if (n < 1) return 1;
  return n > kMaxGlitchWindowSamples ? kMaxGlitchWindowSamples : n;
}

}  // namespace

float rpmFromPeriodUs(float period_us, float pulses_per_rev) {
  if (!(period_us > 0.0f) || !(pulses_per_rev > 0.0f)) return 0.0f;
  return 60.0e6f / (period_us * pulses_per_rev);
}

Processor::Processor(const Config& cfg) : cfg_(cfg) {
  cfg_.glitch_window_samples = clampWindow(cfg.glitch_window_samples);
}

void Processor::reset() {
  ema_ = 0.0f;
  ema_valid_ = false;
  for (uint32_t& g : glitch_ring_) g = 0;
  ring_pos_ = 0;
}

Output Processor::update(const EdgeWindow& snap, int64_t now_us) {
  Output out;

  // Glitches over the last N samples (one 0x101 period by default).
  glitch_ring_[ring_pos_] = snap.glitches;
  ring_pos_ = (ring_pos_ + 1) % cfg_.glitch_window_samples;
  uint32_t glitches = 0;
  for (size_t i = 0; i < cfg_.glitch_window_samples; ++i) {
    const uint32_t g = glitch_ring_[i];
    glitches = (UINT32_MAX - glitches < g) ? UINT32_MAX : glitches + g;
  }
  out.glitches_in_window = glitches;

  const bool timed_out =
      !snap.have_edge || now_us - snap.last_edge_us > static_cast<int64_t>(cfg_.zero_timeout_us);
  if (timed_out || snap.last_period_us == 0) {
    ema_valid_ = false;
    ema_ = 0.0f;
    out.stopped = true;
    return out;  // rpm 0, period 0
  }

  const float period_us = snap.count > 0
                              ? static_cast<float>(snap.sum_us) / static_cast<float>(snap.count)
                              : static_cast<float>(snap.last_period_us);
  const float raw = rpmFromPeriodUs(period_us, cfg_.pulses_per_rev);

  if (ema_valid_) {
    ema_ += cfg_.ema_alpha * (raw - ema_);
  } else {
    ema_ = raw;
    ema_valid_ = true;
  }

  out.stopped = false;
  out.period_us = period_us;
  out.rpm_raw = raw;
  out.rpm = ema_;
  out.over_rev = raw > cfg_.max_valid_rpm;
  return out;
}

}  // namespace rpm
