#include "shift_remote.h"

namespace dash {

bool ShiftRemote::onFrame(const p914::CanFrame& frame, int64_t now_us) {
  p914::EngineFast engine;
  if (p914::decodeEngineFast(frame, engine)) {
    engine_ = engine;
    engine_us_ = now_us;
    engine_seen_ = true;
    return true;
  }
  p914::ShiftLightState state;
  if (p914::decodeShiftLight(frame, state)) {
    if (!dash_seen_ || now_us - dash_us_ > kSweepAfterSilenceUs) startSweep(now_us);
    dash_ = state;
    dash_us_ = now_us;
    dash_seen_ = true;
    return true;
  }
  return false;
}

void ShiftRemote::startSweep(int64_t now_us) {
  sweep_us_ = now_us;
  sweeping_ = true;
}

bool ShiftRemote::dashHeard(int64_t now_us) const {
  return dash_seen_ && now_us - dash_us_ <= kDashMaxAgeUs;
}

void ShiftRemote::render(int64_t now_us, LedFrame& out) const {
  // A critical alert always flashes at full brightness, whatever the switch
  // and slider say.
  if (dashHeard(now_us) && dash_.alert_override) {
    for (Rgb& led : out.led) led = dash_.alert_red ? colour::kRed : colour::kOff;
    applyBrightness(out, 255, cfg_.max_current_ma);
    return;
  }
  if (sweeping_ && bootSweep(cfg_, now_us - sweep_us_, out)) {
    applyBrightness(out, cfg_.day_level, cfg_.max_current_ma);
    return;
  }
  ShiftConfig cfg = cfg_;
  cfg.enabled = dash_.enabled;
  // Node A sends an RPM over its plausible limit as a fault and keeps the value:
  // the strip stays full rather than going dark at the worst moment.
  const bool usable = engine_.rpm_state == p914::SignalState::kOk ||
                      engine_.rpm_state == p914::SignalState::kFault;
  const bool valid = engine_seen_ && now_us - engine_us_ <= kRpmMaxAgeUs && usable &&
                     engine_.rpm != p914::kNaU16 &&
                     engine_.rpm > 0;
  shiftPattern(cfg, static_cast<float>(engine_.rpm), valid, out);
  applyBrightness(out, brightnessLevel(dash_.brightness_pct), cfg_.max_current_ma);
}

}  // namespace dash
