#include "immobilizer.h"

#include <string.h>

namespace immob {

namespace {
// Wrap-safe "at least `ms` since `since`".
bool elapsed(uint32_t now, uint32_t since, uint32_t ms) {
  return static_cast<uint32_t>(now - since) >= ms;
}
}  // namespace

const char* modeName(Mode m) {
  switch (m) {
    case Mode::kDisarmed: return "DISARMED";
    case Mode::kArmed: return "ARMED";
    case Mode::kImmobilized: return "IMMOBILIZED";
    case Mode::kBlockPending: return "BLOCK PENDING";
  }
  return "?";
}

Mode modeFromByte(uint8_t b) {
  switch (b) {
    case static_cast<uint8_t>(Mode::kArmed): return Mode::kArmed;
    case static_cast<uint8_t>(Mode::kImmobilized): return Mode::kImmobilized;
    case static_cast<uint8_t>(Mode::kBlockPending): return Mode::kBlockPending;
    default: return Mode::kDisarmed;
  }
}

const char* faultName(Fault f) {
  switch (f) {
    case Fault::kNone: return "none";
    case Fault::kRelayNotCutting: return "relay on but circuit still live";
    case Fault::kCircuitDead: return "key on but circuit dead";
    case Fault::kLiveWithKeyOff: return "circuit live with key off";
  }
  return "?";
}

const char* commandName(Command c) {
  switch (c) {
    case Command::kArm: return "ARM";
    case Command::kDisarm: return "DISARM";
    case Command::kKill: return "KILL";
    case Command::kRelease: return "RELEASE";
    case Command::kClearFault: return "CLEAR";
  }
  return "?";
}

const char* resultName(Result r) {
  switch (r) {
    case Result::kDone: return "done";
    case Result::kAlready: return "nothing to change";
    case Result::kRefused: return "refused (disarmed)";
    case Result::kPending: return "block pending: will block the next restart once the key is "
                                  "off for 2 minutes";
    case Result::kImmobilized: return "immobilized: the next restart is blocked";
    case Result::kFaultNotBlocked: return "FAULT: the car is NOT blocked. KILL is saved and "
                                          "works only after the fault is fixed and cleared";
  }
  return "?";
}

void Immobilizer::begin(Mode saved, bool key_on_now, uint32_t now_ms, Boot boot) {
  mode_ = saved;
  fault_ = Fault::kNone;
  pending_events_ = 0;
  key_known_ = false;
  key_on_ = key_on_now;  // treated as on until a steady off is seen, if on now
  key_raw_ = key_on_now;
  key_raw_since_ms_ = now_ms;
  key_off_known_ = false;
  key_off_since_ms_ = now_ms;  // how long it was off before boot is unknown
  block_this_cycle_ = false;
  relay_on_ = false;
  outputs_changed_ms_ = now_ms;
  mismatch_ = false;
  rested_ = false;
  held_ = false;
  saved_block_ = saved == Mode::kImmobilized || saved == Mode::kBlockPending;
  alerted_ = false;
  if (boot == Boot::kFromSleep) {
    // Off all through the sleep; if it is on now, update() sees it go on.
    key_known_ = true;
    key_on_ = false;
    key_off_known_ = true;
    rested_ = true;
  }
}

void Immobilizer::setMode(Mode m, uint16_t& events) {
  if (m == mode_) return;
  mode_ = m;
  events |= event::kModeChanged;
  if (m != Mode::kImmobilized) block_this_cycle_ = false;  // release takes effect at once
  if (m != Mode::kImmobilized && m != Mode::kBlockPending) saved_block_ = false;
}

uint32_t Immobilizer::keyOffMs(uint32_t now_ms) const {
  if (key_on_ || !key_off_known_) return 0;
  return static_cast<uint32_t>(now_ms - key_off_since_ms_);
}

bool Immobilizer::safeToBlock(uint32_t now_ms) const {
  if (key_on_) return false;
  if (held_) return true;
  if (saved_block_ && !key_on_ && key_off_known_ &&
      elapsed(now_ms, key_off_since_ms_, cfg_.boot_key_off_ms)) {
    return true;
  }
  return keyRested(now_ms);
}

bool Immobilizer::keyRested(uint32_t now_ms) const {
  if (key_on_ || !key_off_known_) return false;
  return rested_ || elapsed(now_ms, key_off_since_ms_, cfg_.key_off_min_ms);
}

void Immobilizer::onKeyOn(uint32_t now_ms, uint16_t& events) {
  // Fresh key-on: the engine cannot be running. Rule 3 is judged on the
  // state just before the key went on (key_on_ is still false here).
  block_this_cycle_ = false;
  if (fault_ != Fault::kNone) return;
  switch (mode_) {
    case Mode::kDisarmed:
      return;
    case Mode::kArmed:
      if (!alerted_ || elapsed(now_ms, last_alert_ms_, cfg_.key_on_alert_gap_ms)) {
        alerted_ = true;
        last_alert_ms_ = now_ms;
        events |= event::kKeyOnWhileArmed;
      }
      return;
    case Mode::kBlockPending:
      if (!safeToBlock(now_ms)) {
        events |= event::kBlockWaiting;
        return;
      }
      setMode(Mode::kImmobilized, events);
      break;
    case Mode::kImmobilized:
      if (!safeToBlock(now_ms)) {
        events |= event::kKeyOnTooSoon;
        return;
      }
      break;
  }
  block_this_cycle_ = true;
  ++restarts_blocked_;
  events |= event::kRestartBlocked;
}

void Immobilizer::onKeyOff(uint32_t now_ms) {
  block_this_cycle_ = false;
  key_off_known_ = true;
  key_off_since_ms_ = now_ms;
  rested_ = false;
  saved_block_ = false;
}

void Immobilizer::checkFeedback(const Inputs& in, uint16_t& events) {
  if (!cfg_.feedback_fitted || fault_ != Fault::kNone) {
    mismatch_ = false;
    return;
  }
  if (!elapsed(in.now_ms, outputs_changed_ms_, cfg_.feedback_settle_ms)) {
    mismatch_ = false;
    return;
  }
  const bool expected_live = key_on_ && !relay_on_;
  if (in.feedback_live == expected_live) {
    mismatch_ = false;
    return;
  }
  if (!mismatch_) {
    mismatch_ = true;
    mismatch_since_ms_ = in.now_ms;
  }
  if (!elapsed(in.now_ms, mismatch_since_ms_, cfg_.feedback_fault_ms)) return;
  fault_ = relay_on_ ? Fault::kRelayNotCutting
                     : (key_on_ ? Fault::kCircuitDead : Fault::kLiveWithKeyOff);
  block_this_cycle_ = false;
  mismatch_ = false;
  events |= event::kFault;
}

Output Immobilizer::update(const Inputs& in) {
  uint16_t events = pending_events_;
  pending_events_ = 0;

  if (!key_on_ && key_off_known_ && elapsed(in.now_ms, key_off_since_ms_, cfg_.key_off_min_ms)) {
    rested_ = true;
  }

  // Debounce the ignition input.
  if (in.key_on != key_raw_) {
    key_raw_ = in.key_on;
    key_raw_since_ms_ = in.now_ms;
  }
  if (!key_known_) {
    // First steady reading after boot: never an edge, whatever it is.
    if (elapsed(in.now_ms, key_raw_since_ms_, cfg_.key_debounce_ms)) {
      key_known_ = true;
      key_on_ = key_raw_;
      if (!key_on_) {
        key_off_known_ = true;
        key_off_since_ms_ = in.now_ms;
      } else {
        saved_block_ = false;  // the engine may be running: the usual rules from here
      }
    } else {
      key_on_ = key_on_ || key_raw_;  // any "on" reading before then counts as on
    }
  } else if (key_raw_ != key_on_ &&
             elapsed(in.now_ms, key_raw_since_ms_, cfg_.key_debounce_ms)) {
    if (key_raw_) {
      onKeyOn(in.now_ms, events);
    } else {
      onKeyOff(in.now_ms);
    }
    key_on_ = key_raw_;
    outputs_changed_ms_ = in.now_ms;
  }

  // Key off: a pending block becomes a real one as soon as it is safe.
  if (!key_on_ && mode_ == Mode::kBlockPending && fault_ == Fault::kNone &&
      safeToBlock(in.now_ms)) {
    setMode(Mode::kImmobilized, events);
  }

  checkFeedback(in, events);

  const bool relay = block_this_cycle_ && key_on_ && fault_ == Fault::kNone &&
                     mode_ == Mode::kImmobilized;
  if (relay != relay_on_) {
    relay_on_ = relay;
    outputs_changed_ms_ = in.now_ms;
  }
  // With the relay holding the circuit open the engine cannot run; with the
  // key on and the relay off it can.
  if (relay_on_) {
    held_ = true;
  } else if (key_on_) {
    held_ = false;
  }

  Output out;
  out.relay_on = relay_on_;
  out.events = events;
  return out;
}

Result Immobilizer::command(Command c, uint32_t now_ms) {
  uint16_t& ev = pending_events_;
  switch (c) {
    case Command::kArm:
      if (mode_ != Mode::kDisarmed) return Result::kAlready;
      setMode(Mode::kArmed, ev);
      return Result::kDone;
    case Command::kDisarm:
      if (mode_ == Mode::kDisarmed) return Result::kAlready;
      setMode(Mode::kDisarmed, ev);
      relay_on_ = false;  // also drops at the next update(); report it at once
      return Result::kDone;
    case Command::kRelease:
      if (mode_ != Mode::kImmobilized && mode_ != Mode::kBlockPending) return Result::kAlready;
      setMode(Mode::kArmed, ev);
      relay_on_ = false;
      return Result::kDone;
    case Command::kKill:
      if (mode_ == Mode::kDisarmed) return Result::kRefused;
      if (mode_ == Mode::kArmed) {
        setMode(!key_on_ && safeToBlock(now_ms) ? Mode::kImmobilized : Mode::kBlockPending, ev);
      }
      if (fault_ != Fault::kNone) return Result::kFaultNotBlocked;  // the relay is held off
      return mode_ == Mode::kImmobilized ? Result::kImmobilized : Result::kPending;
    case Command::kClearFault:
      if (fault_ == Fault::kNone) return Result::kAlready;
      // The relay stays off for the rest of this key cycle; the next fresh
      // key-on decides again.
      fault_ = Fault::kNone;
      block_this_cycle_ = false;
      mismatch_ = false;
      outputs_changed_ms_ = now_ms;
      return Result::kDone;
  }
  return Result::kAlready;
}

uint8_t Immobilizer::canMode() const {
  if (fault_ != Fault::kNone) return 3;  // p914::ImmobilizerMode::kFault
  return static_cast<uint8_t>(mode_);
}

// ---------------------------------------------------------------------------
// TapCode
// ---------------------------------------------------------------------------
void TapCode::reset() {
  taps_ = 0;
  in_entry_ = false;
  len_ = 0;
  memset(code_, 0, sizeof(code_));
}

void TapCode::clear() { reset(); }

TapEvent TapCode::update(bool pressed, bool enabled, uint32_t now_ms) {
  if (!enabled) {
    stable_ = false;
    raw_ = false;
    const bool had = in_entry_ || taps_ > 0;
    reset();
    return had ? TapEvent::kAborted : TapEvent::kNone;
  }
  if (pressed != raw_) {
    raw_ = pressed;
    raw_since_ms_ = now_ms;
  }
  if (raw_ != stable_ && elapsed(now_ms, raw_since_ms_, cfg_.debounce_ms)) {
    stable_ = raw_;
    if (stable_) {
      if (len_ >= cfg_.digits) reset();  // a new entry after a finished one
      in_entry_ = true;
      if (taps_ < 10) ++taps_;
      return TapEvent::kTap;
    }
    last_release_ms_ = now_ms;
    return TapEvent::kNone;
  }
  if (stable_ || !in_entry_) return TapEvent::kNone;

  if (taps_ > 0 && elapsed(now_ms, last_release_ms_, cfg_.digit_gap_ms)) {
    const uint8_t digits = cfg_.digits < kMaxDigits ? cfg_.digits : kMaxDigits;
    code_[len_++] = taps_ <= 9 ? static_cast<char>('0' + taps_) : '0';
    taps_ = 0;
    if (len_ >= digits) {
      in_entry_ = false;
      return TapEvent::kComplete;
    }
    return TapEvent::kDigit;
  }
  if (taps_ == 0 && elapsed(now_ms, last_release_ms_, cfg_.abort_ms)) {
    reset();
    return TapEvent::kAborted;
  }
  return TapEvent::kNone;
}

bool validTapCode(const char* s, uint8_t digits) {
  if (s == nullptr) return false;
  uint8_t n = 0;
  for (; s[n] != '\0'; ++n) {
    if (s[n] < '1' || s[n] > '9' || n >= digits) return false;
  }
  return n == digits;
}

}  // namespace immob
