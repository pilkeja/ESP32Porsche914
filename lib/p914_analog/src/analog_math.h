// analog_math.h - Pure maths for the 0-5 V analog senders on Node A: divider,
// ratiometric correction, sender curve, calibration, fault detection and
// filtering.
//
// One generic channel model covers oil and fuel pressure, MAP, TPS, the
// wideband AFR output, battery voltage and the 5 V sensor supply monitor.
// Each channel differs only in its ChannelConfig (src/node_a/config.h) and its
// Calibration (NVS settings).
//
// Pure C++17: no Arduino or ESP-IDF headers, so it is unit tested on native.
#pragma once

#include <stdint.h>

#include <p914_can.h>

namespace analog {

// Ratiometric sender curves are specified for this supply.
constexpr float kNominalSupplyMv = 5000.0f;

// Straight line through two points: sender millivolts -> physical value.
struct Curve {
  float mv_lo;
  float mv_hi;
  float value_lo;
  float value_hi;
};

struct ChannelConfig {
  float divider_ratio;   // sender mV = pin mV x ratio
  Curve curve;           // sender mV -> value, before calibration
  bool ratiometric;      // output scales with the 5 V sensor supply
  float open_below_mv;   // sender mV below this = open circuit (0 = off)
  float short_above_mv;  // sender mV above this = short to supply (0 = off)
  float valid_min;       // calibrated value outside [min, max] = out of range
  float valid_max;
  float clamp_min;       // a valid value is clamped into [min, max]
  float clamp_max;
  float ema_alpha;       // weight of the newest reading, (0, 1]
  bool low_is_warmup;    // below open_below_mv during warm-up = not ready, no fault
};

// Per-channel correction, kept in NVS: value = curve(mV) x scale + offset.
struct Calibration {
  float offset = 0.0f;
  float scale = 1.0f;
};

constexpr float kCalScaleMin = 0.5f;
constexpr float kCalScaleMax = 2.0f;
constexpr float kCalOffsetSpanFraction = 0.25f;  // |offset| <= 25 % of the curve span

// Span of the curve in value units (always positive).
float curveSpan(const Curve& c);

// True if `cal` is finite, scale within [kCalScaleMin, kCalScaleMax] and the
// offset within kCalOffsetSpanFraction of the curve span.
bool calibrationValid(const Calibration& cal, const ChannelConfig& cfg);

// Sender voltage from the pin voltage.
float senderMv(float pin_mv, float divider_ratio);

// Sender voltage as it would read on a 5.000 V supply. A supply reading that
// is not a positive finite number leaves the voltage unchanged (nominal).
float ratiometricMv(float sender_mv, float supply_mv);

// Value on the curve (extrapolated beyond its points). A curve with equal
// voltage points returns value_lo.
float curveValue(float mv, const Curve& c);

struct Result {
  float value = 0.0f;    // filtered value for OK, raw value for a fault
  float sender_mv = 0.0f;  // after ratiometric correction
  p914::SignalState state = p914::SignalState::kStale;
  uint8_t faults = p914::fault::kNone;
};

// One channel's running state (the filter). Not thread-safe; one per channel.
class Processor {
 public:
  explicit Processor(const ChannelConfig& cfg) : cfg_(cfg) {}

  // `pin_mv`: averaged pin voltage. `supply_mv`: measured 5 V sensor supply,
  // or 0 if unknown (nominal is assumed). `warming_up`: the sender may still
  // hold its output low (wideband controller heating its probe).
  Result update(float pin_mv, float supply_mv, const Calibration& cal, bool warming_up);

  // Forget the filter (after a fault, or when the channel is switched off).
  void reset() { have_value_ = false; }

 private:
  ChannelConfig cfg_;
  float filtered_ = 0.0f;
  bool have_value_ = false;
};

}  // namespace analog
