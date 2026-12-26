// tracker.h - Sending the car's position by text (docs/node_c.md "Tracking"):
// when to take a GNSS fix, when a position has to be sent, and whether the
// car is moving or stopped.
//
// Two things start it, and either keeps it going:
//   - a block (KILL): positions while car power is gone or the car moves;
//     with car power and the car parked, only silent checks,
//   - TRACK: positions in every case.
// STOP ends both without touching the block; RELEASE (or DISARM) ends both.
//
// Only the newest unsent position is kept, until it has been sent.
//
// The caller gives elapsed seconds, so everything goes on through a sleep or
// a restart. No Arduino or ESP-IDF headers: built and unit tested on the
// native platform.
#pragma once

#include <stdint.h>

#include <modem.h>
#include <sms_gate.h>

namespace standby {

struct TrackConfig {
  uint32_t report_s = 120;            // while moving
  uint32_t stopped_report_s = 3u * 3600u;
  uint32_t parked_check_s = 900;      // stopped, with car power: silent checks
  uint16_t stop_kmh_x10 = 50;         // under 5 km/h ...
  uint32_t stop_hold_s = 600;         // ... for 10 min = stopped
  uint32_t no_fix_stop_s = 1800;      // no fix for this long counts as stopped
  uint32_t moved_m = 200;             // this far from where it stopped = moving again
};

enum class Motion : uint8_t { kUnknown, kMoving, kStopped };

class Tracker {
 public:
  // Kept through sleep and restarts. No pointers: saved as bytes.
  struct State {
    uint8_t kill = 0;        // positions because of a block
    uint8_t track = 0;       // positions because of TRACK
    uint8_t block_seen = 0;  // this block has started (or had) its tracking
    Motion motion = Motion::kUnknown;
    uint8_t force = 0;       // take a fix now
    uint8_t unsent = 0;      // a position waits to be sent
    uint8_t slow = 0;        // slow_s is running
    uint8_t rsv = 0;
    char to[sms::kNumberCap] = {};  // empty: the first allowed number
    uint32_t since_fix_s = 0;       // since the last try
    uint32_t since_report_s = 0;
    uint32_t slow_s = 0;
    uint32_t no_fix_s = 0;
    modem::Position ref;            // where it stopped
  };

  explicit Tracker(const TrackConfig& cfg = TrackConfig()) : cfg_(cfg) {}
  void setConfig(const TrackConfig& cfg) { cfg_ = cfg; }

  void restore(const State& s);
  const State& state() const { return st_; }

  void kill(const char* to);   // a confirmed KILL
  void track(const char* to);  // a confirmed TRACK
  bool stop();                 // STOP. False if nothing was running
  void release();              // RELEASE or DISARM
  // The immobilizer's mode, about once a second: starts the tracking of a block
  // that came another way (console) and ends all of it when the block ends.
  void setBlocked(bool blocked);

  void tick(uint32_t dt_s);
  // `may_drive`: the key is on and the relay is not blocking.
  bool fixDue(bool car_power, bool may_drive) const;
  void onFix(const modem::Position& p, bool car_power);
  void onNoFix(bool car_power);
  void sent() { st_.unsent = 0; }

  bool active() const { return st_.kill || st_.track; }
  bool unsent() const { return active() && st_.unsent; }
  bool stopped() const { return st_.motion == Motion::kStopped; }
  const char* to() const { return st_.to; }
  uint32_t nextReportS() const;  // stopped: seconds to the next position

 private:
  void start(const char* to);
  void queue();
  bool always(bool car_power) const { return st_.track || !car_power; }

  TrackConfig cfg_;
  State st_;
};

// Metres between two positions, good enough for "has it been moved".
uint32_t distanceM(const modem::Position& a, const modem::Position& b);

}  // namespace standby
