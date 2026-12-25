#include "peaks.h"

#include <cmath>

namespace dash {
namespace {

bool okValue(const Reading& r) {
  return r.state == p914::SignalState::kOk && !std::isnan(r.value);
}

}  // namespace

void Peaks::track(Peak p, float v, bool higher_is_peak) {
  const int i = static_cast<int>(p);
  if (!has_[i] || (higher_is_peak ? v > val_[i] : v < val_[i])) {
    val_[i] = v;
    has_[i] = true;
  }
}

void Peaks::update(const DashStore& store, int64_t now_us) {
  const Reading rpm = store.read(Sig::kRpm, now_us);
  // Node A sends an RPM over its plausible limit as a fault and keeps the value.
  const bool rpm_usable =
      (okValue(rpm) || rpm.state == p914::SignalState::kFault) && rpm.value > 0.0f;
  if (rpm_usable) track(Peak::kMaxRpm, rpm.value, true);

  const Reading cht1 = store.read(Sig::kCht1, now_us);
  if (okValue(cht1)) track(Peak::kMaxCht1, cht1.value, true);
  const Reading cht2 = store.read(Sig::kCht2, now_us);
  if (okValue(cht2)) track(Peak::kMaxCht2, cht2.value, true);
  const Reading egt = store.read(Sig::kEgt1, now_us);
  if (okValue(egt)) track(Peak::kMaxEgt, egt.value, true);
  const Reading egt2 = store.read(Sig::kEgt2, now_us);
  if (okValue(egt2)) track(Peak::kMaxEgt2, egt2.value, true);
  const Reading oil_temp = store.read(Sig::kOilTemp, now_us);
  if (okValue(oil_temp)) track(Peak::kMaxOilTemp, oil_temp.value, true);

  const Reading oil = store.read(Sig::kOil, now_us);
  if (okValue(oil)) track(Peak::kMaxOil, oil.value, true);

  const p914::GpsStatus& gs = store.gpsStatus();
  if (store.gpsStatusFresh(now_us) && gs.fix_type != p914::kNaU8 && gs.fix_type >= 2 &&
      gs.speed_kph_x10 != p914::kNaU16) {
    track(Peak::kMaxSpeed, gs.speed_kph_x10 / 10.0f, true);
  }
  if (okValue(oil) && rpm_usable && rpm.value > cfg_.min_oil_rpm) {
    track(Peak::kMinOil, oil.value, false);
  }
}

void Peaks::reset() {
  for (int i = 0; i < kN; ++i) {
    has_[i] = false;
    val_[i] = 0.0f;
  }
}

bool Peaks::has(Peak p) const {
  const int i = static_cast<int>(p);
  return i >= 0 && i < kN && has_[i];
}

float Peaks::value(Peak p) const { return has(p) ? val_[static_cast<int>(p)] : 0.0f; }

}  // namespace dash
