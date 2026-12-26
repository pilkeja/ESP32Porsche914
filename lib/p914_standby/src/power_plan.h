// power_plan.h - When Node C stays awake, sleeps or switches off while it
// runs on its own cell (docs/node_c.md "Power while parked").
//
// Car power present: always awake. After car power is lost: awake for
// `awake_s`, then asleep with a wake every `sleep_period_s` for
// `sleep_total_s`, then off. A low cell switches off earlier. While tracking,
// the sleep times come from the tracker and only the cell's cut-off ends it.
//
// Node C never sleeps or switches off on missing data: an unreadable power
// chip counts as car power present, and the key must have been off for a while.
//
// The caller gives elapsed seconds, not clock times, so the timers go on
// through a sleep or a restart. No Arduino or ESP-IDF headers: built and unit
// tested on the native platform.
#pragma once

#include <stdint.h>

namespace standby {

struct PowerConfig {
  uint32_t loss_s = 10;                    // car power gone this long = lost (cranking dips)
  uint32_t awake_s = 6u * 3600u;           // awake after losing car power
  uint32_t sleep_total_s = 24u * 3600u;    // then sleep and wake for this long, then off
  uint32_t sleep_period_s = 3u * 3600u;    // one wake per period
  uint32_t listen_s = 300;                 // awake on each wake if no text arrives
  uint32_t text_hold_s = 600;              // awake after a text
  uint32_t hold_max_s = 3600;              // most that unfinished work can delay a sleep
  uint32_t min_sleep_s = 60;
  uint16_t cell_low_mv = 3600;             // off below this
  uint16_t cell_cutoff_mv = 3400;          // while tracking: off below this
  uint32_t cell_low_s = 60;                // for this long
};

struct PowerInputs {
  bool known = false;      // the power chip was read
  bool car_power = true;
  uint16_t cell_mv = 0;    // 0 = no reading
  bool key_on = false;
  bool key_rested = false; // key off for at least 2 minutes
  bool busy = false;       // unfinished work (alerts to send, a lockout running)
  bool tracking = false;
  bool tracking_stopped = false;  // tracking, and the car stands still
  uint32_t tracking_next_s = 0;   // until the next position is due
};

enum class PowerAction : uint8_t { kStay, kSleep, kOff };

struct PowerDecision {
  PowerAction action = PowerAction::kStay;
  uint32_t sleep_s = 0;
};

class PowerPlan {
 public:
  // Kept through sleep and restarts.
  struct State {
    uint32_t out_s = 0;    // since car power was lost
    uint8_t on_cell = 0;
    uint8_t woke = 0;      // has slept since car power was lost
    uint8_t rsv[2] = {};
  };

  explicit PowerPlan(const PowerConfig& cfg = PowerConfig()) : cfg_(cfg) {}
  void setConfig(const PowerConfig& cfg) { cfg_ = cfg; }
  const PowerConfig& config() const { return cfg_; }

  void restore(const State& s) { st_ = s; }
  const State& state() const { return st_; }

  // `dt_s` seconds passed since the last call.
  PowerDecision update(const PowerInputs& in, uint32_t dt_s);
  // Call once after a sleep of `slept_s`.
  void wake(uint32_t slept_s);
  void textReceived() { text_left_s_ = cfg_.text_hold_s; }

  bool onCell() const { return st_.on_cell != 0; }

 private:
  PowerConfig cfg_;
  State st_;
  // Since this boot or wake:
  uint32_t awake_for_s_ = 0;
  uint32_t text_left_s_ = 0;
  uint32_t busy_for_s_ = 0;
  uint32_t loss_for_s_ = 0;
  uint32_t low_for_s_ = 0;
};

}  // namespace standby
