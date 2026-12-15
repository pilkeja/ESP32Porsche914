// garage.h - Garage Wi-Fi session rules and web helpers for Node A
// (docs/wifi_service.md, build step 1: session and log download).
//
// Session: decides when Node A's Wi-Fi may be on. A session starts only when
// James asked for it, the board check passed, the passwords are set, the
// engine has been stopped for a while (Node A's own RPM input) and, with the
// key rule on (always, since the ignition sense exists), the key has been off
// for a while (Node A's own ignition sense). A
// trusted GPS speed from Node C can only refuse or end a session. Key on, an
// engine turn, movement, 15 minutes without a device or 60 minutes in total
// end it at once.
//
// No Arduino or ESP-IDF headers: built and unit tested on the native
// platform. Times are milliseconds from a free-running counter (wrap-safe).
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace garage {

enum class State : uint8_t {
  kOff = 0,      // radio off, nothing requested
  kWaiting = 1,  // requested; waiting for key off / engine stopped (radio off)
  kOn = 2,       // session open, radio on
};

// Why the session is not on, or why it last ended.
enum class Reason : uint8_t {
  kNone = 0,             // on, or never requested
  kStoppedByUser,        // `wifi off` (or the dash switch, later)
  kBoardFailed,          // boot check failed: never any radio
  kNoPasswords,          // Wi-Fi or web password not set yet
  kIgnitionNotFitted,    // the key rule needs the ignition sense input
  kRpmNotInstalled,      // no way to know the engine is stopped
  kKeyOn,                // waiting for key off, or the key went on
  kEngineTurning,        // waiting for the engine to stop, or it turned
  kMoving,               // Node C reports the car moving
  kSettling,             // key off / engine stopped, waiting out the settle time
  kRequestExpired,       // conditions not met within the request time
  kIdleTimeout,          // no device for the idle time
  kMaxTime,              // session reached its maximum length
};

struct Limits {
  uint32_t request_ms = 10u * 60u * 1000u;    // a request waits this long for key off
  uint32_t key_off_settle_ms = 5000;           // key off this long before the radio starts
  uint32_t engine_stopped_ms = 5000;           // no RPM this long before the radio starts
  uint32_t idle_ms = 15u * 60u * 1000u;        // no device this long ends the session
  uint32_t max_ms = 60u * 60u * 1000u;         // a session never runs longer
};

struct Inputs {
  uint32_t now_ms = 0;
  bool key_rule = false;         // true = the key must be off (ignition sense read); false = skipped
  bool board_ok = false;         // boot check passed
  bool credentials_set = false;  // passwords needed for the chosen network mode are set
  bool ignition_fitted = false;  // ignition sense input built and read
  bool key_on = false;           // only read when ignition_fitted
  bool rpm_installed = false;
  bool engine_turning = false;
  bool moving = false;           // trusted GPS speed >= 3 km/h, fresh (from CAN; can only block)
  uint8_t devices = 0;           // devices connected (or recently active) on the network
};

class Session {
 public:
  explicit Session(const Limits& limits = Limits()) : limits_(limits) {}

  // `wifi on`. Starts waiting (or keeps a session open). Remembered for
  // limits.request_ms if it cannot start yet.
  void request(uint32_t now_ms);
  // `wifi off`. Ends a session or a waiting request.
  void cancel();

  // Call often (every 100 ms). Returns true when the state changed.
  bool update(const Inputs& in);

  State state() const { return state_; }
  Reason reason() const { return reason_; }
  bool radioOn() const { return state_ == State::kOn; }
  uint32_t sessions() const { return sessions_; }

  // Time left before the session ends by itself (smaller of idle and
  // maximum), 0 when not on.
  uint32_t remainingMs(uint32_t now_ms) const;

 private:
  void end(Reason why);
  Limits limits_;
  State state_ = State::kOff;
  Reason reason_ = Reason::kNone;
  uint32_t requested_at_ms_ = 0;
  uint32_t on_since_ms_ = 0;
  uint32_t last_device_ms_ = 0;
  bool key_off_seen_ = false;
  uint32_t key_off_since_ms_ = 0;
  bool stopped_seen_ = false;
  uint32_t stopped_since_ms_ = 0;
  uint32_t sessions_ = 0;
};

const char* stateName(State s);
const char* reasonName(Reason r);

// --- Passwords --------------------------------------------------------------
// Wi-Fi (WPA2/WPA3) password: 12-63 printable ASCII characters.
constexpr size_t kWifiPassMin = 12;
constexpr size_t kWifiPassMax = 63;
bool validWifiPassword(const char* s);
// Web page password: 8-63 printable ASCII characters.
constexpr size_t kWebPassMin = 8;
constexpr size_t kWebPassMax = 63;
bool validWebPassword(const char* s);

// --- Network name -----------------------------------------------------------
// "P914-" plus the last two MAC bytes in upper-case hex, e.g. "P914-A1B2".
constexpr size_t kSsidLen = 9;
bool formatSsid(const uint8_t mac[6], char* out, size_t cap);

// --- Session tokens and cookies ---------------------------------------------
constexpr size_t kTokenBytes = 16;
constexpr size_t kTokenHexLen = 2 * kTokenBytes;
constexpr const char* kCookieName = "p914";

// Lower-case hex of `len` bytes; `cap` must hold 2 * len + 1.
bool toHex(const uint8_t* data, size_t len, char* out, size_t cap);

// Value of field `key` in a form body ("pw=a%20b&x=1"), URL-decoded ('+' is
// a space, %XX a byte). False if the key is missing, a %XX is malformed, a
// decoded byte is a control character, or the value is longer than cap - 1.
bool formValue(const char* body, const char* key, char* out, size_t cap);

// True when `presented` is exactly the 32-hex-digit token. Takes the same
// time whatever the bytes are.
bool tokenMatches(const char* presented, const char* token);

// --- Log file requests -----------------------------------------------------
// A requested file name, accepted only as "LOGnnnnn.LOG" or "LOGnnnnn.TXT"
// (any case, no path). Anything else (paths, "..", other files) is refused.
bool parseFileRequest(const char* name, uint32_t& number, bool& info_file);

}  // namespace garage
