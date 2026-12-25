#include "signal_store.h"

#include "config.h"

namespace {

struct SignalInfo {
  SignalId id;
  const char* name;
  uint32_t max_age_ms;
};

// One row per SignalId, in enum order (checked below).
constexpr SignalInfo kSignalInfo[] = {
    {SignalId::kRpm, "rpm", cfg::kSignalMaxAgeFastMs},
    {SignalId::kTps, "tps", cfg::kSignalMaxAgeFastMs},
    {SignalId::kMap, "map", cfg::kSignalMaxAgeFastMs},
    {SignalId::kRpmRaw, "rpm_raw", cfg::kSignalMaxAgeFastMs},
    {SignalId::kRpmPeriodUs, "rpm_period_us", cfg::kSignalMaxAgeFastMs},
    {SignalId::kRpmBits, "rpm_bits", cfg::kSignalMaxAgeFastMs},
    {SignalId::kRpmGlitches, "rpm_glitches", cfg::kSignalMaxAgeFastMs},
    {SignalId::kOilPressure, "oil_psi", cfg::kSignalMaxAgeMediumMs},
    {SignalId::kFuelPressure, "fuel_psi", cfg::kSignalMaxAgeMediumMs},
    {SignalId::kAfr, "afr", cfg::kSignalMaxAgeMediumMs},
    {SignalId::kCht1, "cht1_c", cfg::kSignalMaxAgeSlowMs},
    {SignalId::kCht2, "cht2_c", cfg::kSignalMaxAgeSlowMs},
    {SignalId::kEgt1, "egt1_c", cfg::kSignalMaxAgeSlowMs},
    {SignalId::kBatteryMv, "batt_mv", cfg::kSignalMaxAgeVerySlowMs},
    {SignalId::kFuelLevel, "fuel_lvl", cfg::kSignalMaxAgeVerySlowMs},
    {SignalId::kOilTemp, "oil_temp_c", cfg::kSignalMaxAgeVerySlowMs},
    {SignalId::kEgt2, "egt2_c", cfg::kSignalMaxAgeSlowMs},
    {SignalId::kTransTemp, "trans_temp_c", cfg::kSignalMaxAgeVerySlowMs},
    {SignalId::kBaroHpa, "baro_hpa", cfg::kSignalMaxAgeAirMs},
    {SignalId::kAirTempC, "air_temp_c", cfg::kSignalMaxAgeAirMs},
    {SignalId::kHumidityPct, "humidity_pct", cfg::kSignalMaxAgeAirMs},
    {SignalId::kFeedMv, "feed_12v_mv", cfg::kSignalMaxAgeVerySlowMs},
    {SignalId::kFeedMa, "feed_12v_ma", cfg::kSignalMaxAgeVerySlowMs},
    {SignalId::kSensorSupplyMv, "supply_5v_mv", cfg::kSignalMaxAgeSupplyMs},
    {SignalId::kCht1ColdJunction, "cht1_cj_c", cfg::kSignalMaxAgeSlowMs},
    {SignalId::kCht2ColdJunction, "cht2_cj_c", cfg::kSignalMaxAgeSlowMs},
    {SignalId::kEgt1ColdJunction, "egt1_cj_c", cfg::kSignalMaxAgeSlowMs},
    {SignalId::kEgt2ColdJunction, "egt2_cj_c", cfg::kSignalMaxAgeSlowMs},
    {SignalId::kCht1ChipFaults, "cht1_chip_faults", cfg::kSignalMaxAgeSlowMs},
    {SignalId::kCht2ChipFaults, "cht2_chip_faults", cfg::kSignalMaxAgeSlowMs},
    {SignalId::kEgt1ChipFaults, "egt1_chip_faults", cfg::kSignalMaxAgeSlowMs},
    {SignalId::kEgt2ChipFaults, "egt2_chip_faults", cfg::kSignalMaxAgeSlowMs},
    {SignalId::kCht1BadReads, "cht1_bad_reads", cfg::kSignalMaxAgeSlowMs},
    {SignalId::kCht2BadReads, "cht2_bad_reads", cfg::kSignalMaxAgeSlowMs},
    {SignalId::kEgt1BadReads, "egt1_bad_reads", cfg::kSignalMaxAgeSlowMs},
    {SignalId::kEgt2BadReads, "egt2_bad_reads", cfg::kSignalMaxAgeSlowMs},
    {SignalId::kUptimeS, "uptime_s", cfg::kSignalMaxAgeHealthMs},
    {SignalId::kNodeState, "node_state", cfg::kSignalMaxAgeHealthMs},
    {SignalId::kNodeFaults, "node_faults", cfg::kSignalMaxAgeHealthMs},
    {SignalId::kResetReason, "reset_reason", cfg::kSignalMaxAgeHealthMs},
    {SignalId::kBootCount, "boot_count", cfg::kSignalMaxAgeHealthMs},
    {SignalId::kFreeHeapKib, "free_heap_kib", cfg::kSignalMaxAgeHealthMs},
    {SignalId::kFreePsramKib, "free_psram_kib", cfg::kSignalMaxAgeHealthMs},
    {SignalId::kLoggerState, "logger_state", cfg::kSignalMaxAgeHealthMs},
    {SignalId::kGarageWifi, "garage_wifi", cfg::kSignalMaxAgeHealthMs},
    {SignalId::kBoardVerdict, "board_verdict", cfg::kSignalMaxAgeHealthMs},
    {SignalId::kBoardFailMask, "board_fail_mask", cfg::kSignalMaxAgeHealthMs},
    {SignalId::kBoardWarnMask, "board_warn_mask", cfg::kSignalMaxAgeHealthMs},
    {SignalId::kResetStreak, "reset_streak", cfg::kSignalMaxAgeHealthMs},
    {SignalId::kBringUpVersion, "bringup_version", cfg::kSignalMaxAgeHealthMs},
};

static_assert(sizeof(kSignalInfo) / sizeof(kSignalInfo[0]) == kSignalCount,
              "kSignalInfo needs exactly one row per SignalId");

constexpr bool infoInEnumOrder() {
  for (size_t i = 0; i < kSignalCount; ++i) {
    if (static_cast<size_t>(kSignalInfo[i].id) != i) return false;
  }
  return true;
}
static_assert(infoInEnumOrder(), "kSignalInfo rows must follow SignalId order");

size_t indexOf(SignalId id) { return static_cast<size_t>(id); }

}  // namespace

void SignalStore::set(SignalId id, float value, p914::SignalState state, int64_t now_us) {
  const size_t i = indexOf(id);
  if (i >= kSignalCount) return;
  Slot& s = slots_[i];
  s.value = value;
  s.state = state;
  s.t_us = now_us;
  s.written = true;
}

SignalReading SignalStore::get(SignalId id, int64_t now_us) const {
  SignalReading r;
  const size_t i = indexOf(id);
  if (i >= kSignalCount || !slots_[i].written) return r;  // not fitted

  const Slot& s = slots_[i];
  r.value = s.value;
  r.t_us = s.t_us;
  r.state = s.state;
  if (s.state != p914::SignalState::kNotFitted && now_us - s.t_us > maxAgeUs(id)) {
    r.state = p914::SignalState::kStale;
  }
  return r;
}

int64_t SignalStore::maxAgeUs(SignalId id) {
  const size_t i = indexOf(id);
  if (i >= kSignalCount) return 0;
  return static_cast<int64_t>(kSignalInfo[i].max_age_ms) * 1000;
}

const char* SignalStore::name(SignalId id) {
  const size_t i = indexOf(id);
  return i < kSignalCount ? kSignalInfo[i].name : "?";
}
