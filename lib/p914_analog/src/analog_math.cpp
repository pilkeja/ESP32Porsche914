#include "analog_math.h"

#include <cmath>

namespace analog {

float curveSpan(const Curve& c) { return std::fabs(c.value_hi - c.value_lo); }

bool calibrationValid(const Calibration& cal, const ChannelConfig& cfg) {
  if (!std::isfinite(cal.offset) || !std::isfinite(cal.scale)) return false;
  if (cal.scale < kCalScaleMin || cal.scale > kCalScaleMax) return false;
  return std::fabs(cal.offset) <= curveSpan(cfg.curve) * kCalOffsetSpanFraction;
}

float senderMv(float pin_mv, float divider_ratio) { return pin_mv * divider_ratio; }

float ratiometricMv(float sender_mv, float supply_mv) {
  if (!std::isfinite(supply_mv) || !(supply_mv > 0.0f)) return sender_mv;
  return sender_mv * (kNominalSupplyMv / supply_mv);
}

float curveValue(float mv, const Curve& c) {
  const float dv = c.mv_hi - c.mv_lo;
  if (dv == 0.0f) return c.value_lo;
  return c.value_lo + (mv - c.mv_lo) * (c.value_hi - c.value_lo) / dv;
}

Result Processor::update(float pin_mv, float supply_mv, const Calibration& cal, bool warming_up) {
  using p914::SignalState;
  namespace fault = p914::fault;

  Result r;
  if (!std::isfinite(pin_mv)) {
    reset();
    r.state = SignalState::kFault;
    r.faults = fault::kCommError;
    r.value = NAN;
    return r;
  }

  const float sender = senderMv(pin_mv, cfg_.divider_ratio);
  const float mv = cfg_.ratiometric ? ratiometricMv(sender, supply_mv) : sender;
  const float value = curveValue(mv, cfg_.curve) * cal.scale + cal.offset;
  r.sender_mv = mv;
  r.value = value;

  if (cfg_.open_below_mv > 0.0f && mv < cfg_.open_below_mv) {
    reset();
    if (warming_up && cfg_.low_is_warmup) {
      r.state = SignalState::kStale;  // not ready yet; no value, no fault
      return r;
    }
    r.state = SignalState::kFault;
    r.faults = fault::kOpenCircuit;
    return r;
  }
  if (cfg_.short_above_mv > 0.0f && mv > cfg_.short_above_mv) {
    reset();
    r.state = SignalState::kFault;
    r.faults = fault::kShortCircuit;
    return r;
  }
  if (!(value >= cfg_.valid_min && value <= cfg_.valid_max)) {
    reset();
    r.state = SignalState::kFault;
    r.faults = fault::kOutOfRange;
    return r;
  }

  float v = value;
  if (v < cfg_.clamp_min) v = cfg_.clamp_min;
  if (v > cfg_.clamp_max) v = cfg_.clamp_max;
  if (!have_value_) {
    filtered_ = v;
    have_value_ = true;
  } else {
    filtered_ += cfg_.ema_alpha * (v - filtered_);
  }
  r.value = filtered_;
  r.state = SignalState::kOk;
  return r;
}

}  // namespace analog
