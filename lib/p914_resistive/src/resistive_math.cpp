#include "resistive_math.h"

#include <cmath>

namespace resistive {

float tableSpan(const ChannelConfig& cfg) {
  if (cfg.table == nullptr || cfg.points < 2) return 0.0f;
  float lo = cfg.table[0].value;
  float hi = lo;
  for (size_t i = 1; i < cfg.points; ++i) {
    if (cfg.table[i].value < lo) lo = cfg.table[i].value;
    if (cfg.table[i].value > hi) hi = cfg.table[i].value;
  }
  return hi - lo;
}

bool calibrationValid(const Calibration& cal, const ChannelConfig& cfg) {
  if (!std::isfinite(cal.offset) || !std::isfinite(cal.scale)) return false;
  if (cal.scale < kCalScaleMin || cal.scale > kCalScaleMax) return false;
  return std::fabs(cal.offset) <= tableSpan(cfg) * kCalOffsetSpanFraction;
}

bool tableValid(const ChannelConfig& cfg) {
  if (cfg.table == nullptr || cfg.points < 2) return false;
  for (size_t i = 0; i < cfg.points; ++i) {
    if (!std::isfinite(cfg.table[i].ohms) || !std::isfinite(cfg.table[i].value)) return false;
    if (cfg.log_ohms && !(cfg.table[i].ohms > 0.0f)) return false;
    if (i > 0 && !(cfg.table[i].ohms > cfg.table[i - 1].ohms)) return false;
  }
  return true;
}

float senderOhms(float sender_mv, float ref_mv, float pull_up_ohms) {
  if (!std::isfinite(sender_mv) || !std::isfinite(ref_mv) || !(ref_mv > 0.0f) ||
      !(pull_up_ohms > 0.0f)) {
    return NAN;
  }
  if (sender_mv <= 0.0f) return 0.0f;
  if (sender_mv >= ref_mv) return INFINITY;
  return pull_up_ohms * sender_mv / (ref_mv - sender_mv);
}

namespace {

float axis(float ohms, bool log_ohms) {
  if (!log_ohms) return ohms;
  // log(0) is -inf; a dead short is caught by short_below_ohms first, so
  // only clamp here to keep the maths finite.
  return std::log(ohms > 1e-3f ? ohms : 1e-3f);
}

float lerp(float x, const Point& a, const Point& b, bool log_ohms) {
  const float xa = axis(a.ohms, log_ohms);
  const float xb = axis(b.ohms, log_ohms);
  if (xb == xa) return a.value;
  return a.value + (axis(x, log_ohms) - xa) * (b.value - a.value) / (xb - xa);
}

}  // namespace

float tableValue(float ohms, const ChannelConfig& cfg) {
  if (!tableValid(cfg) || !std::isfinite(ohms)) return NAN;
  const Point* t = cfg.table;
  const size_t n = cfg.points;
  if (ohms <= t[0].ohms) return lerp(ohms, t[0], t[1], cfg.log_ohms);
  for (size_t i = 1; i < n; ++i) {
    if (ohms <= t[i].ohms) return lerp(ohms, t[i - 1], t[i], cfg.log_ohms);
  }
  return lerp(ohms, t[n - 2], t[n - 1], cfg.log_ohms);
}

bool betaValid(float r25_ohms, float beta) {
  return std::isfinite(r25_ohms) && std::isfinite(beta) && r25_ohms >= kBetaR25Min &&
         r25_ohms <= kBetaR25Max && beta >= kBetaBMin && beta <= kBetaBMax;
}

float betaOhms(float r25_ohms, float beta, float temp_c) {
  constexpr float kT25 = 298.15f;
  const float t = temp_c + 273.15f;
  if (!(t > 0.0f)) return NAN;
  return r25_ohms * std::exp(beta * (1.0f / t - 1.0f / kT25));
}

bool fillBetaTable(float r25_ohms, float beta, float t_lo_c, float t_hi_c, Point* out, size_t n) {
  if (out == nullptr || n < 2 || !betaValid(r25_ohms, beta) || !(t_hi_c > t_lo_c) ||
      !(t_lo_c > -273.0f)) {
    return false;
  }
  const float step = (t_hi_c - t_lo_c) / static_cast<float>(n - 1);
  for (size_t i = 0; i < n; ++i) {
    const float t = t_hi_c - step * static_cast<float>(i);
    out[i] = {betaOhms(r25_ohms, beta, t), t};
  }
  return true;
}

bool betaConfig(float r25_ohms, float beta, const ChannelConfig& base, Point* buf,
                ChannelConfig& out) {
  if (!fillBetaTable(r25_ohms, beta, kBetaTableLoC, kBetaTableHiC, buf, kBetaPoints)) return false;
  out = base;
  out.table = buf;
  out.points = kBetaPoints;
  out.log_ohms = true;
  out.open_above_ohms = 2.0f * buf[kBetaPoints - 1].ohms;  // -40 C
  out.short_below_ohms = 0.5f * buf[0].ohms;               // 200 C
  return true;
}

Result Processor::bad(Result r) {
  if (bad_in_row_ < 255) ++bad_in_row_;
  const uint8_t need = cfg_.fault_debounce > 0 ? cfg_.fault_debounce : 1;
  if (bad_in_row_ < need) {
    r.publish = false;  // keep the last good value for now
    return r;
  }
  have_value_ = false;  // a recovered sender reads its true value at once
  r.state = p914::SignalState::kFault;
  return r;
}

Result Processor::updateBad(uint8_t fault_bits) {
  Result r;
  r.value = NAN;
  r.ohms = NAN;
  r.faults = fault_bits;
  return bad(r);
}

Result Processor::update(float sender_mv, float ref_mv, const Calibration& cal) {
  namespace fault = p914::fault;

  Result r;
  r.ohms = senderOhms(sender_mv, ref_mv, cfg_.pull_up_ohms);
  r.value = NAN;
  if (std::isnan(r.ohms)) {
    r.faults = fault::kCommError;
    return bad(r);
  }
  if (r.ohms > cfg_.open_above_ohms) {
    r.faults = fault::kOpenCircuit;
    return bad(r);
  }
  if (cfg_.short_below_ohms > 0.0f && r.ohms < cfg_.short_below_ohms) {
    r.faults = fault::kShortCircuit;
    return bad(r);
  }
  const float value = tableValue(r.ohms, cfg_) * cal.scale + cal.offset;
  if (!(value >= cfg_.valid_min && value <= cfg_.valid_max)) {
    r.value = value;  // sent with state fault, for diagnostics
    r.faults = fault::kOutOfRange;
    return bad(r);
  }

  bad_in_row_ = 0;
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
  r.state = p914::SignalState::kOk;
  return r;
}

}  // namespace resistive

namespace ads1115 {

uint16_t startWord(uint8_t input, Pga pga, Rate rate) {
  const uint16_t mux = static_cast<uint16_t>(0x4u | (input & 0x3u)) << 12;  // AINx vs GND
  return static_cast<uint16_t>(kConfigOs | mux | (static_cast<uint16_t>(pga) << 9) |
                               kConfigModeSingle | (static_cast<uint16_t>(rate) << 5) |
                               kConfigCompDisable);
}

bool conversionDone(uint16_t config_readback, uint16_t start) {
  constexpr uint16_t kMatch = kConfigMuxMask | kConfigPgaMask | kConfigModeSingle;
  if ((config_readback & kConfigOs) == 0) return false;  // still converting
  return (config_readback & kMatch) == (start & kMatch);
}

float fullScaleMv(Pga pga) {
  switch (pga) {
    case Pga::k6144mV: return 6144.0f;
    case Pga::k4096mV: return 4096.0f;
    case Pga::k2048mV: return 2048.0f;
    case Pga::k1024mV: return 1024.0f;
    case Pga::k512mV: return 512.0f;
    case Pga::k256mV: return 256.0f;
  }
  return 2048.0f;  // the chip's power-on default
}

float countsToMv(int16_t counts, Pga pga) {
  return static_cast<float>(counts) * fullScaleMv(pga) / 32768.0f;
}

uint32_t conversionUs(Rate rate) {
  static constexpr uint32_t kSps[] = {8, 16, 32, 64, 128, 250, 475, 860};
  const uint8_t i = static_cast<uint8_t>(rate);
  const uint32_t sps = kSps[i < 8 ? i : 0];
  return (1000000u + sps - 1u) / sps * 11u / 10u;
}

}  // namespace ads1115
