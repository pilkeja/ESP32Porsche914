// modem.h - The parts of Node C's modem work that need no hardware: reading
// the SIM7080G's answers, the parked position, the low-battery rule and a cap
// on outgoing texts. Command formats: SIMCom "SIM7080 Series AT Command
// Manual" V1.02.
//
// No Arduino or ESP-IDF headers: built and unit tested on the native platform.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace modem {

// "+CSQ: 18,99" -> 18. 99 (unknown) or anything else -> -1.
int parseCsq(const char* line);
// "+CEREG: 0,1": registered at home (1) or roaming (5).
bool parseCeregRegistered(const char* line);
// "+CPIN: READY".
bool parseSimReady(const char* line);
// "+CMGL: 3,..." -> 3, else -1.
int parseCmglIndex(const char* line);
// The sender in '+CMGR: "REC UNREAD","+4477...",...': the second quoted field.
bool parseCmgrSender(const char* line, char* out, size_t cap);

struct Position {
  bool valid = false;
  int32_t lat_udeg = 0;  // millionths of a degree
  int32_t lon_udeg = 0;
  char utc[17] = {};  // "YYYY-MM-DD HH:MM"
  uint16_t speed_kmh_x10 = 0;
  uint16_t heading_deg = 0;  // 0-359, only meaningful while moving
};

// "+CGNSINF: <run>,<fix>,<yyyyMMddhhmmss.sss>,<lat>,<lon>,<altitude>,<km/h>,
// <degrees>,...". True only with a fix and a plausible position. A missing
// speed or heading reads as 0.
bool parseCgnsinf(const char* line, Position& out);

// "https://maps.google.com/?q=52.123456,-1.654321"
void formatMapLink(const Position& p, char* out, size_t cap);

// One tracking text: the link, speed and heading while moving, and the time.
enum class ReportKind : uint8_t { kMoving, kStopped, kLast };  // kLast: before switching off
void formatReport(const Position& p, ReportKind kind, char* out, size_t cap);

// Choice C13: with the key off, below 11.8 V for 5 minutes switches the modem
// off; above 12.6 V switches it on again. A reading under 6 V means there is
// no working monitor, and changes nothing.
class LowBattery {
 public:
  static constexpr uint32_t kOffMv = 11800;
  static constexpr uint32_t kOnMv = 12600;
  static constexpr uint32_t kHoldMs = 300000;
  static constexpr uint32_t kImplausibleMv = 6000;

  // Returns true while the modem should be off.
  bool update(uint32_t mv, bool key_on, uint32_t now_ms);
  bool low() const { return low_; }

 private:
  bool low_ = false;
  bool below_ = false;
  uint32_t below_since_ms_ = 0;
};

// At most `max` texts in any one window, so a fault or a flood of faked
// messages cannot run up the bill. Routine answers (status, help) may use only
// `max_routine` of them; the rest is kept for confirmations and alerts.
class SendCap {
 public:
  SendCap(uint8_t max, uint8_t max_routine, uint32_t window_ms)
      : max_(max), max_routine_(max_routine), window_ms_(window_ms) {}
  bool take(uint32_t now_ms, bool routine);
  // True if a text that is not routine could go now.
  bool ready(uint32_t now_ms) const;

 private:
  uint8_t max_;
  uint8_t max_routine_;
  uint32_t window_ms_;
  uint8_t used_ = 0;
  uint8_t used_routine_ = 0;
  uint32_t start_ms_ = 0;
};

}  // namespace modem
