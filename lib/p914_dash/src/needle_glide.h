// needle_glide.h - Smooths the RPM needle between readings.
//
// Node A sends RPM 50 times a second and, at low speed, a new pulse arrives
// even less often. The dial is drawn on its own beat, so the raw readings make
// the needle step. The glide moves it towards the newest reading by a share of
// the remaining distance that depends on the time passed, so the motion looks
// the same at any frame rate. For drawing only: alerts, peaks and the shift
// light use the raw reading.
#pragma once

#include <stdint.h>

namespace dash {

class NeedleGlide {
 public:
  // `time_constant_ms`: after this long the needle has covered 63 % of a jump.
  // 0 follows the reading at once.
  explicit NeedleGlide(float time_constant_ms) : time_constant_ms_(time_constant_ms) {}

  // `live` false (no reading) parks the needle at 0. The first live reading
  // after that is taken over at once, without a glide up from 0.
  float update(bool live, float target, int64_t now_us);

  float position() const { return position_; }

 private:
  float time_constant_ms_;
  float position_ = 0.0f;
  int64_t last_us_ = 0;
  bool live_ = false;
};

}  // namespace dash
