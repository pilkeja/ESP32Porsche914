#include "dash_store.h"

#include <cmath>

namespace dash {
namespace {

using p914::SignalState;

// Send periods from can_map.md, in ms.
constexpr uint32_t kPeriodEngineFastMs = 20;   // 0x100
constexpr uint32_t kPeriodRpmDetailMs = 100;   // 0x101
constexpr uint32_t kPeriodFluidsMs = 50;       // 0x102
constexpr uint32_t kPeriodTempsMs = 200;       // 0x103
constexpr uint32_t kPeriodSlowMs = 500;        // 0x104
constexpr uint32_t kPeriodTemps2Ms = 200;      // 0x105
constexpr uint32_t kPeriodSupplyMs = 500;      // 0x108
constexpr uint32_t kPeriodGpsStatusMs = 200;   // 0x301
constexpr uint32_t kPeriodSecurityMs = 200;    // 0x310
constexpr uint32_t kPeriodKnockMs = 50;        // 0x110

struct SigInfo {
  const char* name;
  uint32_t period_ms;
  uint8_t node;
  bool stale_is_normal;
};

constexpr SigInfo kSigInfo[kSigCount] = {
    {"RPM", kPeriodEngineFastMs, p914::kNodeEngine, false},
    {"THROTTLE", kPeriodEngineFastMs, p914::kNodeEngine, false},
    {"MAP", kPeriodEngineFastMs, p914::kNodeEngine, false},
    {"OIL PRESSURE", kPeriodFluidsMs, p914::kNodeEngine, false},
    {"FUEL PRESSURE", kPeriodFluidsMs, p914::kNodeEngine, false},
    {"AFR", kPeriodFluidsMs, p914::kNodeEngine, false},
    {"CHT CYL 1-2", kPeriodTempsMs, p914::kNodeEngine, false},
    {"CHT CYL 3-4", kPeriodTempsMs, p914::kNodeEngine, false},
    {"EGT CYL 1-2", kPeriodTempsMs, p914::kNodeEngine, false},
    {"BATTERY", kPeriodSlowMs, p914::kNodeEngine, false},
    {"FUEL LEVEL", kPeriodSlowMs, p914::kNodeEngine, false},
    {"OIL TEMP", kPeriodSlowMs, p914::kNodeEngine, false},
    {"TRANS TEMP", kPeriodTemps2Ms, p914::kNodeEngine, false},
    {"EGT CYL 3-4", kPeriodTemps2Ms, p914::kNodeEngine, false},
    {"KNOCK 1-2", kPeriodKnockMs, p914::kNodeKnock, true},
    {"KNOCK 3-4", kPeriodKnockMs, p914::kNodeKnock, true},
};

constexpr size_t idx(Sig s) { return static_cast<size_t>(s); }

}  // namespace

const char* sigName(Sig s) { return idx(s) < kSigCount ? kSigInfo[idx(s)].name : "?"; }

uint8_t sigNode(Sig s) {
  return idx(s) < kSigCount ? kSigInfo[idx(s)].node : p914::kNodeEngine;
}

bool sigStaleIsNormal(Sig s) { return idx(s) < kSigCount && kSigInfo[idx(s)].stale_is_normal; }

DashStore::DashStore(const StoreConfig& cfg) : cfg_(cfg) {}

void DashStore::begin(int64_t now_us) { begin_us_ = now_us; }

void DashStore::put(Sig s, float value, bool available, SignalState state, int64_t now_us) {
  Slot& slot = sig_[idx(s)];
  slot.rx_us = now_us;
  slot.seen = true;
  // A value the sender says is OK but sends as "not available" is treated as
  // stale: a sentinel must never be shown as a reading.
  if (state == SignalState::kOk && !available) state = SignalState::kStale;
  slot.state = state;
  slot.value = (available && (state == SignalState::kOk || state == SignalState::kFault))
                   ? value
                   : NAN;
}

bool DashStore::onFrame(const p914::CanFrame& f, int64_t now_us) {
  using p914::kNaI16;
  using p914::kNaU16;

  p914::EngineFast ef;
  if (p914::decodeEngineFast(f, ef)) {
    put(Sig::kRpm, static_cast<float>(ef.rpm), ef.rpm != kNaU16, ef.rpm_state, now_us);
    put(Sig::kTps, ef.tps_x10 / 10.0f, ef.tps_x10 != kNaU16, ef.tps_state, now_us);
    put(Sig::kMap, ef.map_kpa_x10 / 10.0f, ef.map_kpa_x10 != kNaU16, ef.map_state, now_us);
    return true;
  }
  p914::RpmDetail rd;
  if (p914::decodeRpmDetail(f, rd)) {
    rpm_detail_ = rd;
    rpm_detail_rx_us_ = now_us;
    rpm_detail_seen_ = true;
    return true;
  }
  p914::Fluids fl;
  if (p914::decodeFluids(f, fl)) {
    put(Sig::kOil, fl.oil_psi_x10 / 10.0f, fl.oil_psi_x10 != kNaU16, fl.oil_state, now_us);
    put(Sig::kFuelPress, fl.fuel_psi_x10 / 10.0f, fl.fuel_psi_x10 != kNaU16, fl.fuel_state,
        now_us);
    put(Sig::kAfr, fl.afr_x100 / 100.0f, fl.afr_x100 != kNaU16, fl.afr_state, now_us);
    return true;
  }
  p914::Temps t;
  if (p914::decodeTemps(f, t)) {
    put(Sig::kCht1, static_cast<float>(t.cht1_c), t.cht1_c != kNaI16, t.cht1_state, now_us);
    put(Sig::kCht2, static_cast<float>(t.cht2_c), t.cht2_c != kNaI16, t.cht2_state, now_us);
    put(Sig::kEgt1, static_cast<float>(t.egt1_c), t.egt1_c != kNaI16, t.egt1_state, now_us);
    return true;
  }
  p914::Temps2 t2;
  if (p914::decodeTemps2(f, t2)) {
    put(Sig::kEgt2, static_cast<float>(t2.egt2_c), t2.egt2_c != kNaI16, t2.egt2_state, now_us);
    put(Sig::kTransTemp, t2.trans_temp_c_x10 / 10.0f, t2.trans_temp_c_x10 != kNaI16,
        t2.trans_temp_state, now_us);
    return true;
  }
  p914::Slow sl;
  if (p914::decodeSlow(f, sl)) {
    put(Sig::kBatt, sl.batt_mv / 1000.0f, sl.batt_mv != kNaU16, sl.batt_state, now_us);
    put(Sig::kFuelLevel, sl.fuel_lvl_x10 / 10.0f, sl.fuel_lvl_x10 != kNaU16, sl.fuel_state,
        now_us);
    put(Sig::kOilTemp, sl.oil_temp_c_x10 / 10.0f, sl.oil_temp_c_x10 != kNaI16,
        sl.oil_temp_state, now_us);
    return true;
  }
  p914::Supply sup;
  if (p914::decodeSupply(f, sup)) {
    supply_ = sup;
    supply_rx_us_ = now_us;
    supply_seen_ = true;
    return true;
  }
  p914::GpsStatus gs;
  if (p914::decodeGpsStatus(f, gs)) {
    gps_ = gs;
    gps_rx_us_ = now_us;
    gps_seen_ = true;
    return true;
  }
  p914::SecurityFrame sec;
  if (p914::decodeSecurity(f, sec)) {
    security_ = sec;
    security_rx_us_ = now_us;
    security_seen_ = true;
    return true;
  }
  p914::Knock k;
  if (p914::decodeKnock(f, k)) {
    // A ratio of 0xFF with state OK means "listening, no spark in this
    // 50 ms" (common at idle): keep the state, with no value.
    const auto ratio = [](uint8_t x10) {
      return x10 == p914::kNaU8 ? NAN : x10 / 10.0f;
    };
    put(Sig::kKnock1, ratio(k.ratio1_x10), true, k.bank1_state, now_us);
    put(Sig::kKnock2, ratio(k.ratio2_x10), true, k.bank2_state, now_us);
    // Event counters: count the difference unless frames were missed for
    // longer than the stale time (Node E may have restarted at 0).
    const bool continuous = knock_seen_ && fresh(knock_rx_us_, kPeriodKnockMs, now_us);
    const uint8_t old_counts[kKnockBanks] = {knock_.events1, knock_.events2};
    const uint8_t new_counts[kKnockBanks] = {k.events1, k.events2};
    for (size_t b = 0; b < kKnockBanks; ++b) {
      const uint8_t delta = static_cast<uint8_t>(new_counts[b] - old_counts[b]);
      if (continuous && delta > 0) {
        knock_events_[b] += delta;
        knock_last_event_us_[b] = now_us;
      }
    }
    knock_ = k;
    knock_rx_us_ = now_us;
    knock_seen_ = true;
    return true;
  }
  uint8_t node = 0;
  p914::Heartbeat hb;
  if (p914::decodeHeartbeat(f, node, hb) && node <= p914::kNodeMax) {
    node_[node].hb = hb;
    node_[node].rx_us = now_us;
    node_[node].seen = true;
    return true;
  }
  return false;
}

bool DashStore::fresh(int64_t rx_us, uint32_t period_ms, int64_t now_us) const {
  const int64_t max_age_us = static_cast<int64_t>(period_ms) * cfg_.stale_periods * 1000;
  return now_us - rx_us <= max_age_us;
}

Reading DashStore::read(Sig s, int64_t now_us) const {
  Reading r;
  if (idx(s) >= kSigCount) return r;
  const Slot& slot = sig_[idx(s)];
  r.value = NAN;
  if (!slot.seen || slot.state == SignalState::kNotFitted) return r;  // not fitted
  if (nodeLost(sigNode(s), now_us) || !fresh(slot.rx_us, kSigInfo[idx(s)].period_ms, now_us)) {
    r.state = SignalState::kStale;
    return r;
  }
  r.state = slot.state;
  r.value = slot.value;
  return r;
}

bool DashStore::fitted(Sig s) const {
  if (idx(s) >= kSigCount) return false;
  const Slot& slot = sig_[idx(s)];
  return slot.seen && slot.state != SignalState::kNotFitted;
}

bool DashStore::nodeFitted(uint8_t node) const {
  return node <= p914::kNodeMax && (cfg_.fitted_nodes & (1u << node)) != 0;
}

bool DashStore::nodeOnline(uint8_t node, int64_t now_us) const {
  if (node > p914::kNodeMax || !node_[node].seen) return false;
  return now_us - node_[node].rx_us <= static_cast<int64_t>(cfg_.node_timeout_ms) * 1000;
}

bool DashStore::nodeLost(uint8_t node, int64_t now_us) const {
  if (!nodeFitted(node) || nodeOnline(node, now_us)) return false;
  if (node_[node].seen) return true;
  // Never heard: allow the start-up grace period first.
  return now_us - begin_us_ > static_cast<int64_t>(cfg_.node_timeout_ms) * 1000;
}

bool DashStore::protocolMismatch(uint8_t node) const {
  return node <= p914::kNodeMax && node_[node].seen &&
         node_[node].hb.protocol_version != p914::kProtocolVersion;
}

const p914::Heartbeat& DashStore::heartbeat(uint8_t node) const {
  return node_[node <= p914::kNodeMax ? node : 0].hb;
}

bool DashStore::heartbeatSeen(uint8_t node) const {
  return node <= p914::kNodeMax && node_[node].seen;
}

bool DashStore::engineRunning(int64_t now_us) const {
  const Reading rpm = read(Sig::kRpm, now_us);
  // Node A sends a reading over its plausible limit as a fault and keeps the
  // value: the engine is certainly turning then, so the oil watch stays on.
  if ((rpm.state != SignalState::kOk && rpm.state != SignalState::kFault) || !(rpm.value > 0.0f)) {
    return false;
  }
  const bool detail_fresh =
      rpm_detail_seen_ && fresh(rpm_detail_rx_us_, kPeriodRpmDetailMs, now_us);
  return !(detail_fresh && (rpm_detail_.bits & p914::rpm_bits::kEngineStopped) != 0);
}

bool DashStore::senderNotReady(Sig s, int64_t now_us) const {
  if (idx(s) >= kSigCount) return false;
  const Slot& slot = sig_[idx(s)];
  return slot.seen && slot.state == SignalState::kStale && !nodeLost(sigNode(s), now_us) &&
         fresh(slot.rx_us, kSigInfo[idx(s)].period_ms, now_us);
}

p914::KnockLevel DashStore::knockLevel(int64_t now_us) const {
  if (!knock_seen_ || nodeLost(p914::kNodeKnock, now_us) ||
      !fresh(knock_rx_us_, kPeriodKnockMs, now_us)) {
    return p914::KnockLevel::kUnknown;
  }
  return knock_.level;
}

float DashStore::knockThreshold(int64_t now_us) const {
  if (!knock_seen_ || knock_.threshold_x10 == p914::kNaU8 || knock_.threshold_x10 == 0 ||
      nodeLost(p914::kNodeKnock, now_us) || !fresh(knock_rx_us_, kPeriodKnockMs, now_us)) {
    return NAN;
  }
  return knock_.threshold_x10 / 10.0f;
}

uint32_t DashStore::knockEvents(size_t bank) const {
  return bank < kKnockBanks ? knock_events_[bank] : 0;
}

int64_t DashStore::knockLastEventUs(size_t bank) const {
  return bank < kKnockBanks ? knock_last_event_us_[bank] : -1;
}

Reading DashStore::supplyReading(float value, bool available, SignalState state,
                                 int64_t now_us) const {
  Reading r;
  r.value = NAN;
  if (!supply_seen_ || state == SignalState::kNotFitted) return r;  // not fitted
  if (nodeLost(p914::kNodeEngine, now_us) || !fresh(supply_rx_us_, kPeriodSupplyMs, now_us) ||
      (state == SignalState::kOk && !available)) {
    r.state = SignalState::kStale;
    return r;
  }
  r.state = state;
  if (available && state != SignalState::kStale) r.value = value;
  return r;
}

Reading DashStore::supplyVolts(int64_t now_us) const {
  return supplyReading(supply_.supply_mv / 1000.0f, supply_.supply_mv != p914::kNaU16,
                       supply_.volts_state, now_us);
}

Reading DashStore::supplyAmps(int64_t now_us) const {
  return supplyReading(supply_.current_ma / 1000.0f, supply_.current_ma != p914::kNaI16,
                       supply_.amps_state, now_us);
}

bool DashStore::gpsStatusFresh(int64_t now_us) const {
  return gps_seen_ && !nodeLost(p914::kNodeGps, now_us) &&
         fresh(gps_rx_us_, kPeriodGpsStatusMs, now_us);
}

bool DashStore::securityFresh(int64_t now_us) const {
  return security_seen_ && !nodeLost(p914::kNodeSecurity, now_us) &&
         fresh(security_rx_us_, kPeriodSecurityMs, now_us);
}

}  // namespace dash
