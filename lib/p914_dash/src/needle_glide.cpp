#include "needle_glide.h"

#include <cmath>

namespace dash {

float NeedleGlide::update(bool live, float target, int64_t now_us) {
  const float dt_ms = static_cast<float>(now_us - last_us_) / 1000.0f;
  last_us_ = now_us;
  if (!live) {
    live_ = false;
    position_ = 0.0f;
    return position_;
  }
  if (!live_ || !(time_constant_ms_ > 0.0f)) {
    live_ = true;
    position_ = target;
    return position_;
  }
  if (dt_ms > 0.0f) {
    position_ += (target - position_) * (1.0f - std::exp(-dt_ms / time_constant_ms_));
  }
  // Settle exactly on the reading instead of creeping towards it for ever.
  if (std::fabs(target - position_) < 0.0003f) position_ = target;
  return position_;
}

}  // namespace dash
