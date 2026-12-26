#include "tracker.h"

#include <math.h>
#include <string.h>

namespace standby {

namespace {
constexpr uint32_t kNever = 0x7FFFFFFFu;
void add(uint32_t& t, uint32_t dt_s) { t = t > kNever - dt_s ? kNever : t + dt_s; }
}  // namespace

uint32_t distanceM(const modem::Position& a, const modem::Position& b) {
  constexpr float kMetresPerUdeg = 0.11132f;
  const float dlat = static_cast<float>(a.lat_udeg - b.lat_udeg) * kMetresPerUdeg;
  // 64-bit: two longitudes can be 360 degrees apart, either side of the date line.
  int64_t dlon_udeg = static_cast<int64_t>(a.lon_udeg) - b.lon_udeg;
  if (dlon_udeg > 180000000) dlon_udeg -= 360000000;
  if (dlon_udeg < -180000000) dlon_udeg += 360000000;
  const float dlon = static_cast<float>(dlon_udeg) * kMetresPerUdeg *
                     cosf(static_cast<float>(a.lat_udeg) * 1.7453293e-8f);
  return static_cast<uint32_t>(sqrtf(dlat * dlat + dlon * dlon));
}

void Tracker::restore(const State& s) {
  st_ = s;
  st_.to[sizeof(st_.to) - 1] = '\0';
  if (st_.motion != Motion::kMoving && st_.motion != Motion::kStopped) {
    st_.motion = Motion::kUnknown;
  }
}

void Tracker::start(const char* to) {
  if (to != nullptr) {
    strncpy(st_.to, to, sizeof(st_.to) - 1);
    st_.to[sizeof(st_.to) - 1] = '\0';
  }
  st_.motion = Motion::kUnknown;
  st_.force = 1;
  st_.slow = 0;
  st_.slow_s = 0;
  st_.no_fix_s = 0;
  st_.since_report_s = kNever;
}

void Tracker::kill(const char* to) {
  st_.kill = 1;
  start(to);
}

void Tracker::track(const char* to) {
  st_.track = 1;
  start(to);
}

bool Tracker::stop() {
  const bool was = active();
  st_.kill = 0;
  st_.track = 0;
  st_.unsent = 0;
  st_.force = 0;
  return was;
}

void Tracker::release() {
  stop();
  st_.to[0] = '\0';
}

void Tracker::setBlocked(bool blocked) {
  if (blocked && !st_.block_seen) {
    st_.block_seen = 1;
    if (!st_.kill) kill(nullptr);
  } else if (!blocked && st_.block_seen) {
    st_.block_seen = 0;
    release();
  }
}

void Tracker::tick(uint32_t dt_s) {
  add(st_.since_fix_s, dt_s);
  add(st_.since_report_s, dt_s);
  if (st_.slow) add(st_.slow_s, dt_s);
  add(st_.no_fix_s, dt_s);
}

bool Tracker::fixDue(bool car_power, bool may_drive) const {
  if (!active()) return false;
  if (st_.force) return true;
  if (!stopped() || may_drive) return st_.since_fix_s >= cfg_.report_s;
  if (always(car_power) && st_.since_report_s >= cfg_.stopped_report_s) return true;
  return car_power && st_.since_fix_s >= cfg_.parked_check_s;
}

void Tracker::queue() {
  st_.unsent = 1;
  st_.since_report_s = 0;
}

void Tracker::onFix(const modem::Position& p, bool car_power) {
  const bool was_stopped = stopped();
  st_.force = 0;
  st_.since_fix_s = 0;
  st_.no_fix_s = 0;
  const bool fast = p.speed_kmh_x10 >= cfg_.stop_kmh_x10;
  if (fast || (was_stopped && st_.ref.valid && distanceM(p, st_.ref) >= cfg_.moved_m)) {
    st_.motion = Motion::kMoving;
    st_.slow = 0;
    st_.slow_s = 0;
  } else if (!st_.slow) {
    st_.slow = 1;
    st_.slow_s = 0;
  }
  if (!was_stopped && st_.slow && st_.slow_s >= cfg_.stop_hold_s) st_.motion = Motion::kStopped;
  if (stopped() && (!was_stopped || !st_.ref.valid)) st_.ref = p;

  if (was_stopped && stopped()) {
    if (always(car_power) && st_.since_report_s >= cfg_.stopped_report_s) queue();
    return;
  }
  // The fix that finds the car stopped is sent as well.
  const bool just_stopped = stopped() && st_.since_report_s < kNever;
  if (always(car_power) || st_.motion == Motion::kMoving || just_stopped) queue();
}

void Tracker::onNoFix(bool car_power) {
  st_.force = 0;
  st_.since_fix_s = 0;
  if (!stopped() && st_.no_fix_s >= cfg_.no_fix_stop_s) {
    st_.motion = Motion::kStopped;
    st_.slow = 0;
    st_.ref = modem::Position();
  }
  // Say where it was last, at the slow rate.
  if (stopped() && always(car_power) && st_.since_report_s >= cfg_.stopped_report_s) queue();
}

uint32_t Tracker::nextReportS() const {
  return st_.since_report_s >= cfg_.stopped_report_s ? 0
                                                     : cfg_.stopped_report_s - st_.since_report_s;
}

}  // namespace standby
