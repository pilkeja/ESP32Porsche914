// power_rules.h - Key-off rules for the latched telemetry supply
// (docs/wifi_service.md "Power during a session", build step 3).
//
// Nodes A, B and E run from a latched supply: the key switches it on, and
// Node A can hold it on after key-off through a "hold" output. These rules
// decide when Node A holds it:
//
//   key on            hold on (so key-off never drops the rail before Node A
//                     has decided), the SD logger records.
//   key off           the logger closes its file; hold stays on until it has
//                     (or a few seconds at most), then:
//     update pending  hold until the new firmware has confirmed itself
//                     (it must run a minute before it is kept), at most a
//                     few minutes;
//     garage Wi-Fi    hold while a garage session is requested or open, at
//                     most a little over the session's own 60-minute cap,
//                     once per key-off;
//     otherwise       release: the supply switches the nodes off.
//
// A hardware timer on the supply board also drops the hold about 75 minutes
// after key-off whatever the firmware does, so a crashed node can never
// flatten the battery. On the bench nothing switches off, so after a release
// the node simply carries on with the logger stopped until the key is on
// again.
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
  kStarting = 0,   // before the first update
  kKeyOn,          // key on: hold on, logger recording
  kClosingLog,     // key off: waiting for the logger to close its file
  kOtaConfirm,     // key off: a new firmware is confirming itself
  kGarage,         // key off: garage Wi-Fi session requested or open
  kReleased,       // key off: hold off (in the car the nodes are now off)
};

// Why the hold was last released (console).
enum class Release : uint8_t {
  kNone = 0,
  kLogClosed,        // normal key-off: log closed, nothing else needed power
  kLogCloseTimeout,  // the logger did not confirm in time; released anyway
  kOtaDone,          // the new firmware confirmed (or gave up)
  kOtaTimeout,       // confirming took too long
  kGarageEnded,      // the garage session ended
  kGarageMaxTime,    // held for the garage maximum; no more holding until key on
};

struct Limits {
  uint32_t log_close_ms = 5000;                 // wait for the logger at most this long
  uint32_t ota_hold_ms = 150000;                // a new firmware confirms within this
  uint32_t garage_max_ms = 62u * 60u * 1000u;   // above the 60-minute session cap
};

struct Inputs {
  uint32_t now_ms = 0;
  bool key_on = false;          // debounced ignition sense
  bool log_closed = false;      // the logger has no file open
  bool ota_pending = false;     // running firmware not confirmed yet
  bool session_wanted = false;  // garage session requested (waiting) or open
};

class Hold {
 public:
  explicit Hold(const Limits& limits = Limits()) : limits_(limits) {}

  // Call often (every 50 ms). Returns true when the state changed.
  bool update(const Inputs& in);

  State state() const { return state_; }
  Release lastRelease() const { return release_; }
  // Drive the supply's hold output.
  bool holdOn() const;
  // The SD logger should be recording (only with the key on).
  bool recording() const { return state_ == State::kKeyOn; }
  // Milliseconds spent in the current state.
  uint32_t inStateMs(uint32_t now_ms) const { return now_ms - since_ms_; }
  // Key-off cycles seen since boot.
  uint32_t keyOffs() const { return key_offs_; }

 private:
  void enter(State s, uint32_t now_ms);
  void release(Release why, uint32_t now_ms);
  // After the log is closed or an update confirmed: the next holder, if any.
  void afterKeyOff(const Inputs& in, Release otherwise);

  Limits limits_;
  State state_ = State::kStarting;
  Release release_ = Release::kNone;
  uint32_t since_ms_ = 0;
  uint32_t key_offs_ = 0;
  bool garage_used_ = false;  // the garage hold ran out this key-off
};

const char* stateName(State s);
const char* releaseName(Release r);

}  // namespace power
