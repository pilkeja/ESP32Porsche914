// peaks.h - Node B Peaks screen: the highest (or lowest) value of the key
// engine signals since the last reset (long-press 2 s on the Peaks screen).
//
// Only OK readings count, so a stale or faulted sensor never sets a peak. The
// one exception is RPM: Node A marks an over-rev (above 8500) as a fault and
// keeps the value, which counts for max RPM and as running for min oil.
// Minimum oil pressure is tracked only above min_oil_rpm, where low oil
// pressure matters (at idle it is normally low).
//
// Pure C++17, no heap, no hardware; unit tested on native.
#pragma once

#include <stdint.h>

#include "dash_store.h"

namespace dash {

enum class Peak : uint8_t {
  kMaxRpm,
  kMaxCht1,
  kMaxCht2,
  kMaxEgt,
  kMinOil,      // psi, only while RPM is above PeaksConfig::min_oil_rpm
  kMaxOilTemp,
  kMaxSpeed,    // km/h from Node C (GPS), only with a fix
  kMaxOil,      // psi, highest oil pressure
  kMaxEgt2,     // EGT cylinders 3-4
  kCount
};

struct PeaksConfig {
  float min_oil_rpm = 2000.0f;
};

class Peaks {
 public:
  explicit Peaks(const PeaksConfig& cfg = PeaksConfig{}) : cfg_(cfg) {}

  // Track the store's latest readings. Call with the UI refresh.
  void update(const DashStore& store, int64_t now_us);
  void reset();

  // True once an OK reading has been seen since the reset.
  bool has(Peak p) const;
  // The peak in the wire's metric units (rpm, deg C, psi); 0 when !has(p).
  float value(Peak p) const;

 private:
  static constexpr int kN = static_cast<int>(Peak::kCount);
  void track(Peak p, float v, bool higher_is_peak);

  PeaksConfig cfg_;
  bool has_[kN] = {};
  float val_[kN] = {};
};

}  // namespace dash
