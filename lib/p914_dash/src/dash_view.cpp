#include "dash_view.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "units.h"

namespace dash {
namespace {

using p914::SignalState;

// Gauge scales, in the wire's metric units, so they do not depend on the
// display units. Fractions are clamped to 0..1.
struct Scale {
  float lo;
  float hi;
};
constexpr Scale kScaleSpeedKph = {0.0f, 225.3f};  // 0-140 MPH (Home face, home-gauges.jpeg)
constexpr Scale kScaleFuelLevel = {0.0f, 100.0f};
constexpr Scale kScaleBattery = {10.0f, 16.0f};
constexpr Scale kScaleOil = {0.0f, 80.0f};          // psi
constexpr Scale kScaleOilTemp = {40.0f, 150.0f};    // C (104-302 F)
constexpr Scale kScaleTransTemp = {40.0f, 150.0f};  // C (104-302 F)
constexpr Scale kScaleFuelPress = {0.0f, 5.0f};     // psi, carb range
constexpr Scale kScaleCht = {40.0f, 300.0f};        // C (104-572 F)
constexpr Scale kScaleEgt = {200.0f, 1000.0f};      // C
constexpr Scale kScaleAfr = {10.0f, 18.0f};
constexpr Scale kScaleMap = {0.0f, 105.0f};         // kPa absolute
constexpr Scale kScaleTps = {0.0f, 100.0f};
constexpr Scale kScaleSupplyV = {0.0f, 16.0f};
constexpr Scale kScaleSupplyA = {0.0f, 8.0f};  // the INA226 module ends at about 8.2 A

float frac(float v, Scale s) {
  const float f = (v - s.lo) / (s.hi - s.lo);
  return f < 0.0f ? 0.0f : (f > 1.0f ? 1.0f : f);
}

void copyText(char* dst, size_t n, const char* src) {
  std::snprintf(dst, n, "%s", src);
}

// Base view from a reading: visibility, state tone and fraction. Text is
// filled by the caller with the display value.
bool fromReading(const Reading& r, Scale s, ValueView& v) {
  v = ValueView{};
  v.visible = r.state != SignalState::kNotFitted;
  const bool number = (r.state == SignalState::kOk || r.state == SignalState::kFault) &&
                      !std::isnan(r.value);
  v.has_value = number;
  if (!number) {
    v.tone = Tone::kStale;
    copyText(v.text, sizeof(v.text), "---");
    return false;
  }
  v.tone = r.state == SignalState::kFault ? Tone::kFault : Tone::kNormal;
  v.fraction = frac(r.value, s);
  return true;
}

// Raise the tone to match the value's own alerts (fault tone wins: the
// alert rules do not run on a faulted signal anyway).
void applyAlert(const AlertEngine& a, ValueView& v, AlertId warn, AlertId crit) {
  if (!v.has_value || v.tone == Tone::kFault) return;
  if (crit != AlertId::kCount && a.active(crit)) {
    v.tone = Tone::kCritical;
  } else if (warn != AlertId::kCount && a.active(warn)) {
    v.tone = Tone::kWarning;
  }
}

float tempOut(float c, Units u) { return u == Units::kMetric ? c : units::cToF(c); }
float pressOut(float psi, Units u) { return u == Units::kMetric ? units::psiToKpa(psi) : psi; }

void fmtInt(ValueView& v, float x) {
  std::snprintf(v.text, sizeof(v.text), "%ld", static_cast<long>(std::lround(x)));
}
void fmt1(ValueView& v, float x) { std::snprintf(v.text, sizeof(v.text), "%.1f", x); }

const char* nodeStateText(p914::NodeState s) {
  switch (s) {
    case p914::NodeState::kBooting: return "BOOTING";
    case p914::NodeState::kRunning: return "RUNNING";
    case p914::NodeState::kDegraded: return "DEGRADED";
    case p914::NodeState::kFault: return "FAULT";
  }
  return "--";
}

// Display unit and text for an alert's value ("" when it has none).
void alertValueText(AlertId id, float v, const ViewSettings& s, char* out, size_t n) {
  const bool metric = s.units == Units::kMetric;
  switch (id) {
    case AlertId::kLowOilPressure:
    case AlertId::kLowFuelPressure:
    case AlertId::kHighFuelPressure: {
      const float p = pressOut(v, s.units);
      if (metric || id == AlertId::kLowOilPressure) {
        std::snprintf(out, n, "%ld %s", static_cast<long>(std::lround(p)), metric ? "KPA" : "PSI");
      } else {
        std::snprintf(out, n, "%.1f PSI", p);
      }
      return;
    }
    case AlertId::kChtCritical:
    case AlertId::kChtHigh:
    case AlertId::kOilTempCritical:
    case AlertId::kOilTempHigh:
    case AlertId::kTransTempCritical:
    case AlertId::kTransTempHigh:
    case AlertId::kEgtHigh:
      std::snprintf(out, n, "%ld \xC2\xB0%s", static_cast<long>(std::lround(tempOut(v, s.units))),
                    metric ? "C" : "F");
      return;
    case AlertId::kOvercharging:
    case AlertId::kNotCharging:
      std::snprintf(out, n, "%.1f V", v);
      return;
    case AlertId::kLeanUnderLoad:
      std::snprintf(out, n, "AFR %.1f", v);
      return;
    case AlertId::kLowFuel:
      std::snprintf(out, n, "%ld %%", static_cast<long>(std::lround(v)));
      return;
    case AlertId::kOverRev:
      std::snprintf(out, n, "%ld RPM", static_cast<long>(std::lround(v)));
      return;
    case AlertId::kKnock:
    case AlertId::kHeavyKnock:
      if (!std::isnan(v)) {
        std::snprintf(out, n, "%.1fx", v);
        return;
      }
      break;
    default:
      break;
  }
  if (n > 0) out[0] = '\0';
}

// Alert banner/ring text: knock, CHT and EGT alerts name the cylinders, sensor
// faults name the sensor.
void alertText(const AlertEngine& a, AlertId id, char* out, size_t n) {
  if (id == AlertId::kKnock || id == AlertId::kHeavyKnock) {
    copyText(out, n, knockAlertText(id, a.knockSide()));
  } else if (alertSensor(id) != Sig::kCount) {
    std::snprintf(out, n, "%s %s", alertName(id), sigName(alertSensor(id)));
  } else if (a.pairText(id)[0] != '\0') {
    std::snprintf(out, n, "%s %s", alertName(id), a.pairText(id));
  } else {
    copyText(out, n, alertName(id));
  }
}

}  // namespace

void formatCount(uint32_t count, char* out, size_t size) {
  const unsigned long n = count;
  if (n < 100000UL) {
    std::snprintf(out, size, "%lu", n);
  } else if (n < 1000000UL) {
    std::snprintf(out, size, "%luk", n / 1000UL);
  } else if (n < 10000000UL) {
    std::snprintf(out, size, "%lu.%luM", n / 1000000UL, (n / 100000UL) % 10UL);
  } else if (n < 1000000000UL) {
    std::snprintf(out, size, "%luM", n / 1000000UL);
  } else {
    std::snprintf(out, size, "%lu.%luG", n / 1000000000UL, (n / 100000000UL) % 10UL);
  }
}

const char* resetReasonText(uint8_t code) {
  switch (code) {
    case 1: return "POWER ON";
    case 2: return "RESET PIN";
    case 3: return "SOFTWARE";
    case 4: return "PANIC";
    case 5: return "INT WDT";
    case 6: return "TASK WDT";
    case 7: return "WATCHDOG";
    case 8: return "SLEEP";
    case 9: return "BROWNOUT";
    default: return "--";
  }
}

void buildView(const ViewSources& src, int64_t now_us, DashView& out) {
  const DashStore& st = *src.store;
  const AlertEngine& al = *src.alerts;
  const ViewSettings& set = src.settings;
  const Units u = set.units;
  const bool metric = u == Units::kMetric;

  out = DashView{};
  out.speed_unit = metric ? "KM/H" : "MPH";
  out.temp_unit = metric ? "\xC2\xB0" "C" : "\xC2\xB0" "F";
  out.press_unit = metric ? "KPA" : "PSI";
  out.map_unit = metric ? "KPA" : "PSI";
  out.home_big = set.home_big;
  out.wifi = src.wifi;
  out.gauge_max_rpm = set.gauge_max_rpm;
  out.shift_fraction = frac(set.shift_rpm, {0.0f, set.gauge_max_rpm});

  // --- Home -------------------------------------------------------------
  const Reading rpm = st.read(Sig::kRpm, now_us);
  if (fromReading(rpm, {0.0f, set.gauge_max_rpm}, out.rpm)) {
    // Nearest 10 RPM: the last digit only flickers.
    fmtInt(out.rpm, std::round(rpm.value / 10.0f) * 10.0f);
  }
  applyAlert(al, out.rpm, AlertId::kOverRev, AlertId::kCount);

  // Speed from Node F's 0x301; shown when Node F is fitted.
  out.gps_fitted = st.nodeFitted(p914::kNodeGps);
  const p914::GpsStatus& gs = st.gpsStatus();
  const bool gps_fresh = st.gpsStatusFresh(now_us);
  out.gps_fix = gps_fresh && gs.fix_type != p914::kNaU8 && gs.fix_type >= 2;
  out.speed.visible = out.gps_fitted;
  if (out.gps_fix && gs.speed_kph_x10 != p914::kNaU16) {
    const float kph = gs.speed_kph_x10 / 10.0f;
    out.speed.has_value = true;
    out.speed.tone = Tone::kNormal;
    out.speed.fraction = frac(kph, kScaleSpeedKph);
    fmtInt(out.speed, metric ? kph : units::kphToMph(kph));
  }

  const Reading fuel = st.read(Sig::kFuelLevel, now_us);
  if (fromReading(fuel, kScaleFuelLevel, out.fuel_level)) fmtInt(out.fuel_level, fuel.value);
  applyAlert(al, out.fuel_level, AlertId::kLowFuel, AlertId::kCount);

  const Reading batt = st.read(Sig::kBatt, now_us);
  if (fromReading(batt, kScaleBattery, out.battery)) fmt1(out.battery, batt.value);
  applyAlert(al, out.battery, AlertId::kNotCharging, AlertId::kOvercharging);
  if (!out.battery.has_value) {
    out.charge = Charge::kUnknown;
  } else if (!st.engineRunning(now_us)) {
    out.charge = Charge::kEngineOff;
  } else {
    out.charge = batt.value >= al.config().not_charging_clear_v ? Charge::kCharging
                                                                 : Charge::kNotCharging;
  }

  // --- Critical ---------------------------------------------------------
  const Reading oil = st.read(Sig::kOil, now_us);
  if (fromReading(oil, kScaleOil, out.oil)) fmtInt(out.oil, pressOut(oil.value, u));
  applyAlert(al, out.oil, AlertId::kCount, AlertId::kLowOilPressure);

  const Reading oil_t = st.read(Sig::kOilTemp, now_us);
  if (fromReading(oil_t, kScaleOilTemp, out.oil_temp)) fmtInt(out.oil_temp, tempOut(oil_t.value, u));
  applyAlert(al, out.oil_temp, AlertId::kOilTempHigh, AlertId::kOilTempCritical);

  const Reading fp = st.read(Sig::kFuelPress, now_us);
  if (fromReading(fp, kScaleFuelPress, out.fuel_press)) {
    if (metric) {
      fmtInt(out.fuel_press, pressOut(fp.value, u));
    } else {
      fmt1(out.fuel_press, fp.value);
    }
  }
  applyAlert(al, out.fuel_press, AlertId::kLowFuelPressure, AlertId::kCount);
  if (out.fuel_press.tone == Tone::kNormal && al.active(AlertId::kHighFuelPressure)) {
    out.fuel_press.tone = Tone::kWarning;
  }

  // CHT: the hotter fitted head with a valid number; a head in fault or
  // stale wins over a healthy one so the tile shows the problem.
  const Reading c1 = st.read(Sig::kCht1, now_us);
  const Reading c2 = st.read(Sig::kCht2, now_us);
  const bool f1 = c1.state != SignalState::kNotFitted;
  const bool f2 = c2.state != SignalState::kNotFitted;
  const bool ok1 = c1.state == SignalState::kOk && !std::isnan(c1.value);
  const bool ok2 = c2.state == SignalState::kOk && !std::isnan(c2.value);
  int head = 0;
  if (f1 && f2) {
    if (ok1 && ok2) {
      head = c2.value > c1.value ? 2 : 1;
    } else {
      head = ok1 ? 2 : 1;  // show the head that is not OK
    }
  } else if (f1) {
    head = 1;
  } else if (f2) {
    head = 2;
  }
  const Reading& ch = head == 2 ? c2 : c1;
  if (head != 0 && fromReading(ch, kScaleCht, out.cht)) fmtInt(out.cht, tempOut(ch.value, u));
  if (head == 0) out.cht.visible = false;
  out.cht_head = static_cast<uint8_t>(head);
  applyAlert(al, out.cht, AlertId::kChtHigh, AlertId::kChtCritical);
  // Both heads, for the Critical screen: each shows its own reading; the head
  // behind the CHT alert (the hotter one that reads OK) takes its tone, even
  // when the tile above shows the other head because it is in trouble.
  if (fromReading(c1, kScaleCht, out.cht1)) fmtInt(out.cht1, tempOut(c1.value, u));
  if (fromReading(c2, kScaleCht, out.cht2)) fmtInt(out.cht2, tempOut(c2.value, u));
  if (ok1 || ok2) {
    const bool head2_hotter = ok2 && (!ok1 || c2.value > c1.value);
    applyAlert(al, head2_hotter ? out.cht2 : out.cht1, AlertId::kChtHigh, AlertId::kChtCritical);
  }

  const Reading egt = st.read(Sig::kEgt1, now_us);
  if (fromReading(egt, kScaleEgt, out.egt)) fmtInt(out.egt, tempOut(egt.value, u));
  const Reading egt2 = st.read(Sig::kEgt2, now_us);
  if (fromReading(egt2, kScaleEgt, out.egt2)) fmtInt(out.egt2, tempOut(egt2.value, u));
  // One EGT alert for both banks: the hotter bank that reads OK takes its tone
  // (the same pick as the alert engine; a faulted bank's number is not trusted).
  const bool egt1_ok = egt.state == SignalState::kOk && !std::isnan(egt.value);
  const bool egt2_ok = egt2.state == SignalState::kOk && !std::isnan(egt2.value);
  const bool egt2_hotter = egt2_ok && (!egt1_ok || egt2.value > egt.value);
  applyAlert(al, egt2_hotter ? out.egt2 : out.egt, AlertId::kEgtHigh, AlertId::kCount);

  const Reading trans = st.read(Sig::kTransTemp, now_us);
  if (fromReading(trans, kScaleTransTemp, out.trans_temp)) {
    fmtInt(out.trans_temp, tempOut(trans.value, u));
  }
  applyAlert(al, out.trans_temp, AlertId::kTransTempHigh, AlertId::kTransTempCritical);

  // --- Engine tuning ----------------------------------------------------
  const Reading afr = st.read(Sig::kAfr, now_us);
  if (fromReading(afr, kScaleAfr, out.afr)) fmt1(out.afr, afr.value);
  applyAlert(al, out.afr, AlertId::kLeanUnderLoad, AlertId::kCount);

  const Reading map = st.read(Sig::kMap, now_us);
  if (fromReading(map, kScaleMap, out.map)) {
    if (metric) {
      fmtInt(out.map, map.value);
    } else {
      fmt1(out.map, units::kpaToPsi(map.value));
    }
  }
  applyAlert(al, out.map, AlertId::kLeanUnderLoad, AlertId::kCount);

  const Reading tps = st.read(Sig::kTps, now_us);
  if (fromReading(tps, kScaleTps, out.tps)) fmtInt(out.tps, tps.value);

  for (size_t b = 0; b < kKnockBanks; ++b) {
    out.knock[b] = src.knock->bar(b);
    if (out.knock[b].visible && !out.knock[b].dashes) {
      std::snprintf(out.knock_text[b], sizeof(out.knock_text[b]), "%.1fx", out.knock[b].peak_ratio);
    }
  }

  // --- Peaks ------------------------------------------------------------
  const Peaks& pk = *src.peaks;
  const struct {
    Peak p;
    Sig sig;
  } kPeakSig[] = {
      {Peak::kMaxRpm, Sig::kRpm},   {Peak::kMaxCht1, Sig::kCht1},   {Peak::kMaxCht2, Sig::kCht2},
      {Peak::kMaxEgt, Sig::kEgt1},  {Peak::kMinOil, Sig::kOil},     {Peak::kMaxOilTemp, Sig::kOilTemp},
      {Peak::kMaxOil, Sig::kOil},   {Peak::kMaxEgt2, Sig::kEgt2},
  };
  for (const auto& e : kPeakSig) {
    ValueView& v = out.peak[static_cast<size_t>(e.p)];
    v.visible = st.fitted(e.sig);
    if (!pk.has(e.p)) continue;
    v.has_value = true;
    v.tone = Tone::kNormal;
    const float x = pk.value(e.p);
    switch (e.p) {
      case Peak::kMaxRpm: fmtInt(v, x); break;
      case Peak::kMinOil:
      case Peak::kMaxOil: fmtInt(v, pressOut(x, u)); break;
      default: fmtInt(v, tempOut(x, u)); break;
    }
  }
  {  // Top speed, from Node C's GPS (not a store signal).
    ValueView& v = out.peak[static_cast<size_t>(Peak::kMaxSpeed)];
    v.visible = out.gps_fitted;
    if (pk.has(Peak::kMaxSpeed)) {
      v.has_value = true;
      v.tone = Tone::kNormal;
      const float kph = pk.value(Peak::kMaxSpeed);
      fmtInt(v, metric ? kph : units::kphToMph(kph));
    }
  }
  for (size_t b = 0; b < kKnockBanks; ++b) {
    out.knock_peak_has[b] = src.knock_peaks->hasMax(b);
    out.knock_events[b] = src.knock_peaks->events(b);
    if (out.knock_peak_has[b]) {
      std::snprintf(out.knock_peak_text[b], sizeof(out.knock_peak_text[b]), "%.1fx",
                    src.knock_peaks->maxRatio(b));
    }
  }

  // --- Diagnostics ------------------------------------------------------
  for (uint8_t n = p914::kNodeEngine; n <= p914::kNodeMax; ++n) {
    NodeView& nv = out.node[n];
    nv.fitted = n == p914::kNodeDash || st.nodeFitted(n);
    nv.online = n == p914::kNodeDash || st.nodeOnline(n, now_us);
    nv.lost = n != p914::kNodeDash && st.nodeLost(n, now_us);
    nv.mismatch = st.protocolMismatch(n);
    if (n == p914::kNodeDash) {
      copyText(nv.state, sizeof(nv.state), "RUNNING");
      nv.protocol = p914::kProtocolVersion;
    } else if (st.heartbeatSeen(n)) {
      const p914::Heartbeat& hb = st.heartbeat(n);
      copyText(nv.state, sizeof(nv.state), nv.lost ? "LOST" : nodeStateText(hb.node_state));
      copyText(nv.reset, sizeof(nv.reset), resetReasonText(hb.reset_reason));
      nv.protocol = hb.protocol_version;
    } else if (nv.lost) {
      copyText(nv.state, sizeof(nv.state), "LOST");
    }
  }
  out.waiting_engine = !st.heartbeatSeen(p914::kNodeEngine);

  out.security = securityStatus(st, now_us);
  out.security_label = securityLabel(out.security);
  out.cell_bars = cellBars(st, now_us);
  if (gps_fresh) {
    out.sats = gs.sats;
    if (gs.fix_type == p914::kNaU8) {
      out.fix_text = "--";
    } else if (gs.fix_type >= 3) {
      out.fix_text = "3D FIX";
    } else if (gs.fix_type == 2) {
      out.fix_text = "2D FIX";
    } else {
      out.fix_text = "NO FIX";
    }
  }

  for (size_t i = 0; i < kSigCount; ++i) {
    const Sig s = static_cast<Sig>(i);
    const Reading r = st.read(s, now_us);
    out.sig_state[i] = r.state;
    if (!st.fitted(s)) continue;
    const bool bad = r.state == SignalState::kFault ||
                     (r.state == SignalState::kStale && !sigStaleIsNormal(s));
    if (bad && out.fault_count < kMaxFaultList) out.faults[out.fault_count++] = s;
  }
  const Reading feed_v = st.supplyVolts(now_us);
  if (fromReading(feed_v, kScaleSupplyV, out.supply_v)) fmt1(out.supply_v, feed_v.value);
  const Reading feed_a = st.supplyAmps(now_us);
  if (fromReading(feed_a, kScaleSupplyA, out.supply_a)) {
    // With nothing drawing, the reading wanders a few mA either side of 0:
    // never show "-0.0".
    fmt1(out.supply_a, std::fabs(feed_a.value) < 0.05f ? 0.0f : feed_a.value);
  }
  out.can = src.can;

  // --- Alerts -----------------------------------------------------------
  out.alert = al.view(now_us);
  if (out.alert.has_critical) {
    alertText(al, out.alert.critical, out.ring_title, sizeof(out.ring_title));
    alertValueText(out.alert.critical, out.alert.critical_value, set,
                   out.ring_value, sizeof(out.ring_value));
  }
  if (out.alert.has_warning) {
    alertText(al, out.alert.warning, out.banner, sizeof(out.banner));
    alertValueText(out.alert.warning, out.alert.warning_value, set,
                   out.banner_value, sizeof(out.banner_value));
  }
}

}  // namespace dash
