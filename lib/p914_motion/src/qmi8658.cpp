#include "qmi8658.h"

namespace qmi8658 {

using p914::MotionAxes;
using p914::SignalState;

namespace {

int16_t scale(int16_t raw, int32_t num, int32_t den) {
  const int32_t scaled = static_cast<int32_t>(raw) * num;
  const int32_t half = scaled >= 0 ? den / 2 : -den / 2;
  return static_cast<int16_t>((scaled + half) / den);
}

MotionAxes axes(const uint8_t* data, int16_t (*convert)(int16_t)) {
  const int16_t x = p914::getI16(&data[0]);
  const int16_t y = p914::getI16(&data[2]);
  const int16_t z = p914::getI16(&data[4]);
  MotionAxes out;
  out.x = convert(x);
  out.y = convert(y);
  out.z = convert(z);
  out.state = clipped(x) || clipped(y) || clipped(z) ? SignalState::kFault : SignalState::kOk;
  return out;
}

}  // namespace

int16_t accelMg(int16_t raw) { return scale(raw, 1000, 4096); }
int16_t gyroDpsX10(int16_t raw) { return scale(raw, 10, 64); }

MotionAxes Tracker::notAvailable(SignalState state) {
  MotionAxes out;
  out.state = state;
  return out;
}

void Tracker::onReading(const uint8_t (&data)[kDataLen]) {
  missed_ = 0;
  accel_ = axes(&data[0], accelMg);
  gyro_ = axes(&data[6], gyroDpsX10);
}

void Tracker::onMissedReading() {
  if (missed_ < bad_to_fault_) ++missed_;
  accel_ = notAvailable(lost() ? SignalState::kFault : SignalState::kStale);
  gyro_ = accel_;
}

}  // namespace qmi8658
