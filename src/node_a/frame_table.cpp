#include "frame_table.h"

#include "config.h"
#include "settings.h"
#include "thermo_channels.h"

#include <fuel_blend.h>
#include <thermo_math.h>

namespace frame_table {
namespace {

using p914::SignalState;

// A value goes on the bus when it is OK, or faulted (kept for diagnostics;
// the status bits say it is faulted). Stale and not-fitted values send the
// not-available sentinel.
bool hasValue(const SignalReading& r) {
  return r.state == SignalState::kOk || r.state == SignalState::kFault;
}

uint16_t u16Of(const SignalReading& r, float scale) {
  return hasValue(r) ? p914::encodeU16(r.value, scale) : p914::kNaU16;
}

uint8_t u8Of(const SignalReading& r, uint8_t na) {
  if (!hasValue(r) || !(r.value >= 0.0f)) return na;
  return r.value >= 255.0f ? 255u : static_cast<uint8_t>(r.value);
}

void packEngineFast(const SignalStore& s, int64_t now_us, uint8_t seq, p914::CanFrame& out) {
  const SignalReading rpm = s.get(SignalId::kRpm, now_us);
  const SignalReading tps = s.get(SignalId::kTps, now_us);
  const SignalReading map = s.get(SignalId::kMap, now_us);
  p914::EngineFast f;
  f.rpm = u16Of(rpm, 1.0f);
  f.tps_x10 = u16Of(tps, 10.0f);
  f.map_kpa_x10 = u16Of(map, 10.0f);
  f.rpm_state = rpm.state;
  f.tps_state = tps.state;
  f.map_state = map.state;
  f.seq = seq;
  p914::packEngineFast(f, out);
}

void packRpmDetail(const SignalStore& s, int64_t now_us, uint8_t seq, p914::CanFrame& out) {
  p914::RpmDetail f;
  f.rpm_raw = u16Of(s.get(SignalId::kRpmRaw, now_us), 1.0f);
  f.period_us_div10 = u16Of(s.get(SignalId::kRpmPeriodUs, now_us), 0.1f);
  f.bits = u8Of(s.get(SignalId::kRpmBits, now_us), 0);
  f.glitches = u8Of(s.get(SignalId::kRpmGlitches, now_us), p914::kNaU8);
  f.seq = seq;
  p914::packRpmDetail(f, out);
}

void packFluids(const SignalStore& s, int64_t now_us, uint8_t seq, p914::CanFrame& out) {
  const SignalReading oil = s.get(SignalId::kOilPressure, now_us);
  const SignalReading fuel = s.get(SignalId::kFuelPressure, now_us);
  const SignalReading afr = s.get(SignalId::kAfr, now_us);
  p914::Fluids f;
  f.oil_psi_x10 = u16Of(oil, 10.0f);
  f.fuel_psi_x10 = u16Of(fuel, 10.0f);
  f.afr_x100 = u16Of(afr, 100.0f);
  f.oil_state = oil.state;
  f.fuel_state = fuel.state;
  f.afr_state = afr.state;
  f.seq = seq;
  p914::packFluids(f, out);
}

int16_t i16Of(const SignalReading& r, float scale) {
  return hasValue(r) ? p914::encodeI16(r.value, scale) : p914::kNaI16;
}

// Thermocouple faults carry no temperature (NaN), so they go out as 0x7FFF
// with the fault status.
void packTemps(const SignalStore& s, int64_t now_us, uint8_t seq, p914::CanFrame& out) {
  const SignalReading cht1 = s.get(SignalId::kCht1, now_us);
  const SignalReading cht2 = s.get(SignalId::kCht2, now_us);
  const SignalReading egt1 = s.get(SignalId::kEgt1, now_us);
  p914::Temps f;
  f.cht1_c = i16Of(cht1, 1.0f);
  f.cht2_c = i16Of(cht2, 1.0f);
  f.egt1_c = i16Of(egt1, 1.0f);
  f.cht1_state = cht1.state;
  f.cht2_state = cht2.state;
  f.egt1_state = egt1.state;
  f.seq = seq;
  p914::packTemps(f, out);
}

void packTemps2(const SignalStore& s, int64_t now_us, uint8_t seq, p914::CanFrame& out) {
  const SignalReading egt2 = s.get(SignalId::kEgt2, now_us);
  const SignalReading trans = s.get(SignalId::kTransTemp, now_us);
  p914::Temps2 f;
  f.egt2_c = i16Of(egt2, 1.0f);
  f.trans_temp_c_x10 = i16Of(trans, 10.0f);
  f.egt2_state = egt2.state;
  f.trans_temp_state = trans.state;
  f.seq = seq;
  p914::packTemps2(f, out);
}

void packSlow(const SignalStore& s, int64_t now_us, uint8_t seq, p914::CanFrame& out) {
  const SignalReading batt = s.get(SignalId::kBatteryMv, now_us);
  const SignalReading fuel = s.get(SignalId::kFuelLevel, now_us);
  const SignalReading oil_temp = s.get(SignalId::kOilTemp, now_us);
  p914::Slow f;
  f.batt_mv = u16Of(batt, 1.0f);
  f.fuel_lvl_x10 = u16Of(fuel, 10.0f);
  f.oil_temp_c_x10 = i16Of(oil_temp, 10.0f);
  f.batt_state = batt.state;
  f.fuel_state = fuel.state;
  f.oil_temp_state = oil_temp.state;
  f.seq = seq;
  p914::packSlow(f, out);
}

void packAir(const SignalStore& s, int64_t now_us, uint8_t seq, p914::CanFrame& out) {
  const SignalReading baro = s.get(SignalId::kBaroHpa, now_us);
  const SignalReading temp = s.get(SignalId::kAirTempC, now_us);
  const SignalReading hum = s.get(SignalId::kHumidityPct, now_us);
  p914::Air f;
  f.baro_hpa_x10 = u16Of(baro, 10.0f);
  f.air_temp_c_x10 = i16Of(temp, 10.0f);
  f.humidity_pct_x10 = u16Of(hum, 10.0f);
  f.baro_state = baro.state;
  f.temp_state = temp.state;
  f.humidity_state = hum.state;
  f.seq = seq;
  p914::packAir(f, out);
}

void packSupply(const SignalStore& s, int64_t now_us, uint8_t seq, p914::CanFrame& out) {
  const SignalReading volts = s.get(SignalId::kFeedMv, now_us);
  const SignalReading amps = s.get(SignalId::kFeedMa, now_us);
  p914::Supply f;
  f.supply_mv = u16Of(volts, 1.0f);
  f.current_ma = i16Of(amps, 1.0f);
  f.volts_state = volts.state;
  f.amps_state = amps.state;
  f.seq = seq;
  p914::packSupply(f, out);
}

// The blend lives in the settings, not the signal store.
void packFuel(const SignalStore&, int64_t, uint8_t seq, p914::CanFrame& out) {
  p914::packFuel(fuel::toFrame(settings::fuelBlend(), settings::fuelSet(), seq), out);
}

// The signal behind each p914::sensor_channel bit.
constexpr SignalId kChannelSignal[p914::sensor_channel::kCount] = {
    SignalId::kRpm,       SignalId::kTps,         SignalId::kMap,       SignalId::kOilPressure,
    SignalId::kFuelPressure, SignalId::kAfr,      SignalId::kCht1,      SignalId::kCht2,
    SignalId::kEgt1,      SignalId::kBatteryMv,   SignalId::kFuelLevel, SignalId::kOilTemp,
    SignalId::kSensorSupplyMv, SignalId::kTransTemp, SignalId::kEgt2,
};
static_assert(sizeof(kChannelSignal) / sizeof(kChannelSignal[0]) == p914::sensor_channel::kCount,
              "kChannelSignal needs one signal per sensor channel");

void packSensorSetup(const SignalStore& s, int64_t now_us, p914::CanFrame& out) {
  p914::SensorSetup f;
  f.installed_mask = settings::installedMask();
  for (uint8_t ch = 0; ch < p914::sensor_channel::kCount; ++ch) {
    const uint16_t bit = p914::sensor_channel::mask(ch);
    if ((f.installed_mask & bit) == 0) continue;
    const SignalState st = s.get(kChannelSignal[ch], now_us).state;
    if (st == SignalState::kFault) f.fault_mask = static_cast<uint16_t>(f.fault_mask | bit);
    // Installed but nothing fresh: silent, not ready, or no driver yet.
    if (st == SignalState::kStale || st == SignalState::kNotFitted) {
      f.stale_mask = static_cast<uint16_t>(f.stale_mask | bit);
    }
  }
  p914::packSensorSetup(f, out);
}

uint16_t maskOf(const SignalReading& r) {
  if (!hasValue(r) || !(r.value >= 0.0f) || r.value > 65535.0f) return 0;
  return static_cast<uint16_t>(r.value);
}

void packBoardCheck(const SignalStore& s, int64_t now_us, p914::CanFrame& out) {
  p914::BoardCheck b;
  b.verdict = static_cast<p914::BoardVerdict>(
      u8Of(s.get(SignalId::kBoardVerdict, now_us), static_cast<uint8_t>(p914::BoardVerdict::kNotRun)));
  b.fail_mask = maskOf(s.get(SignalId::kBoardFailMask, now_us));
  b.warn_mask = maskOf(s.get(SignalId::kBoardWarnMask, now_us));
  b.reset_streak = u8Of(s.get(SignalId::kResetStreak, now_us), p914::kNaU8);
  b.bringup_version = u8Of(s.get(SignalId::kBringUpVersion, now_us), 0);
  p914::packBoardCheck(b, out);
}

// One thermocouple channel's diagnostics record (0x1F0, index = channel).
void packThermoDiag(const SignalStore& s, int64_t now_us, size_t which, p914::CanFrame& out) {
  const ThermoChannelDef& def = kThermoChannels[which % kThermoChannelCount];
  p914::ThermoDiag d;
  d.channel = def.can_channel;
  const SignalReading temp = s.get(def.signal, now_us);
  if (temp.state == SignalState::kFault) {
    // Fault bits from the chip fault code; a fault with no chip fault is a
    // temperature outside the channel's plausible range.
    d.fault_flags = thermo::faultFlags(u8Of(s.get(def.chip_faults, now_us), 0));
    if (d.fault_flags == p914::fault::kNone) d.fault_flags = p914::fault::kOutOfRange;
  } else if (temp.state == SignalState::kStale && settings::installed(def.can_channel)) {
    d.fault_flags = p914::fault::kStale;
  }
  d.cold_junction_c_x10 = i16Of(s.get(def.cold_junction, now_us), 10.0f);
  d.chip_faults = u8Of(s.get(def.chip_faults, now_us), 0);
  const SignalReading bad = s.get(def.bad_reads, now_us);
  d.bad_reads = hasValue(bad) && bad.value >= 0.0f && bad.value <= 65535.0f
                    ? static_cast<uint16_t>(bad.value)
                    : 0;
  p914::packThermoDiag(d, out);
}

// 0x1F0 rotates over four slots, one record per frame: node health (index
// 0xFF), board check (0xFE), sensor setup (0xFD) and one thermocouple record
// (index 6, 7, 8, 14 in turn). So each of the first three repeats every 4 s and
// each thermocouple record every 16 s. `count` is the frame's send counter
// (it wraps at 256, which only shifts the thermocouple turn once).
void packNodeDiag(const SignalStore& s, int64_t now_us, uint8_t count, p914::CanFrame& out) {
  switch (count % 4u) {
    case 1: packBoardCheck(s, now_us, out); return;
    case 2: packSensorSetup(s, now_us, out); return;
    case 3: packThermoDiag(s, now_us, count / 4u, out); return;
    default: break;
  }
  p914::NodeHealth h;
  h.fault_flags = u8Of(s.get(SignalId::kNodeFaults, now_us), p914::fault::kNone);
  h.free_heap_kib = u16Of(s.get(SignalId::kFreeHeapKib, now_us), 1.0f);
  h.free_psram_kib = u16Of(s.get(SignalId::kFreePsramKib, now_us), 1.0f);
  h.logger_state = static_cast<p914::LoggerState>(
      u8Of(s.get(SignalId::kLoggerState, now_us), static_cast<uint8_t>(p914::LoggerState::kNotFitted)));
  h.wifi = u8Of(s.get(SignalId::kGarageWifi, now_us), 0);
  p914::packNodeHealth(h, out);
}

void packHeartbeat(const SignalStore& s, int64_t now_us, uint8_t, p914::CanFrame& out) {
  const SignalReading uptime = s.get(SignalId::kUptimeS, now_us);
  const SignalReading state = s.get(SignalId::kNodeState, now_us);
  p914::Heartbeat hb;
  // The heartbeat must always go out, so fall back to the clock if the
  // node-health source has not run yet.
  hb.uptime_s = hasValue(uptime) ? static_cast<uint32_t>(uptime.value)
                                 : static_cast<uint32_t>(now_us / 1000000);
  hb.node_state = hasValue(state) ? static_cast<p914::NodeState>(u8Of(state, 0))
                                  : p914::NodeState::kBooting;
  hb.reset_reason = u8Of(s.get(SignalId::kResetReason, now_us), p914::kNaU8);
  const SignalReading boots = s.get(SignalId::kBootCount, now_us);
  hb.node_specific =
      hasValue(boots) ? static_cast<uint8_t>(static_cast<uint32_t>(boots.value) & 0xFFu) : 0;
  p914::packHeartbeat(cfg::kNodeId, hb, out);
}

constexpr FrameDef kFrames[] = {
    {p914::kIdEngineFast, cfg::kFrameEngineFastPeriodMs, &packEngineFast, "engine_fast", false},
    {p914::kIdRpmDetail, cfg::kFrameRpmDetailPeriodMs, &packRpmDetail, "rpm_detail", false},
    {p914::kIdFluids, cfg::kFrameFluidsPeriodMs, &packFluids, "fluids", false},
    {p914::kIdTemps, cfg::kFrameTempsPeriodMs, &packTemps, "temps", false},
    {p914::kIdSlow, cfg::kFrameSlowPeriodMs, &packSlow, "slow", false},
    {p914::kIdTemps2, cfg::kFrameTemps2PeriodMs, &packTemps2, "temps2", false},
    {p914::kIdAir, cfg::kFrameAirPeriodMs, &packAir, "air", false},
    {p914::kIdFuel, cfg::kFrameFuelPeriodMs, &packFuel, "fuel", false},
    {p914::kIdSupply, cfg::kFrameSupplyPeriodMs, &packSupply, "supply", false},
    {p914::kIdNodeADiag, cfg::kFrameNodeDiagPeriodMs, &packNodeDiag, "node_diag", true},
    {p914::heartbeatId(cfg::kNodeId), cfg::kHeartbeatIntervalMs, &packHeartbeat, "heartbeat", true},
};

constexpr size_t kFrameCount = sizeof(kFrames) / sizeof(kFrames[0]);
static_assert(kFrameCount <= FrameScheduler::kMaxFrames, "Raise FrameScheduler::kMaxFrames");

constexpr bool periodsValid() {
  for (const FrameDef& f : kFrames) {
    if (f.period_ms < cfg::kSensorTaskPeriodMs) return false;
  }
  return true;
}
static_assert(periodsValid(), "A frame period is shorter than the sensor task tick");

}  // namespace

size_t frameCount() { return kFrameCount; }
const FrameDef& frame(size_t index) { return kFrames[index < kFrameCount ? index : 0]; }

}  // namespace frame_table

void FrameScheduler::begin(int64_t now_us) {
  const size_t n = frame_table::frameCount();
  const int64_t tick_us = static_cast<int64_t>(cfg::kSensorTaskPeriodMs) * 1000;
  for (size_t i = 0; i < n && i < kMaxFrames; ++i) {
    next_due_us_[i] = now_us + static_cast<int64_t>(i) * tick_us;
    seq_[i] = 0;
  }
}

void FrameScheduler::requestNow(uint16_t id) {
  const size_t n = frame_table::frameCount();
  for (size_t i = 0; i < n && i < kMaxFrames; ++i) {
    if (frame_table::frame(i).id == id) next_due_us_[i] = 0;
  }
}

void FrameScheduler::run(int64_t now_us, const SignalStore& store, FrameSink sink) {
  // A new fuel blend goes out at once, not at the next 30 s tick.
  const uint32_t fuel_rev = settings::fuelRevision();
  if (fuel_rev != fuel_revision_seen_) {
    fuel_revision_seen_ = fuel_rev;
    requestNow(p914::kIdFuel);
  }
  const size_t n = frame_table::frameCount();
  for (size_t i = 0; i < n && i < kMaxFrames; ++i) {
    if (now_us < next_due_us_[i]) continue;
    const frame_table::FrameDef& def = frame_table::frame(i);
    if (diagnostics_only_ && !def.diagnostic) {
      next_due_us_[i] = now_us + static_cast<int64_t>(def.period_ms) * 1000;
      continue;
    }

    const int64_t period_us = static_cast<int64_t>(def.period_ms) * 1000;
    // Fixed grid to avoid drift; resync if we fell far behind.
    next_due_us_[i] += period_us;
    if (next_due_us_[i] <= now_us) next_due_us_[i] = now_us + period_us;

    p914::CanFrame frame;
    def.pack(store, now_us, seq_[i]++, frame);
    if (sink != nullptr && sink(frame)) {
      ++stats_.frames_sent;
    } else {
      ++stats_.frames_dropped;
    }
  }
}
