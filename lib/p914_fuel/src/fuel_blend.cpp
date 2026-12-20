#include "fuel_blend.h"

#include <stdio.h>

namespace fuel {

size_t formatBlend(const Blend& b, char* out, size_t cap) {
  if (out == nullptr || cap == 0) return 0;
  int n;
  if (!valid(b)) {
    n = snprintf(out, cap, "invalid");
  } else if (b.fuel1_pct == 100) {
    n = snprintf(out, cap, "100%% %u", static_cast<unsigned>(b.fuel1_octane));
  } else if (b.fuel1_pct == 0) {
    n = snprintf(out, cap, "100%% %u", static_cast<unsigned>(b.fuel2_octane));
  } else {
    // Largest share first: "75% 93 + 25% 110".
    const bool first1 = b.fuel1_pct >= fuel2Pct(b);
    n = snprintf(out, cap, "%u%% %u + %u%% %u",
                 static_cast<unsigned>(first1 ? b.fuel1_pct : fuel2Pct(b)),
                 static_cast<unsigned>(first1 ? b.fuel1_octane : b.fuel2_octane),
                 static_cast<unsigned>(first1 ? fuel2Pct(b) : b.fuel1_pct),
                 static_cast<unsigned>(first1 ? b.fuel2_octane : b.fuel1_octane));
  }
  return n < 0 ? 0 : (static_cast<size_t>(n) < cap ? static_cast<size_t>(n) : cap - 1);
}

p914::Fuel toFrame(const Blend& b, bool set, uint8_t seq) {
  p914::Fuel f;
  f.seq = seq;
  if (set && valid(b)) {
    f.fuel1_pct = b.fuel1_pct;
    f.fuel1_octane = b.fuel1_octane;
    f.fuel2_octane = b.fuel2_octane;
    f.est_octane_x10 = estimateOctaneX10(b);
    f.state = p914::SignalState::kOk;
  }
  return f;
}

}  // namespace fuel
