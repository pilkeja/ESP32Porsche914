// periodic.h - Keep an average rate for work that is polled from a loop with
// its own rhythm, such as the panel's vsync. No Arduino or IDF headers.
#pragma once

#include <stdint.h>

namespace dash {

// True when the work is due. The next deadline counts from the previous one,
// not from `now_us`, so being late once does not slow the average rate. After
// a long pass the missed slots are skipped, not run in a burst.
class Periodic {
 public:
  explicit constexpr Periodic(uint32_t period_ms)
      : period_us_(static_cast<int64_t>(period_ms) * 1000) {}

  bool due(int64_t now_us) {
    if (!started_) {
      started_ = true;
      next_us_ = now_us + period_us_;
      return true;
    }
    if (now_us < next_us_) return false;
    next_us_ += ((now_us - next_us_) / period_us_ + 1) * period_us_;
    return true;
  }

 private:
  int64_t period_us_;
  int64_t next_us_ = 0;
  bool started_ = false;
};

}  // namespace dash
