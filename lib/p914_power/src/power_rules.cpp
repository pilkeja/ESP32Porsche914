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

bool Hold::holdOn() const {
  return state_ == State::kKeyOn || state_ == State::kClosingLog || state_ == State::kOtaConfirm ||
         state_ == State::kGarage;
}

void Hold::enter(State s, uint32_t now_ms) {
  state_ = s;
  since_ms_ = now_ms;
}

void Hold::release(Release why, uint32_t now_ms) {
  release_ = why;
  enter(State::kReleased, now_ms);
}

void Hold::afterKeyOff(const Inputs& in, Release otherwise) {
  if (in.ota_pending) {
    enter(State::kOtaConfirm, in.now_ms);
  } else if (in.session_wanted && !garage_used_) {
    enter(State::kGarage, in.now_ms);
  } else {
    release(otherwise, in.now_ms);
  }
}

bool Hold::update(const Inputs& in) {
  const State before = state_;
  const uint32_t in_state = in.now_ms - since_ms_;

  if (in.key_on) {
    if (state_ != State::kKeyOn) {
      garage_used_ = false;
      enter(State::kKeyOn, in.now_ms);
    }
    return state_ != before;
  }

  switch (state_) {
    case State::kStarting:
    case State::kKeyOn:
      ++key_offs_;
      enter(State::kClosingLog, in.now_ms);
      break;
    case State::kClosingLog:
      if (in.log_closed) {
        afterKeyOff(in, Release::kLogClosed);
      } else if (in_state >= limits_.log_close_ms) {
        afterKeyOff(in, Release::kLogCloseTimeout);
      }
      break;
    case State::kOtaConfirm:
      if (!in.ota_pending) {
        afterKeyOff(in, Release::kOtaDone);
      } else if (in_state >= limits_.ota_hold_ms) {
        release(Release::kOtaTimeout, in.now_ms);
      }
      break;
    case State::kGarage:
      if (in_state >= limits_.garage_max_ms) {
        garage_used_ = true;
        release(Release::kGarageMaxTime, in.now_ms);
      } else if (!in.session_wanted) {
        afterKeyOff(in, Release::kGarageEnded);
      }
      break;
    case State::kReleased:
      // In the car the nodes are off by now. On the bench they keep running,
      // so a garage session (or a pending update) can still take the hold.
      if (in.ota_pending || (in.session_wanted && !garage_used_)) {
        afterKeyOff(in, release_);
      }
      break;
  }
  return state_ != before;
}

const char* stateName(State s) {
  switch (s) {
    case State::kStarting: return "starting";
    case State::kKeyOn: return "key on";
    case State::kClosingLog: return "key off, closing the log";
    case State::kOtaConfirm: return "key off, new firmware confirming";
    case State::kGarage: return "key off, garage Wi-Fi";
    case State::kReleased: return "released";
  }
  return "?";
}

const char* releaseName(Release r) {
  switch (r) {
    case Release::kNone: return "none";
    case Release::kLogClosed: return "log closed";
    case Release::kLogCloseTimeout: return "log did not close in time";
    case Release::kOtaDone: return "new firmware confirmed";
    case Release::kOtaTimeout: return "new firmware took too long to confirm";
    case Release::kGarageEnded: return "garage session ended";
    case Release::kGarageMaxTime: return "garage hold reached its maximum";
  }
  return "?";
}

}  // namespace power
