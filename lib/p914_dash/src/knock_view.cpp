#include "knock_view.h"

#include <cmath>

namespace dash {
namespace {

float clamp01(float x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }

// Colour for a value given in multiples of the threshold.
KnockBarColour colourAt(float x_threshold, const KnockBarConfig& cfg) {
  if (x_threshold > 1.0f) return KnockBarColour::kRed;
  if (x_threshold >= cfg.amber_from) return KnockBarColour::kAmber;
  return KnockBarColour::kGreen;
}

}  // namespace

KnockBarColour knockSegmentColour(size_t i, size_t segments, const KnockBarConfig& cfg) {
  if (segments == 0) return KnockBarColour::kGreen;
  const float mid = (static_cast<float>(i) + 0.5f) / static_cast<float>(segments);
  return colourAt(mid * cfg.full_scale, cfg);
}

size_t knockSegmentsLit(float fill, size_t segments) {
  if (!(fill > 0.0f)) return 0;
  const float lit = std::round(clamp01(fill) * static_cast<float>(segments));
  return static_cast<size_t>(lit);
}

void KnockBars::update(const DashStore& store, int64_t now_us) {
  const float threshold = store.knockThreshold(now_us);
  const int64_t hold_us = static_cast<int64_t>(cfg_.peak_hold_ms) * 1000;
  for (size_t b = 0; b < kKnockBanks; ++b) {
    KnockBar& out = bar_[b];
    const Sig s = knockSig(b);
    const bool fitted = store.fitted(s);
    const Reading r = store.read(s, now_us);
    if (!fitted || r.state != p914::SignalState::kOk || std::isnan(threshold)) {
      out = KnockBar{};
      out.visible = fitted;
      held_[b] = 0.0f;
      held_us_[b] = -1;
      continue;
    }
    // OK with no value: listening, no spark in the last 50 ms. Counts as 0,
    // so the held peak still drops back on time.
    const float live = std::isnan(r.value) ? 0.0f : r.value;
    if (held_us_[b] < 0 || live >= held_[b] || now_us - held_us_[b] >= hold_us) {
      held_[b] = live;
      held_us_[b] = now_us;
    }
    const float span = threshold * cfg_.full_scale;
    out.visible = true;
    out.dashes = false;
    out.ratio = live;
    out.peak_ratio = held_[b];
    out.fill = span > 0.0f ? clamp01(live / span) : 0.0f;
    out.peak = span > 0.0f ? clamp01(held_[b] / span) : 0.0f;
    out.colour = colourAt(held_[b] / threshold, cfg_);
  }
}

void KnockPeaks::update(const DashStore& store, int64_t now_us) {
  for (size_t b = 0; b < kKnockBanks; ++b) {
    const Reading r = store.read(knockSig(b), now_us);
    if (r.state == p914::SignalState::kOk && !std::isnan(r.value) &&
        (!has_max_[b] || r.value > max_[b])) {
      max_[b] = r.value;
      has_max_[b] = true;
    }
    events_[b] = store.knockEvents(b) - base_[b];
  }
}

void KnockPeaks::reset(const DashStore& store) {
  for (size_t b = 0; b < kKnockBanks; ++b) {
    has_max_[b] = false;
    max_[b] = 0.0f;
    base_[b] = store.knockEvents(b);
    events_[b] = 0;
  }
}

}  // namespace dash
