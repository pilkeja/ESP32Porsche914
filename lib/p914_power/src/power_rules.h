// power_rules.h - Ignition sense debounce and key-off rules for Node A
// (docs/wifi_service.md "As built (step 3)").
//
//   key on    the SD logger records.
//   key off   the logger closes its file, a few seconds at most.
//
// Nothing here switches power: the nodes run from James's latched relay
// (docs/supply_board.md) and stay on until he releases it.
//
// No Arduino or ESP-IDF headers: built and unit tested on the native
// platform.
#pragma once

#include <stdint.h>

namespace power {

// A digital input that changes only after `samples` equal readings in a row
// (the ignition sense line in the car picks up ignition noise).
class Debounce {
 public:
  explicit Debounce(uint8_t samples) : samples_(samples == 0 ? 1 : samples) {}
  // Feed one reading; returns the debounced value. The first reading is
  // taken as it is.
  bool update(bool raw);
  bool value() const { return value_; }
  bool started() const { return started_; }

 private:
  uint8_t samples_;
  uint8_t count_ = 0;
  bool value_ = false;
  bool started_ = false;
};

enum class State : uint8_t {
  kStarting = 0,  // before the first update
  kKeyOn,         // logger recording
  kClosingLog,    // key off: waiting for the logger to close its file
  kKeyOff,        // key off, log closed (or given up on)
};

class KeyOff {
 public:
  // Wait for the logger at most log_close_ms.
  explicit KeyOff(uint32_t log_close_ms) : log_close_ms_(log_close_ms) {}

  // Call often (every 50 ms). Returns true when the state changed.
  bool update(uint32_t now_ms, bool key_on, bool log_closed);

  State state() const { return state_; }
  // The SD logger should be recording (only with the key on).
  bool recording() const { return state_ == State::kKeyOn; }
  // The logger did not confirm in time at the last key-off.
  bool logCloseTimedOut() const { return timed_out_; }
  // Milliseconds spent in the current state.
  uint32_t inStateMs(uint32_t now_ms) const { return now_ms - since_ms_; }
  // Key-off cycles seen since boot.
  uint32_t keyOffs() const { return key_offs_; }

 private:
  void enter(State s, uint32_t now_ms);

  uint32_t log_close_ms_;
  State state_ = State::kStarting;
  uint32_t since_ms_ = 0;
  uint32_t key_offs_ = 0;
  bool timed_out_ = false;
};

const char* stateName(State s);

}  // namespace power
