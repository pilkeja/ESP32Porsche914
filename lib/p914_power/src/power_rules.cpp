// power_rules.cpp - see power_rules.h.
#include "power_rules.h"

namespace power {

bool Debounce::update(bool raw) {
  if (!started_) {
    started_ = true;
    value_ = raw;
    count_ = 0;
    return value_;
  }
  if (raw == value_) {
    count_ = 0;
  } else if (++count_ >= samples_) {
    value_ = raw;
    count_ = 0;
  }
  return value_;
}

void KeyOff::enter(State s, uint32_t now_ms) {
  state_ = s;
  since_ms_ = now_ms;
}

bool KeyOff::update(uint32_t now_ms, bool key_on, bool log_closed) {
  const State before = state_;
  if (key_on) {
    if (state_ != State::kKeyOn) enter(State::kKeyOn, now_ms);
    return state_ != before;
  }
  switch (state_) {
    case State::kStarting:
    case State::kKeyOn:
      ++key_offs_;
      timed_out_ = false;
      enter(State::kClosingLog, now_ms);
      break;
    case State::kClosingLog:
      if (log_closed) {
        enter(State::kKeyOff, now_ms);
      } else if (now_ms - since_ms_ >= log_close_ms_) {
        timed_out_ = true;
        enter(State::kKeyOff, now_ms);
      }
      break;
    case State::kKeyOff:
      break;
  }
  return state_ != before;
}

const char* stateName(State s) {
  switch (s) {
    case State::kStarting: return "starting";
    case State::kKeyOn: return "logger recording";
    case State::kClosingLog: return "closing the log";
    case State::kKeyOff: return "logger stopped";
  }
  return "?";
}

}  // namespace power
