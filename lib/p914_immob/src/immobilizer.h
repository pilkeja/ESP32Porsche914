// immobilizer.h - Node C immobilizer: the mode state machine and the one
// rule that decides when the kill relay may energize (docs/node_c.md,
// "How the immobilizer works").
//
// The relay energizes only when ALL of these are true:
//   1. the mode is Immobilized (Block pending becomes Immobilized when 3 holds),
//   2. the key has just gone from off to on (a fresh key-on: the engine
//      cannot be running), judged from the local ignition input only,
//   3. the car is stationary: the key has been off for at least 2 minutes, or
//      the engine has had no chance to run since the last block (the relay
//      held the circuit open every time the key was on since), or a block that
//      was saved before a restart is waiting for its first key-on.
// Node C sleeps only with the key off, so a key that is on when it wakes was
// turned on during the sleep: that is a fresh key-on too.
// It then holds while the key stays on and drops when the key goes off. It
// never energizes while the key was already on (a running engine is never
// cut), never in Disarmed or Fault. No GPS and nothing from CAN is an input.
//
// No Arduino or ESP-IDF headers: built and unit tested on the native
// platform. The Node C driver reads the pins, calls update()
// every 10 ms and drives the relay from the result.
#pragma once

#include <stdint.h>

namespace immob {

// Saved in NVS and sent in 0x310 (same numbers as p914::ImmobilizerMode).
enum class Mode : uint8_t {
  kDisarmed = 0,      // security off; KILL refused; relay never energizes
  kArmed = 1,         // a confirmed KILL can block the car
  kImmobilized = 2,   // restart blocked at every fresh key-on
  kBlockPending = 4,  // KILL accepted while running or moving; waits for a safe moment
};
const char* modeName(Mode m);
// A byte from NVS: a known mode, otherwise Disarmed.
Mode modeFromByte(uint8_t b);

// How Node C came up. The driver says kFromSleep only for a wake from deep
// sleep; anything else (power-up, crash, USB) is a restart.
enum class Boot : uint8_t { kRestart, kFromSleep };

struct Config {
  uint32_t key_debounce_ms = 20;         // ignition input must be steady this long
  uint32_t boot_key_off_ms = 500;        // steady key-off reading after a restart
  uint32_t key_off_min_ms = 120000;      // rule 3: key off at least 2 min
  bool feedback_fitted = true;           // relay feedback input wired
  uint32_t feedback_settle_ms = 300;     // ignore feedback after key or relay changes
  uint32_t feedback_fault_ms = 500;      // disagreement this long = fault
  uint32_t key_on_alert_gap_ms = 600000; // "key on while armed" at most every 10 min
};

struct Inputs {
  uint32_t now_ms = 0;
  bool key_on = false;         // ignition sense, raw (debounced here)
  bool feedback_live = false;  // relay load side has voltage
};

// Things the firmware reports (console now, SMS alerts in step 4).
namespace event {
constexpr uint16_t kModeChanged = 1u << 0;     // save the mode to NVS
constexpr uint16_t kKeyOnWhileArmed = 1u << 1; // rate-limited
constexpr uint16_t kRestartBlocked = 1u << 2;  // relay energized at a fresh key-on
constexpr uint16_t kBlockWaiting = 1u << 3;    // fresh key-on, block pending, not safe yet
constexpr uint16_t kKeyOnTooSoon = 1u << 4;    // Immobilized, but the key was off under 2 min
constexpr uint16_t kFault = 1u << 5;           // relay feedback disagrees: relay held off
}  // namespace event

enum class Fault : uint8_t {
  kNone,
  kRelayNotCutting,  // relay on, but the circuit is still live (welded contact, coil wire)
  kCircuitDead,      // key on, relay off, but no voltage (fuse, wiring, feedback opto)
  kLiveWithKeyOff,   // voltage with the key off (ignition sense or feedback wiring)
};
const char* faultName(Fault f);

enum class Command : uint8_t { kArm, kDisarm, kKill, kRelease, kClearFault };
const char* commandName(Command c);

enum class Result : uint8_t {
  kDone,            // mode changed (see mode())
  kAlready,         // nothing to change
  kRefused,         // KILL while disarmed
  kPending,         // KILL accepted: block pending
  kImmobilized,     // KILL accepted: restart blocked from the next key-on
  kFaultNotBlocked, // KILL saved, but a fault holds the relay off: nothing is blocked
};
const char* resultName(Result r);

struct Output {
  bool relay_on = false;
  uint16_t events = 0;
};

class Immobilizer {
 public:
  explicit Immobilizer(const Config& cfg = Config()) : cfg_(cfg) {}

  // At boot: the saved mode and the ignition input now.
  // After a restart the key state is taken as known only once the input has
  // been steady for the debounce time; a key that is on then is never a fresh
  // key-on (Node C may have restarted while the engine runs). If it is off, a
  // saved block applies from the next key-on.
  // After a sleep the key is known to have been off until now.
  void begin(Mode saved, bool key_on_now, uint32_t now_ms, Boot boot = Boot::kRestart);

  Output update(const Inputs& in);
  Result command(Command c, uint32_t now_ms);

  Mode mode() const { return mode_; }
  Fault fault() const { return fault_; }
  bool keyOn() const { return key_on_; }
  bool relayOn() const { return relay_on_; }
  bool safeToBlock(uint32_t now_ms) const;      // rule 3 above, for a key-off car
  // The key is off and has been for at least key_off_min_ms (or all through a sleep).
  bool keyRested(uint32_t now_ms) const;
  // Milliseconds the key has been off (since boot if it was off then), 0 with it on.
  uint32_t keyOffMs(uint32_t now_ms) const;
  // 0x310 immobilizer_state mode bits: Fault (3) overrides the mode.
  uint8_t canMode() const;
  uint32_t restartsBlocked() const { return restarts_blocked_; }

 private:
  void setMode(Mode m, uint16_t& events);
  void onKeyOn(uint32_t now_ms, uint16_t& events);
  void onKeyOff(uint32_t now_ms);
  void checkFeedback(const Inputs& in, uint16_t& events);

  Config cfg_;
  Mode mode_ = Mode::kDisarmed;
  Fault fault_ = Fault::kNone;
  uint16_t pending_events_ = 0;  // from command(), reported by the next update()

  // Ignition (debounced)
  bool key_known_ = false;  // steady reading seen since boot
  bool key_on_ = false;
  bool key_raw_ = false;
  uint32_t key_raw_since_ms_ = 0;
  bool key_off_known_ = false;  // key_off_since_ms_ valid
  uint32_t key_off_since_ms_ = 0;
  bool rested_ = false;  // off long enough; latched, so the clock may wrap
  bool saved_block_ = false;  // a block from before the restart, waiting for its first key-on
  bool held_ = false;    // the engine cannot have run since the last block

  // Relay
  bool block_this_cycle_ = false;
  bool relay_on_ = false;
  uint32_t outputs_changed_ms_ = 0;
  bool mismatch_ = false;
  uint32_t mismatch_since_ms_ = 0;

  bool alerted_ = false;
  uint32_t last_alert_ms_ = 0;
  uint32_t restarts_blocked_ = 0;
};

// ---------------------------------------------------------------------------
// Hidden release button tap code (docs/node_c.md, choice C10). Each digit
// (1-9) is a group of taps; a pause ends the digit. After `digits` digits
// the code is complete. A digit of more than 9 taps makes the entry wrong.
// ---------------------------------------------------------------------------
struct TapConfig {
  uint32_t debounce_ms = 30;
  uint32_t digit_gap_ms = 1000;  // pause that ends a digit
  uint32_t abort_ms = 6000;      // pause that throws away an unfinished entry
  uint8_t digits = 4;
};

enum class TapEvent : uint8_t { kNone, kTap, kDigit, kComplete, kAborted };

class TapCode {
 public:
  static constexpr uint8_t kMaxDigits = 8;
  explicit TapCode(const TapConfig& cfg = TapConfig()) : cfg_(cfg) {}

  // `pressed` is the raw button. Disabled (key off): input is ignored and any
  // unfinished entry is dropped.
  TapEvent update(bool pressed, bool enabled, uint32_t now_ms);

  // After kComplete: the code as text ("1234"), or '0' for a digit of more
  // than 9 taps (never a valid code). Cleared by clear().
  const char* code() const { return code_; }
  uint8_t length() const { return len_; }
  void clear();

 private:
  void reset();
  TapConfig cfg_;
  bool stable_ = false;
  bool raw_ = false;
  uint32_t raw_since_ms_ = 0;
  uint8_t taps_ = 0;
  uint32_t last_release_ms_ = 0;
  bool in_entry_ = false;
  char code_[kMaxDigits + 1] = {};
  uint8_t len_ = 0;
};

// A tap code as typed on the console: exactly `digits` characters 1-9.
bool validTapCode(const char* s, uint8_t digits);

}  // namespace immob
