// gps.h - Pure logic for Node C's BN-220 GPS (u-blox M8 class, UBX protocol):
// UBX frame building and parsing, UBX-NAV-PVT decoding, conversion to the CAN
// units of docs/can_map.md, and the link state machine that finds the
// receiver's baud rate and sends the setup on every boot (the BN-220 keeps
// its settings only in battery-backed RAM).
//
// No Arduino or ESP-IDF headers: built and unit tested on the native
// platform. The Node C driver (src/node_c/gps.*) moves the bytes.
// Design: docs/node_c.md, "GPS driver".
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace gps {

// ---------------------------------------------------------------------------
// UBX framing: B5 62 | class | id | length (u16 LE) | payload | CK_A CK_B
// ---------------------------------------------------------------------------
constexpr uint8_t kSync1 = 0xB5;
constexpr uint8_t kSync2 = 0x62;
constexpr size_t kFrameOverhead = 8;

constexpr uint8_t kClassNav = 0x01;
constexpr uint8_t kIdNavPvt = 0x07;
constexpr uint8_t kClassAck = 0x05;
constexpr uint8_t kIdAckNak = 0x00;
constexpr uint8_t kIdAckAck = 0x01;
constexpr uint8_t kClassCfg = 0x06;
constexpr uint8_t kIdCfgPrt = 0x00;
constexpr uint8_t kIdCfgMsg = 0x01;
constexpr uint8_t kIdCfgRate = 0x08;

constexpr uint16_t kNavPvtLen = 92;
constexpr size_t kMaxPayload = kNavPvtLen;  // longer messages are checked and skipped
// A header that claims more than this is line noise: look for the next sync
// instead of swallowing up to 64 KB of real messages.
constexpr uint16_t kMaxSkipLen = 1024;
constexpr size_t kMaxSetupFrame = kFrameOverhead + 20;  // CFG-PRT is the longest we send

// 8-bit Fletcher checksum over class, id, length and payload.
void checksum(const uint8_t* data, size_t len, uint8_t& ck_a, uint8_t& ck_b);

// Build one UBX frame into `out`. Returns its length, 0 if `cap` is too small.
size_t buildFrame(uint8_t cls, uint8_t id, const uint8_t* payload, uint16_t len, uint8_t* out,
                  size_t cap);

// CFG-PRT for UART1: 8N1 at `baud`, accepts UBX and NMEA in, sends UBX only
// (so the NMEA sentences stop).
size_t buildCfgPrtUart(uint32_t baud, uint8_t* out, size_t cap);
// CFG-RATE: one navigation solution every `meas_ms` (100 = 10 Hz), UTC time.
size_t buildCfgRate(uint16_t meas_ms, uint8_t* out, size_t cap);
// CFG-MSG: send message cls/id on the current port every `rate` solutions.
size_t buildCfgMsg(uint8_t cls, uint8_t id, uint8_t rate, uint8_t* out, size_t cap);

// ---------------------------------------------------------------------------
// UBX-NAV-PVT (u-blox 8 / M8 protocol, 92 bytes)
// ---------------------------------------------------------------------------
namespace valid {
constexpr uint8_t kDate = 0x01;
constexpr uint8_t kTime = 0x02;
constexpr uint8_t kFullyResolved = 0x04;
}  // namespace valid
constexpr uint8_t kFlagGnssFixOk = 0x01;

struct NavPvt {
  uint32_t itow_ms = 0;
  uint16_t year = 0;
  uint8_t month = 0;
  uint8_t day = 0;
  uint8_t hour = 0;
  uint8_t minute = 0;
  uint8_t second = 0;
  uint8_t valid = 0;  // valid::k* bits
  int32_t nano = 0;   // fraction of the second, -1e9..1e9 ns
  uint8_t fix_type = 0;  // 0 none, 1 dead reckoning, 2 2D, 3 3D, 4 GNSS+DR, 5 time only
  uint8_t flags = 0;     // bit 0 gnssFixOK
  uint8_t num_sv = 0;
  int32_t lon_e7 = 0;
  int32_t lat_e7 = 0;
  int32_t h_msl_mm = 0;
  uint32_t h_acc_mm = 0;
  int32_t g_speed_mms = 0;   // ground speed
  int32_t head_mot_e5 = 0;   // heading of motion, 1e-5 degrees
  uint32_t s_acc_mms = 0;    // speed accuracy estimate
};

bool decodeNavPvt(const uint8_t* payload, uint16_t len, NavPvt& out);

// ---------------------------------------------------------------------------
// Byte stream parser: UBX frames (checksum verified) and NMEA sentences
// (checksum verified, only counted: they show a receiver is there).
// ---------------------------------------------------------------------------
enum class Event : uint8_t {
  kNone,
  kNavPvt,    // navPvt() holds the new solution
  kAck,       // ackClass()/ackId() name the acknowledged message
  kNak,       // same, rejected
  kOtherUbx,  // a valid UBX frame we do not use
  kNmea,      // a valid NMEA sentence
};

class Parser {
 public:
  Event feed(uint8_t byte);

  const NavPvt& navPvt() const { return pvt_; }
  uint8_t ackClass() const { return ack_cls_; }
  uint8_t ackId() const { return ack_id_; }
  uint32_t checksumErrors() const { return checksum_errors_; }
  uint32_t framesOk() const { return frames_ok_; }

 private:
  enum class State : uint8_t { kIdle, kSync2, kHeader, kPayload, kCkA, kCkB, kNmea };
  Event finishUbx();
  Event finishNmea();

  State state_ = State::kIdle;
  uint8_t header_[4] = {};  // class, id, len lo, len hi
  uint8_t header_pos_ = 0;
  uint16_t len_ = 0;
  uint16_t pos_ = 0;
  uint8_t ck_a_ = 0;
  uint8_t ck_b_ = 0;
  uint8_t rx_ck_a_ = 0;
  uint8_t payload_[kMaxPayload] = {};
  char nmea_[83] = {};
  uint8_t nmea_len_ = 0;
  NavPvt pvt_;
  uint8_t ack_cls_ = 0;
  uint8_t ack_id_ = 0;
  uint32_t checksum_errors_ = 0;
  uint32_t frames_ok_ = 0;
};

// ---------------------------------------------------------------------------
// Conversions to the CAN units of docs/can_map.md (0x050, 0x300, 0x301)
// ---------------------------------------------------------------------------
// 0 no fix, 2 = 2D, 3 = 3D (GNSS + dead reckoning counts as 3D). A fix the
// receiver does not mark gnssFixOK counts as no fix.
uint8_t canFixType(const NavPvt& p);
bool hasFix(const NavPvt& p);

// km/h x10 and degrees x10 (0..3599); 0xFFFF without a fix.
uint16_t speedKphX10(const NavPvt& p);
uint16_t headingX10(const NavPvt& p);

// Date and time valid and fully resolved.
bool timeValid(const NavPvt& p);
// Unix seconds and milliseconds of the solution (only when timeValid()).
uint32_t unixSeconds(const NavPvt& p);
uint16_t milliseconds(const NavPvt& p);
// Days since 1970-01-01 for a proleptic Gregorian date.
int64_t daysFromCivil(int32_t year, uint32_t month, uint32_t day);

// Speed good enough for the immobilizer rule (docs/node_c.md): a 2D or 3D
// fix, a solution at most `max_age_ms` old, and a speed accuracy better
// than `max_s_acc_mms`.
bool speedTrusted(const NavPvt& p, uint32_t age_ms, uint32_t max_age_ms, uint32_t max_s_acc_mms);

// ---------------------------------------------------------------------------
// Link: finds the receiver, sends the setup, watches the data
// ---------------------------------------------------------------------------
struct LinkConfig {
  uint32_t fast_baud = 115200;
  uint32_t slow_baud = 9600;           // BN-220 power-on default
  uint32_t probe_fast_ms = 1500;       // listen at 115200 first (setup kept after an ESP32-only reset)
  uint32_t probe_slow_ms = 2500;       // then at 9600 (NMEA once a second)
  uint32_t baud_switch_ms = 100;       // after CFG-PRT at 9600, before switching our UART
  uint32_t ack_timeout_ms = 300;
  uint8_t tries = 3;                   // per setup message
  uint8_t probe_rounds = 3;            // fast+slow rounds before "no GPS"
  uint32_t lost_after_ms = 2000;       // no NAV-PVT this long while running = lost
  uint32_t retry_after_ms = 10000;     // after no GPS / setup failed, start again
  uint16_t rate_ms = 100;              // 10 Hz
};

enum class LinkState : uint8_t {
  kProbeFast,    // listening at 115200
  kProbeSlow,    // listening at 9600
  kSwitchBaud,   // CFG-PRT sent at 9600, waiting to switch to 115200
  kConfigure,    // sending CFG-PRT, CFG-RATE, CFG-MSG at 115200, each acknowledged
  kRunning,      // NAV-PVT arriving
  kNoGps,        // nothing heard after probe_rounds: fault, retries later
  kSetupFailed,  // a setup message was never acknowledged: fault, retries later
};
const char* linkStateName(LinkState s);

enum class SetupStep : uint8_t { kNone, kCfgPrt, kCfgRate, kCfgMsgPvt };

// What the driver must do now: change the UART baud rate (0 = keep), then
// send the setup message `send` (kNone = nothing).
struct Action {
  uint32_t baud = 0;
  SetupStep send = SetupStep::kNone;
};

class Link {
 public:
  explicit Link(const LinkConfig& cfg = LinkConfig()) : cfg_(cfg) {}

  Action start(uint32_t now_ms);
  Action onEvent(Event e, uint8_t ack_cls, uint8_t ack_id, uint32_t now_ms);
  Action tick(uint32_t now_ms);

  LinkState state() const { return state_; }
  uint32_t baud() const { return baud_; }
  bool faulty() const { return state_ == LinkState::kNoGps || state_ == LinkState::kSetupFailed; }
  bool running() const { return state_ == LinkState::kRunning; }
  uint32_t setups() const { return setups_; }   // completed setups since boot
  uint32_t losses() const { return losses_; }   // running -> lost
  uint32_t lastPvtMs() const { return last_pvt_ms_; }

  // Build the bytes for a setup step. Returns the length, 0 for kNone.
  size_t buildStep(SetupStep step, uint8_t* out, size_t cap) const;

 private:
  Action enterProbeFast(uint32_t now_ms);
  Action sendStep(SetupStep step, uint32_t now_ms, uint32_t baud);
  static uint8_t ackIdFor(SetupStep step);
  static bool due(uint32_t now_ms, uint32_t deadline_ms) {
    return static_cast<int32_t>(now_ms - deadline_ms) >= 0;
  }

  LinkConfig cfg_;
  LinkState state_ = LinkState::kProbeFast;
  uint32_t baud_ = 0;
  uint32_t deadline_ms_ = 0;
  uint32_t last_pvt_ms_ = 0;
  SetupStep step_ = SetupStep::kNone;
  uint8_t try_ = 0;
  uint8_t round_ = 0;
  uint32_t setups_ = 0;
  uint32_t losses_ = 0;
};

}  // namespace gps
