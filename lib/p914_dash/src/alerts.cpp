#include "alerts.h"

#include <algorithm>

namespace dash {
namespace {

using p914::SignalState;

struct AlertInfo {
  Level level;
  const char* name;
};

constexpr AlertInfo kNamed[] = {
    {Level::kCritical, "LOW OIL PRESSURE"},
    {Level::kCritical, "CHT CRITICAL"},
    {Level::kCritical, "OIL TEMP CRITICAL"},
    {Level::kCritical, "TRANS TEMP CRITICAL"},
    {Level::kCritical, "OVERCHARGING"},
    {Level::kCritical, "HEAVY KNOCK"},
    {Level::kWarning, "CHT HIGH"},
    {Level::kWarning, "OIL TEMP HIGH"},
    {Level::kWarning, "TRANS TEMP HIGH"},
    {Level::kWarning, "LEAN UNDER LOAD"},
    {Level::kWarning, "EGT HIGH"},
    {Level::kWarning, "NOT CHARGING"},
    {Level::kWarning, "LOW FUEL"},
    {Level::kWarning, "LOW FUEL PRESSURE"},
    {Level::kWarning, "HIGH FUEL PRESSURE"},
    {Level::kWarning, "OVER-REV"},
    {Level::kWarning, "KNOCK"},
    {Level::kWarning, "ENGINE NODE LOST"},
    {Level::kWarning, "SECURITY NODE LOST"},
    {Level::kWarning, "GPS NODE LOST"},
    {Level::kWarning, "CHASSIS NODE LOST"},
    {Level::kWarning, "KNOCK NODE LOST"},
};
static_assert(sizeof(kNamed) / sizeof(kNamed[0]) ==
                  static_cast<size_t>(AlertId::kSensorFaultFirst),
              "Every alert before the sensor faults needs a name and level");

constexpr size_t idx(AlertId id) { return static_cast<size_t>(id); }

bool isSensorFault(AlertId id) {
  return idx(id) >= idx(AlertId::kSensorFaultFirst) && idx(id) <= idx(AlertId::kSensorFaultLast);
}

bool ok(const Reading& r) { return r.state == SignalState::kOk; }

using detail::Cond;

// Rising rule: raise above `raise`, clear below `clear`.
Cond high(float v, float raise, float clear) {
  if (v > raise) return Cond::kRaise;
  if (v < clear) return Cond::kClear;
  return Cond::kKeep;
}
// Falling rule: raise below `raise`, clear above `clear`.
Cond low(float v, float raise, float clear) {
  if (v < raise) return Cond::kRaise;
  if (v > clear) return Cond::kClear;
  return Cond::kKeep;
}

int64_t msToUs(uint32_t ms) { return static_cast<int64_t>(ms) * 1000; }

}  // namespace

Level alertLevel(AlertId id) {
  return idx(id) < idx(AlertId::kSensorFaultFirst) ? kNamed[idx(id)].level : Level::kWarning;
}

const char* alertName(AlertId id) {
  if (idx(id) < idx(AlertId::kSensorFaultFirst)) return kNamed[idx(id)].name;
  if (isSensorFault(id)) return "SENSOR FAULT";
  return "?";
}

Sig alertSensor(AlertId id) {
  if (!isSensorFault(id)) return Sig::kCount;
  return static_cast<Sig>(idx(id) - idx(AlertId::kSensorFaultFirst));
}

const char* knockAlertText(AlertId id, KnockSide side) {
  if (id == AlertId::kKnock) {
    switch (side) {
      case KnockSide::kCyl12: return "KNOCK CYL 1-2";
      case KnockSide::kCyl34: return "KNOCK CYL 3-4";
      case KnockSide::kUnknown: break;
    }
    return "KNOCK";
  }
  if (id == AlertId::kHeavyKnock) {
    switch (side) {
      case KnockSide::kCyl12: return "HEAVY KNOCK CYL 1-2";
      case KnockSide::kCyl34: return "HEAVY KNOCK CYL 3-4";
      case KnockSide::kUnknown: break;
    }
    return "HEAVY KNOCK";
  }
  return alertName(id);
}

AlertEngine::AlertEngine(const AlertConfig& cfg) : cfg_(cfg) {}

const char* AlertEngine::pairText(AlertId id) const {
  switch (id) {
    case AlertId::kChtHigh:
    case AlertId::kChtCritical: return cht_on_34_ ? "3-4" : "1-2";
    case AlertId::kEgtHigh: return egt_on_34_ ? "3-4" : "1-2";
    default: return "";
  }
}

void AlertEngine::apply(AlertId id, Cond c, float value, uint32_t hold_ms, int64_t now_us) {
  Slot& s = slot_[idx(id)];
  switch (c) {
    case Cond::kInvalid:
    case Cond::kClear:
      s.active = false;
      s.acked = false;
      s.pending_us = -1;
      return;
    case Cond::kKeep:
      if (s.active) {
        s.value = value;
      } else {
        s.pending_us = -1;  // between the limits: not raising
      }
      return;
    case Cond::kRaise:
      s.value = value;
      if (s.active) return;
      if (s.pending_us < 0) s.pending_us = now_us;
      if (now_us - s.pending_us >= msToUs(hold_ms)) {
        s.active = true;
        s.acked = false;  // a returning alert flashes and beeps again
        s.raised_us = now_us;
      }
      return;
  }
}

void AlertEngine::evaluate(const DashStore& store, int64_t now_us) {
  const bool running = store.engineRunning(now_us);
  if (!running) {
    running_since_us_ = -1;
  } else if (running_since_us_ < 0) {
    running_since_us_ = now_us;
  }
  const bool running_settled =
      running && now_us - running_since_us_ >= msToUs(cfg_.oil_running_delay_ms);

  const Reading rpm = store.read(Sig::kRpm, now_us);
  const Reading map = store.read(Sig::kMap, now_us);
  const Reading oil = store.read(Sig::kOil, now_us);
  const Reading fuel_p = store.read(Sig::kFuelPress, now_us);
  const Reading afr = store.read(Sig::kAfr, now_us);
  const Reading cht1 = store.read(Sig::kCht1, now_us);
  const Reading cht2 = store.read(Sig::kCht2, now_us);
  const Reading egt1 = store.read(Sig::kEgt1, now_us);
  const Reading egt2 = store.read(Sig::kEgt2, now_us);
  const Reading batt = store.read(Sig::kBatt, now_us);
  const Reading fuel_l = store.read(Sig::kFuelLevel, now_us);
  const Reading oil_t = store.read(Sig::kOilTemp, now_us);
  const Reading trans_t = store.read(Sig::kTransTemp, now_us);

  // Low oil pressure: engine running for a while; the limit rises with RPM.
  if (running_settled && ok(oil)) {
    const float limit =
        rpm.value > cfg_.oil_high_rpm ? cfg_.oil_min_high_rpm_psi : cfg_.oil_min_psi;
    apply(AlertId::kLowOilPressure,
          low(oil.value, limit, limit + cfg_.oil_clear_margin_psi), oil.value,
          cfg_.oil_hold_ms, now_us);
  } else {
    apply(AlertId::kLowOilPressure, Cond::kInvalid, 0.0f, 0, now_us);
  }

  // CHT: hotter of the heads that read OK.
  if (ok(cht1) || ok(cht2)) {
    const float hot = ok(cht1) && ok(cht2) ? std::max(cht1.value, cht2.value)
                                           : (ok(cht1) ? cht1.value : cht2.value);
    cht_on_34_ = ok(cht2) && (!ok(cht1) || cht2.value > cht1.value);
    apply(AlertId::kChtHigh,
          high(hot, cfg_.cht_warn_c, cfg_.cht_warn_c - cfg_.cht_clear_c), hot,
          cfg_.cht_hold_ms, now_us);
    apply(AlertId::kChtCritical,
          high(hot, cfg_.cht_crit_c, cfg_.cht_crit_c - cfg_.cht_clear_c), hot,
          cfg_.cht_hold_ms, now_us);
  } else {
    apply(AlertId::kChtHigh, Cond::kInvalid, 0.0f, 0, now_us);
    apply(AlertId::kChtCritical, Cond::kInvalid, 0.0f, 0, now_us);
  }

  // Oil temperature
  if (ok(oil_t)) {
    apply(AlertId::kOilTempHigh,
          high(oil_t.value, cfg_.oil_temp_warn_c, cfg_.oil_temp_warn_c - cfg_.oil_temp_clear_c),
          oil_t.value, cfg_.oil_temp_hold_ms, now_us);
    apply(AlertId::kOilTempCritical,
          high(oil_t.value, cfg_.oil_temp_crit_c, cfg_.oil_temp_crit_c - cfg_.oil_temp_clear_c),
          oil_t.value, cfg_.oil_temp_hold_ms, now_us);
  } else {
    apply(AlertId::kOilTempHigh, Cond::kInvalid, 0.0f, 0, now_us);
    apply(AlertId::kOilTempCritical, Cond::kInvalid, 0.0f, 0, now_us);
  }

  // Transmission temperature
  if (ok(trans_t)) {
    apply(AlertId::kTransTempHigh,
          high(trans_t.value, cfg_.trans_temp_warn_c,
               cfg_.trans_temp_warn_c - cfg_.trans_temp_clear_c),
          trans_t.value, cfg_.trans_temp_hold_ms, now_us);
    apply(AlertId::kTransTempCritical,
          high(trans_t.value, cfg_.trans_temp_crit_c,
               cfg_.trans_temp_crit_c - cfg_.trans_temp_clear_c),
          trans_t.value, cfg_.trans_temp_hold_ms, now_us);
  } else {
    apply(AlertId::kTransTempHigh, Cond::kInvalid, 0.0f, 0, now_us);
    apply(AlertId::kTransTempCritical, Cond::kInvalid, 0.0f, 0, now_us);
  }

  // Lean under load: AFR high with MAP high. Clears when AFR comes back
  // under the clear limit or the load goes away.
  if (ok(afr) && ok(map)) {
    Cond c = Cond::kKeep;
    if (afr.value > cfg_.lean_afr && map.value > cfg_.lean_map_kpa) {
      c = Cond::kRaise;
    } else if (afr.value < cfg_.lean_clear_afr || map.value <= cfg_.lean_map_kpa) {
      c = Cond::kClear;
    }
    apply(AlertId::kLeanUnderLoad, c, afr.value, cfg_.lean_hold_ms, now_us);
  } else {
    apply(AlertId::kLeanUnderLoad, Cond::kInvalid, 0.0f, 0, now_us);
  }

  // EGT: the hotter of the two banks that read OK.
  if (ok(egt1) || ok(egt2)) {
    const float hot = ok(egt1) && ok(egt2) ? std::max(egt1.value, egt2.value)
                                           : (ok(egt1) ? egt1.value : egt2.value);
    egt_on_34_ = ok(egt2) && (!ok(egt1) || egt2.value > egt1.value);
    apply(AlertId::kEgtHigh, high(hot, cfg_.egt_warn_c, cfg_.egt_warn_c - cfg_.egt_clear_c),
          hot, cfg_.egt_hold_ms, now_us);
  } else {
    apply(AlertId::kEgtHigh, Cond::kInvalid, 0.0f, 0, now_us);
  }

  // Charging: not charging only with the engine running; overcharging always.
  if (ok(batt) && running) {
    apply(AlertId::kNotCharging,
          low(batt.value, cfg_.not_charging_v, cfg_.not_charging_clear_v), batt.value,
          cfg_.not_charging_hold_ms, now_us);
  } else {
    apply(AlertId::kNotCharging, Cond::kInvalid, 0.0f, 0, now_us);
  }
  if (ok(batt)) {
    apply(AlertId::kOvercharging,
          high(batt.value, cfg_.overcharge_v, cfg_.overcharge_clear_v), batt.value,
          cfg_.overcharge_hold_ms, now_us);
  } else {
    apply(AlertId::kOvercharging, Cond::kInvalid, 0.0f, 0, now_us);
  }

  // Fuel level
  if (ok(fuel_l)) {
    apply(AlertId::kLowFuel, low(fuel_l.value, cfg_.low_fuel_pct, cfg_.low_fuel_clear_pct),
          fuel_l.value, cfg_.low_fuel_hold_ms, now_us);
  } else {
    apply(AlertId::kLowFuel, Cond::kInvalid, 0.0f, 0, now_us);
  }

  // Fuel pressure, engine running only (key-on must not set it off).
  if (ok(fuel_p) && running) {
    apply(AlertId::kLowFuelPressure,
          low(fuel_p.value, cfg_.fuel_press_low_psi, cfg_.fuel_press_low_clear_psi),
          fuel_p.value, cfg_.fuel_press_hold_ms, now_us);
    apply(AlertId::kHighFuelPressure,
          high(fuel_p.value, cfg_.fuel_press_high_psi, cfg_.fuel_press_high_clear_psi),
          fuel_p.value, cfg_.fuel_press_hold_ms, now_us);
  } else {
    apply(AlertId::kLowFuelPressure, Cond::kInvalid, 0.0f, 0, now_us);
    apply(AlertId::kHighFuelPressure, Cond::kInvalid, 0.0f, 0, now_us);
  }

  // Over-rev: over the limit, or Node A flags RPM as fault (it sends
  // readings above its plausible maximum that way).
  if (ok(rpm)) {
    apply(AlertId::kOverRev, high(rpm.value, cfg_.over_rev_rpm, cfg_.over_rev_clear_rpm),
          rpm.value, 0, now_us);
  } else if (rpm.state == SignalState::kFault) {
    apply(AlertId::kOverRev, Cond::kRaise, rpm.value, 0, now_us);
  } else {
    apply(AlertId::kOverRev, Cond::kInvalid, 0.0f, 0, now_us);
  }

  // Knock (monitor only: the dash shows it, nothing else happens). Node E
  // debounces, so the level from a fresh 0x110 is used as it is; an unknown
  // level (frame missing, Node E lost, chip not answering) clears both.
  const p914::KnockLevel kl = store.knockLevel(now_us);
  if (kl == p914::KnockLevel::kUnknown) {
    apply(AlertId::kKnock, Cond::kInvalid, 0.0f, 0, now_us);
    apply(AlertId::kHeavyKnock, Cond::kInvalid, 0.0f, 0, now_us);
  } else {
    // Value shown with the alert: the louder bank's ratio, if any.
    float loud = 0.0f;
    for (size_t b = 0; b < kKnockBanks; ++b) {
      const Reading r = store.read(knockSig(b), now_us);
      if (ok(r) && r.value > loud) loud = r.value;
    }
    apply(AlertId::kKnock, kl != p914::KnockLevel::kNone ? Cond::kRaise : Cond::kClear, loud, 0,
          now_us);
    apply(AlertId::kHeavyKnock, kl == p914::KnockLevel::kHeavy ? Cond::kRaise : Cond::kClear,
          loud, 0, now_us);
  }
  {
    const int64_t window = msToUs(cfg_.knock_side_window_ms);
    bool recent[kKnockBanks];
    for (size_t b = 0; b < kKnockBanks; ++b) {
      const int64_t t = store.knockLastEventUs(b);
      recent[b] = t >= 0 && now_us - t <= window;
    }
    knock_side_ = recent[0] && !recent[1]   ? KnockSide::kCyl12
                  : recent[1] && !recent[0] ? KnockSide::kCyl34
                                            : KnockSide::kUnknown;
  }

  // Node lost
  constexpr struct {
    AlertId id;
    uint8_t node;
  } kNodeAlerts[] = {
      {AlertId::kNodeLostEngine, p914::kNodeEngine},
      {AlertId::kNodeLostSecurity, p914::kNodeSecurity},
      {AlertId::kNodeLostGps, p914::kNodeGps},
      {AlertId::kNodeLostChassis, p914::kNodeChassis},
      {AlertId::kNodeLostKnock, p914::kNodeKnock},
  };
  for (const auto& n : kNodeAlerts) {
    Cond c = Cond::kInvalid;
    if (store.nodeFitted(n.node)) c = store.nodeLost(n.node, now_us) ? Cond::kRaise : Cond::kClear;
    apply(n.id, c, 0.0f, 0, now_us);
  }

  // Sensor fault: a fitted sensor that is faulted or silent. Hidden when its
  // node is lost (the node-lost banner covers it) or it is not fitted.
  for (size_t i = 0; i < kSigCount; ++i) {
    const Sig s = static_cast<Sig>(i);
    const Reading r = store.read(s, now_us);
    Cond c = Cond::kInvalid;
    if (store.fitted(s) && !store.nodeLost(sigNode(s), now_us)) {
      if (r.state == SignalState::kStale && sigStaleIsNormal(s) &&
          store.senderNotReady(s, now_us)) {
        c = Cond::kClear;  // e.g. knock bank not listening with the engine off
      } else if (r.state == SignalState::kFault || r.state == SignalState::kStale) {
        c = Cond::kRaise;
      } else if (r.state == SignalState::kOk) {
        c = Cond::kClear;
      }
    }
    apply(sensorFaultAlert(s), c, r.value, cfg_.sensor_fault_hold_ms, now_us);
  }
}

void AlertEngine::acknowledge() {
  for (Slot& s : slot_) {
    if (s.active) s.acked = true;
  }
}

bool AlertEngine::superseded(AlertId id) const {
  switch (id) {
    case AlertId::kChtHigh: return slot_[idx(AlertId::kChtCritical)].active;
    case AlertId::kOilTempHigh: return slot_[idx(AlertId::kOilTempCritical)].active;
    case AlertId::kTransTempHigh: return slot_[idx(AlertId::kTransTempCritical)].active;
    case AlertId::kKnock: return slot_[idx(AlertId::kHeavyKnock)].active;
    default: return false;
  }
}

AlertView AlertEngine::view(int64_t now_us) const {
  AlertView v;
  int64_t newest_crit = 0;
  int64_t newest_warn = 0;
  int64_t newest_unacked = 0;
  bool any_unacked = false;

  for (size_t i = 0; i < kAlertCount; ++i) {
    const AlertId id = static_cast<AlertId>(i);
    const Slot& s = slot_[i];
    if (!s.active || superseded(id)) continue;
    ++v.active;
    if (alertLevel(id) == Level::kCritical) {
      // Low oil pressure shows first whatever raised after it (James,
      // 2026-12-25); among the others the newest shows.
      const bool oil_shown = v.has_critical && v.critical == AlertId::kLowOilPressure;
      if (!v.has_critical || (!oil_shown && s.raised_us > newest_crit)) {
        v.has_critical = true;
        v.critical = id;
        v.critical_value = s.value;
        newest_crit = s.raised_us;
      }
      if (!s.acked && (!any_unacked || s.raised_us > newest_unacked)) {
        any_unacked = true;
        newest_unacked = s.raised_us;
      }
    } else if (!v.has_warning || s.raised_us > newest_warn) {
      v.has_warning = true;
      v.warning = id;
      v.warning_value = s.value;
      newest_warn = s.raised_us;
    }
  }
  v.others = v.active > 0 ? static_cast<uint8_t>(v.active - 1) : 0;

  if (!v.has_critical) return v;
  if (!any_unacked) {
    v.ring = Ring::kSteady;
    v.ring_lit = true;
    return v;
  }

  // Flashing ring, red shift LEDs and buzzer, all timed from the newest
  // unacknowledged critical so a new alert restarts the pattern.
  const int64_t t = now_us - newest_unacked;
  const int64_t half = msToUs(cfg_.flash_half_period_ms);
  v.ring = Ring::kFlashing;
  v.ring_lit = half <= 0 || (t / half) % 2 == 0;
  v.leds_override = true;
  v.leds_red = v.ring_lit;

  const int64_t repeat = msToUs(cfg_.beep_repeat_ms);
  const int64_t beep = msToUs(cfg_.beep_ms);
  const int64_t in_cycle = repeat > 0 ? t % repeat : t;
  v.buzzer_on = beep > 0 && in_cycle < 2 * beep * cfg_.beeps && (in_cycle / beep) % 2 == 0;
  return v;
}

bool AlertEngine::active(AlertId id) const { return idx(id) < kAlertCount && slot_[idx(id)].active; }

bool AlertEngine::acknowledged(AlertId id) const {
  return idx(id) < kAlertCount && slot_[idx(id)].acked;
}

float AlertEngine::value(AlertId id) const {
  return idx(id) < kAlertCount ? slot_[idx(id)].value : 0.0f;
}

}  // namespace dash
