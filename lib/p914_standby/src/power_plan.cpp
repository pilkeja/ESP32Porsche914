#include "power_plan.h"

namespace standby {

namespace {
// A slow step elsewhere (a GNSS fix, a text) makes one long gap between two
// samples. For "steady for this long" rules it counts as a short one.
constexpr uint32_t kMaxSampleS = 5;
uint32_t sampled(uint32_t dt_s) { return dt_s < kMaxSampleS ? dt_s : kMaxSampleS; }
}  // namespace

void PowerPlan::wake(uint32_t slept_s) {
  if (st_.on_cell) st_.out_s += slept_s;
  st_.woke = 1;
  awake_for_s_ = 0;
  text_left_s_ = 0;
  busy_for_s_ = 0;
  loss_for_s_ = 0;
  low_for_s_ = 0;
}

PowerDecision PowerPlan::update(const PowerInputs& in, uint32_t dt_s) {
  PowerDecision d;
  text_left_s_ = text_left_s_ > dt_s ? text_left_s_ - dt_s : 0;
  if (!in.known) {
    loss_for_s_ = 0;
    low_for_s_ = 0;
    return d;
  }
  if (in.car_power) {
    st_ = State();
    awake_for_s_ = 0;
    busy_for_s_ = 0;
    loss_for_s_ = 0;
    low_for_s_ = 0;
    return d;
  }
  if (!st_.on_cell) {
    loss_for_s_ += sampled(dt_s);
    if (loss_for_s_ < cfg_.loss_s) return d;
    st_.on_cell = 1;
    st_.out_s = loss_for_s_;
    awake_for_s_ = 0;
  } else {
    st_.out_s += dt_s;
    awake_for_s_ += dt_s;
  }

  // Never asleep or off with the key on, or soon after it went off.
  const uint16_t limit = in.tracking ? cfg_.cell_cutoff_mv : cfg_.cell_low_mv;
  if (in.cell_mv != 0 && in.cell_mv < limit) {
    low_for_s_ += sampled(dt_s);
  } else {
    low_for_s_ = 0;
  }
  if (in.key_on || !in.key_rested) {
    busy_for_s_ = 0;
    return d;
  }
  if (low_for_s_ >= cfg_.cell_low_s) {
    d.action = PowerAction::kOff;
    return d;
  }
  if (text_left_s_ > 0) return d;

  if (in.tracking) {
    if (!in.tracking_stopped || awake_for_s_ < cfg_.listen_s) return d;
  } else {
    if (st_.out_s < cfg_.awake_s) return d;
    if (st_.woke && awake_for_s_ < cfg_.listen_s) return d;
  }
  if (in.busy && busy_for_s_ < cfg_.hold_max_s) {
    busy_for_s_ += dt_s;
    return d;
  }

  uint32_t sleep_s = in.tracking_next_s;
  if (!in.tracking) {
    const uint32_t asleep_s = st_.out_s - cfg_.awake_s;
    if (asleep_s >= cfg_.sleep_total_s) {
      d.action = PowerAction::kOff;
      return d;
    }
    sleep_s = cfg_.sleep_period_s - asleep_s % cfg_.sleep_period_s;
  }
  d.action = PowerAction::kSleep;
  d.sleep_s = sleep_s > cfg_.min_sleep_s ? sleep_s : cfg_.min_sleep_s;
  return d;
}

}  // namespace standby
