// check_tools.h - Small helpers the board checks are written with, for each
// node's own board_checks.cpp and for shared_checks.cpp. Code outside the
// checks has no use for them.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <selftest.h>

namespace board_checks {

void feedWatchdog();
// Wait for a pin to follow a changed drive or pull.
void settle();

// Record the outcome and print "  [PASS] name          detail".
void emit(selftest::Report& r, uint16_t check, selftest::Outcome o, const char* fmt, ...);

// In the Wokwi builds some hardware blocks are only partly modelled: a
// failure there is reported as a warning, never as a board fault.
selftest::Outcome simTolerant(selftest::Outcome o);

// Average of cfg::kAdcSamples readings, in mV at the pin.
float averageMv(uint8_t pin);

// Append "GPIOn" style items to a fixed buffer, "..." once it is full.
class ItemList {
 public:
  void add(const char* fmt, ...);
  const char* str() const { return buf_; }
  size_t count() const { return count_; }

 private:
  char buf_[96] = {};
  size_t count_ = 0;
  bool full_ = false;
};

// The last line of the check run at every boot.
void printVerdict(const selftest::Report& r, int64_t started_us);

}  // namespace board_checks
