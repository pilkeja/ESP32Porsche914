#include "p914_can.h"

#include <cmath>

namespace p914 {
namespace {

void startFrame(uint16_t id, CanFrame& out) {
  out = CanFrame{};
  out.id = id;
  out.dlc = kFrameDlc;
}

bool matches(const CanFrame& f, uint16_t id) {
  return f.id == id && f.dlc == kFrameDlc && !f.extended && !f.rtr;
}

}  // namespace

const char* stateName(SignalState s) {
  switch (s) {
    case SignalState::kOk: return "ok";
    case SignalState::kStale: return "stale";
    case SignalState::kFault: return "fault";
    case SignalState::kNotFitted: return "n/f";
  }
  return "?";
}

uint16_t encodeU16(float value, float scale) {
  const float scaled = value * scale;
  if (!std::isfinite(scaled)) return kNaU16;
  if (scaled <= 0.0f) return 0;
  constexpr float kMax = static_cast<float>(kNaU16 - 1);
  if (scaled >= kMax) return static_cast<uint16_t>(kNaU16 - 1);
  return static_cast<uint16_t>(std::lround(scaled));
}

int16_t encodeI16(float value, float scale) {
  const float scaled = value * scale;
  if (!std::isfinite(scaled)) return kNaI16;
  constexpr float kMin = -32768.0f;
  constexpr float kMax = static_cast<float>(kNaI16 - 1);
  if (scaled <= kMin) return static_cast<int16_t>(-32768);
  if (scaled >= kMax) return static_cast<int16_t>(kNaI16 - 1);
  return static_cast<int16_t>(std::lround(scaled));
}

// ---------------------------------------------------------------------------
// 0x100
// ---------------------------------------------------------------------------
void packEngineFast(const EngineFast& in, CanFrame& out) {
  startFrame(kIdEngineFast, out);
  putU16(&out.data[0], in.rpm);
  putU16(&out.data[2], in.tps_x10);
  putU16(&out.data[4], in.map_kpa_x10);
  out.data[6] = statusByte(in.rpm_state, in.tps_state, in.map_state);
  out.data[7] = in.seq;
}

bool decodeEngineFast(const CanFrame& in, EngineFast& out) {
  if (!matches(in, kIdEngineFast)) return false;
  out.rpm = getU16(&in.data[0]);
  out.tps_x10 = getU16(&in.data[2]);
  out.map_kpa_x10 = getU16(&in.data[4]);
  out.rpm_state = statusAt(in.data[6], 0);
  out.tps_state = statusAt(in.data[6], 1);
  out.map_state = statusAt(in.data[6], 2);
  out.seq = in.data[7];
  return true;
}

// ---------------------------------------------------------------------------
// 0x101
// ---------------------------------------------------------------------------
void packRpmDetail(const RpmDetail& in, CanFrame& out) {
  startFrame(kIdRpmDetail, out);
  putU16(&out.data[0], in.rpm_raw);
  putU16(&out.data[2], in.period_us_div10);
  out.data[4] = in.bits;
  out.data[5] = in.glitches;
  out.data[6] = 0;  // reserved
  out.data[7] = in.seq;
}

bool decodeRpmDetail(const CanFrame& in, RpmDetail& out) {
  if (!matches(in, kIdRpmDetail)) return false;
  out.rpm_raw = getU16(&in.data[0]);
  out.period_us_div10 = getU16(&in.data[2]);
  out.bits = in.data[4];
  out.glitches = in.data[5];
  out.seq = in.data[7];
  return true;
}

// ---------------------------------------------------------------------------
// 0x102
// ---------------------------------------------------------------------------
void packFluids(const Fluids& in, CanFrame& out) {
  startFrame(kIdFluids, out);
  putU16(&out.data[0], in.oil_psi_x10);
  putU16(&out.data[2], in.fuel_psi_x10);
  putU16(&out.data[4], in.afr_x100);
  out.data[6] = statusByte(in.oil_state, in.fuel_state, in.afr_state);
  out.data[7] = in.seq;
}

bool decodeFluids(const CanFrame& in, Fluids& out) {
  if (!matches(in, kIdFluids)) return false;
  out.oil_psi_x10 = getU16(&in.data[0]);
  out.fuel_psi_x10 = getU16(&in.data[2]);
  out.afr_x100 = getU16(&in.data[4]);
  out.oil_state = statusAt(in.data[6], 0);
  out.fuel_state = statusAt(in.data[6], 1);
  out.afr_state = statusAt(in.data[6], 2);
  out.seq = in.data[7];
  return true;
}

// ---------------------------------------------------------------------------
// 0x103
// ---------------------------------------------------------------------------
void packTemps(const Temps& in, CanFrame& out) {
  startFrame(kIdTemps, out);
  putI16(&out.data[0], in.cht1_c);
  putI16(&out.data[2], in.cht2_c);
  putI16(&out.data[4], in.egt1_c);
  out.data[6] = statusByte(in.cht1_state, in.cht2_state, in.egt1_state);
  out.data[7] = in.seq;
}

bool decodeTemps(const CanFrame& in, Temps& out) {
  if (!matches(in, kIdTemps)) return false;
  out.cht1_c = getI16(&in.data[0]);
  out.cht2_c = getI16(&in.data[2]);
  out.egt1_c = getI16(&in.data[4]);
  out.cht1_state = statusAt(in.data[6], 0);
  out.cht2_state = statusAt(in.data[6], 1);
  out.egt1_state = statusAt(in.data[6], 2);
  out.seq = in.data[7];
  return true;
}

// ---------------------------------------------------------------------------
// 0x105
// ---------------------------------------------------------------------------
void packTemps2(const Temps2& in, CanFrame& out) {
  startFrame(kIdTemps2, out);
  putI16(&out.data[0], in.egt2_c);
  putI16(&out.data[2], in.trans_temp_c_x10);
  putU16(&out.data[4], kNaU16);  // reserved
  out.data[6] = statusByte(in.egt2_state, in.trans_temp_state);
  out.data[7] = in.seq;
}

bool decodeTemps2(const CanFrame& in, Temps2& out) {
  if (!matches(in, kIdTemps2)) return false;
  out.egt2_c = getI16(&in.data[0]);
  out.trans_temp_c_x10 = getI16(&in.data[2]);
  out.egt2_state = statusAt(in.data[6], 0);
  out.trans_temp_state = statusAt(in.data[6], 1);
  out.seq = in.data[7];
  return true;
}

// ---------------------------------------------------------------------------
// 0x106 and 0x107
// ---------------------------------------------------------------------------
void packAir(const Air& in, CanFrame& out) {
  startFrame(kIdAir, out);
  putU16(&out.data[0], in.baro_hpa_x10);
  putI16(&out.data[2], in.air_temp_c_x10);
  putU16(&out.data[4], in.humidity_pct_x10);
  out.data[6] = statusByte(in.baro_state, in.temp_state, in.humidity_state);
  out.data[7] = in.seq;
}

bool decodeAir(const CanFrame& in, Air& out) {
  if (!matches(in, kIdAir)) return false;
  out.baro_hpa_x10 = getU16(&in.data[0]);
  out.air_temp_c_x10 = getI16(&in.data[2]);
  out.humidity_pct_x10 = getU16(&in.data[4]);
  out.baro_state = statusAt(in.data[6], 0);
  out.temp_state = statusAt(in.data[6], 1);
  out.humidity_state = statusAt(in.data[6], 2);
  out.seq = in.data[7];
  return true;
}

void packShiftLight(const ShiftLightState& in, CanFrame& out) {
  startFrame(kIdShiftLight, out);
  uint8_t flags = 0;
  if (in.enabled) flags |= shift_flags::kEnabled;
  if (in.alert_override) flags |= shift_flags::kAlertOverride;
  if (in.alert_red) flags |= shift_flags::kAlertRed;
  out.data[0] = flags;
  out.data[1] = in.brightness_pct;
  out.data[7] = in.seq;  // bytes 2-6 stay 0 (reserved)
}

bool decodeShiftLight(const CanFrame& in, ShiftLightState& out) {
  if (!matches(in, kIdShiftLight)) return false;
  out.enabled = (in.data[0] & shift_flags::kEnabled) != 0;
  out.alert_override = (in.data[0] & shift_flags::kAlertOverride) != 0;
  out.alert_red = (in.data[0] & shift_flags::kAlertRed) != 0;
  out.brightness_pct = in.data[1];
  out.seq = in.data[7];
  return true;
}

// ---------------------------------------------------------------------------
// 0x401, 0x402: same layout, different units
// ---------------------------------------------------------------------------
static void packMotion(uint16_t id, const MotionAxes& in, CanFrame& out) {
  startFrame(id, out);
  putI16(&out.data[0], in.x);
  putI16(&out.data[2], in.y);
  putI16(&out.data[4], in.z);
  out.data[6] = statusByte(in.state);
  out.data[7] = in.seq;
}

static bool decodeMotion(uint16_t id, const CanFrame& in, MotionAxes& out) {
  if (!matches(in, id)) return false;
  out.x = getI16(&in.data[0]);
  out.y = getI16(&in.data[2]);
  out.z = getI16(&in.data[4]);
  out.state = statusAt(in.data[6], 0);
  out.seq = in.data[7];
  return true;
}

void packAccel(const MotionAxes& in, CanFrame& out) { packMotion(kIdAccel, in, out); }
bool decodeAccel(const CanFrame& in, MotionAxes& out) { return decodeMotion(kIdAccel, in, out); }
void packGyro(const MotionAxes& in, CanFrame& out) { packMotion(kIdGyro, in, out); }
bool decodeGyro(const CanFrame& in, MotionAxes& out) { return decodeMotion(kIdGyro, in, out); }

void packFuel(const Fuel& in, CanFrame& out) {
  startFrame(kIdFuel, out);
  out.data[0] = in.fuel1_pct;
  out.data[1] = in.fuel1_octane;
  out.data[2] = in.fuel2_octane;
  putU16(&out.data[3], in.est_octane_x10);
  out.data[5] = 0;  // reserved
  out.data[6] = statusByte(in.state);
  out.data[7] = in.seq;
}

bool decodeFuel(const CanFrame& in, Fuel& out) {
  if (!matches(in, kIdFuel)) return false;
  out.fuel1_pct = in.data[0];
  out.fuel1_octane = in.data[1];
  out.fuel2_octane = in.data[2];
  out.est_octane_x10 = getU16(&in.data[3]);
  out.state = statusAt(in.data[6], 0);
  out.seq = in.data[7];
  return true;
}

// ---------------------------------------------------------------------------
// 0x108
// ---------------------------------------------------------------------------
void packSupply(const Supply& in, CanFrame& out) {
  startFrame(kIdSupply, out);
  putU16(&out.data[0], in.supply_mv);
  putI16(&out.data[2], in.current_ma);
  putU16(&out.data[4], kNaU16);  // reserved
  out.data[6] = statusByte(in.volts_state, in.amps_state);
  out.data[7] = in.seq;
}

bool decodeSupply(const CanFrame& in, Supply& out) {
  if (!matches(in, kIdSupply)) return false;
  out.supply_mv = getU16(&in.data[0]);
  out.current_ma = getI16(&in.data[2]);
  out.volts_state = statusAt(in.data[6], 0);
  out.amps_state = statusAt(in.data[6], 1);
  out.seq = in.data[7];
  return true;
}

// ---------------------------------------------------------------------------
// 0x104
// ---------------------------------------------------------------------------
void packSlow(const Slow& in, CanFrame& out) {
  startFrame(kIdSlow, out);
  putU16(&out.data[0], in.batt_mv);
  putU16(&out.data[2], in.fuel_lvl_x10);
  putI16(&out.data[4], in.oil_temp_c_x10);
  out.data[6] = statusByte(in.batt_state, in.fuel_state, in.oil_temp_state);
  out.data[7] = in.seq;
}

bool decodeSlow(const CanFrame& in, Slow& out) {
  if (!matches(in, kIdSlow)) return false;
  out.batt_mv = getU16(&in.data[0]);
  out.fuel_lvl_x10 = getU16(&in.data[2]);
  out.oil_temp_c_x10 = getI16(&in.data[4]);
  out.batt_state = statusAt(in.data[6], 0);
  out.fuel_state = statusAt(in.data[6], 1);
  out.oil_temp_state = statusAt(in.data[6], 2);
  out.seq = in.data[7];
  return true;
}

// ---------------------------------------------------------------------------
// 0x110 / 0x111 (Node E)
// ---------------------------------------------------------------------------
void packKnock(const Knock& in, CanFrame& out) {
  startFrame(kIdKnock, out);
  out.data[0] = in.ratio1_x10;
  out.data[1] = in.ratio2_x10;
  out.data[2] = in.events1;
  out.data[3] = in.events2;
  out.data[4] = static_cast<uint8_t>(in.level);
  out.data[5] = in.threshold_x10;
  out.data[6] = statusByte(in.bank1_state, in.bank2_state);
  out.data[7] = in.seq;
}

bool decodeKnock(const CanFrame& in, Knock& out) {
  if (!matches(in, kIdKnock)) return false;
  out.ratio1_x10 = in.data[0];
  out.ratio2_x10 = in.data[1];
  out.events1 = in.data[2];
  out.events2 = in.data[3];
  out.level = in.data[4] <= static_cast<uint8_t>(KnockLevel::kHeavy)
                  ? static_cast<KnockLevel>(in.data[4])
                  : KnockLevel::kUnknown;
  out.threshold_x10 = in.data[5];
  out.bank1_state = statusAt(in.data[6], 0);
  out.bank2_state = statusAt(in.data[6], 1);
  out.seq = in.data[7];
  return true;
}

void packKnockDetail(const KnockDetail& in, CanFrame& out) {
  startFrame(kIdKnockDetail, out);
  putU16(&out.data[0], in.background1);
  putU16(&out.data[2], in.background2);
  putU16(&out.data[4], in.rpm);
  out.data[6] = in.diag_bits;
  out.data[7] = in.seq;
}

bool decodeKnockDetail(const CanFrame& in, KnockDetail& out) {
  if (!matches(in, kIdKnockDetail)) return false;
  out.background1 = getU16(&in.data[0]);
  out.background2 = getU16(&in.data[2]);
  out.rpm = getU16(&in.data[4]);
  out.diag_bits = in.data[6];
  out.seq = in.data[7];
  return true;
}

// ---------------------------------------------------------------------------
// 0x301
// ---------------------------------------------------------------------------
void packTimeSync(const TimeSync& in, CanFrame& out) {
  startFrame(kIdTimeSync, out);
  putU32(&out.data[0], in.unix_s);
  putU16(&out.data[4], in.ms);
  out.data[6] = in.time_source;
  out.data[7] = in.seq;
}

bool decodeTimeSync(const CanFrame& in, TimeSync& out) {
  if (!matches(in, kIdTimeSync)) return false;
  out.unix_s = getU32(&in.data[0]);
  out.ms = getU16(&in.data[4]);
  out.time_source = in.data[6];
  out.seq = in.data[7];
  return true;
}

void packGpsPos(const GpsPos& in, CanFrame& out) {
  startFrame(kIdGpsPos, out);
  putU32(&out.data[0], static_cast<uint32_t>(in.lat_e7));
  putU32(&out.data[4], static_cast<uint32_t>(in.lon_e7));
}

bool decodeGpsPos(const CanFrame& in, GpsPos& out) {
  if (!matches(in, kIdGpsPos)) return false;
  out.lat_e7 = static_cast<int32_t>(getU32(&in.data[0]));
  out.lon_e7 = static_cast<int32_t>(getU32(&in.data[4]));
  return true;
}

void packGpsStatus(const GpsStatus& in, CanFrame& out) {
  startFrame(kIdGpsStatus, out);
  putU16(&out.data[0], in.speed_kph_x10);
  putU16(&out.data[2], in.heading_x10);
  out.data[4] = in.sats;
  out.data[5] = in.fix_type;
  out.data[6] = kNaU8;  // reserved
  out.data[7] = in.seq;
}

bool decodeGpsStatus(const CanFrame& in, GpsStatus& out) {
  if (!matches(in, kIdGpsStatus)) return false;
  out.speed_kph_x10 = getU16(&in.data[0]);
  out.heading_x10 = getU16(&in.data[2]);
  out.sats = in.data[4];
  out.fix_type = in.data[5];
  out.seq = in.data[7];
  return true;
}

void packSecurity(const SecurityFrame& in, CanFrame& out) {
  startFrame(kIdSecurity, out);
  out.data[0] = in.immobilizer_state;
  for (size_t i = 1; i < 7; ++i) out.data[i] = kNaU8;  // reserved
  out.data[7] = in.seq;
}

bool decodeSecurity(const CanFrame& in, SecurityFrame& out) {
  if (!matches(in, kIdSecurity)) return false;
  out.immobilizer_state = in.data[0];
  out.seq = in.data[7];
  return true;
}

// ---------------------------------------------------------------------------
// 0x1F0
// ---------------------------------------------------------------------------
void packDiag(const Diag& in, CanFrame& out) {
  startFrame(kIdNodeADiag, out);
  out.data[0] = in.index;
  out.data[1] = in.fault_flags;
  putU16(&out.data[2], in.raw);
  putU32(&out.data[4], in.detail);
}

bool decodeDiag(const CanFrame& in, Diag& out) {
  if (!matches(in, kIdNodeADiag)) return false;
  out.index = in.data[0];
  out.fault_flags = in.data[1];
  out.raw = getU16(&in.data[2]);
  out.detail = getU32(&in.data[4]);
  return true;
}

void packNodeHealth(const NodeHealth& in, CanFrame& out) {
  Diag d;
  d.index = kDiagIndexNodeHealth;
  d.fault_flags = in.fault_flags;
  d.raw = in.free_heap_kib;
  // detail bytes: [u16 free_psram_kib][u8 logger_state][u8 wifi]
  d.detail = static_cast<uint32_t>(in.free_psram_kib) |
             (static_cast<uint32_t>(static_cast<uint8_t>(in.logger_state)) << 16) |
             (static_cast<uint32_t>(in.wifi) << 24);
  packDiag(d, out);
}

bool decodeNodeHealth(const CanFrame& in, NodeHealth& out) {
  Diag d;
  if (!decodeDiag(in, d) || d.index != kDiagIndexNodeHealth) return false;
  out.fault_flags = d.fault_flags;
  out.free_heap_kib = d.raw;
  out.free_psram_kib = static_cast<uint16_t>(d.detail & 0xFFFFu);
  out.logger_state = static_cast<LoggerState>((d.detail >> 16) & 0xFFu);
  out.wifi = static_cast<uint8_t>(d.detail >> 24);
  return true;
}

void packBoardCheck(const BoardCheck& in, CanFrame& out) {
  Diag d;
  d.index = kDiagIndexBoardCheck;
  d.fault_flags = static_cast<uint8_t>(in.verdict);
  d.raw = in.fail_mask;
  // detail bytes: [u16 warn_mask][u8 reset_streak][u8 bringup_version]
  d.detail = static_cast<uint32_t>(in.warn_mask) |
             (static_cast<uint32_t>(in.reset_streak) << 16) |
             (static_cast<uint32_t>(in.bringup_version) << 24);
  packDiag(d, out);
}

bool decodeBoardCheck(const CanFrame& in, BoardCheck& out) {
  Diag d;
  if (!decodeDiag(in, d) || d.index != kDiagIndexBoardCheck) return false;
  out.verdict = static_cast<BoardVerdict>(d.fault_flags);
  out.fail_mask = d.raw;
  out.warn_mask = static_cast<uint16_t>(d.detail & 0xFFFFu);
  out.reset_streak = static_cast<uint8_t>((d.detail >> 16) & 0xFFu);
  out.bringup_version = static_cast<uint8_t>((d.detail >> 24) & 0xFFu);
  return true;
}

void packSensorSetup(const SensorSetup& in, CanFrame& out) {
  Diag d;
  d.index = kDiagIndexSensorSetup;
  d.fault_flags = 0;  // reserved
  d.raw = in.installed_mask;
  // detail bytes: [u16 fault_mask][u16 stale_mask]
  d.detail = static_cast<uint32_t>(in.fault_mask) | (static_cast<uint32_t>(in.stale_mask) << 16);
  packDiag(d, out);
}

bool decodeSensorSetup(const CanFrame& in, SensorSetup& out) {
  Diag d;
  if (!decodeDiag(in, d) || d.index != kDiagIndexSensorSetup) return false;
  out.installed_mask = d.raw;
  out.fault_mask = static_cast<uint16_t>(d.detail & 0xFFFFu);
  out.stale_mask = static_cast<uint16_t>((d.detail >> 16) & 0xFFFFu);
  return true;
}

void packThermoDiag(const ThermoDiag& in, CanFrame& out) {
  Diag d;
  d.index = in.channel;
  d.fault_flags = in.fault_flags;
  d.raw = static_cast<uint16_t>(in.cold_junction_c_x10);
  // detail bytes: [u8 chip_faults][u8 rsv = 0][u16 bad_reads]
  d.detail = static_cast<uint32_t>(in.chip_faults) | (static_cast<uint32_t>(in.bad_reads) << 16);
  packDiag(d, out);
}

const char* thermoChannelName(uint8_t channel) {
  switch (channel) {
    case sensor_channel::kCht1: return "CHT1";
    case sensor_channel::kCht2: return "CHT2";
    case sensor_channel::kEgt1: return "EGT1";
    case sensor_channel::kEgt2: return "EGT2";
    default: return "?";
  }
}

bool decodeThermoDiag(const CanFrame& in, ThermoDiag& out) {
  Diag d;
  if (!decodeDiag(in, d) || !isThermoDiagIndex(d.index)) return false;
  out.channel = d.index;
  out.fault_flags = d.fault_flags;
  out.cold_junction_c_x10 = static_cast<int16_t>(d.raw);
  out.chip_faults = static_cast<uint8_t>(d.detail & 0xFFu);
  out.bad_reads = static_cast<uint16_t>((d.detail >> 16) & 0xFFFFu);
  return true;
}

// ---------------------------------------------------------------------------
// 0x700 + node
// ---------------------------------------------------------------------------
void packHeartbeat(uint8_t node, const Heartbeat& in, CanFrame& out) {
  startFrame(heartbeatId(node), out);
  putU32(&out.data[0], in.uptime_s);
  out.data[4] = static_cast<uint8_t>(in.node_state);
  out.data[5] = in.reset_reason;
  out.data[6] = in.protocol_version;
  out.data[7] = in.node_specific;
}

bool decodeHeartbeat(const CanFrame& in, uint8_t& node, Heartbeat& out) {
  if (in.id <= kIdHeartbeatBase || in.id > heartbeatId(kNodeMax)) return false;
  const uint8_t n = static_cast<uint8_t>(in.id - kIdHeartbeatBase);
  if (!matches(in, heartbeatId(n))) return false;
  node = n;
  out.uptime_s = getU32(&in.data[0]);
  out.node_state = static_cast<NodeState>(in.data[4]);
  out.reset_reason = in.data[5];
  out.protocol_version = in.data[6];
  out.node_specific = in.data[7];
  return true;
}

// ---------------------------------------------------------------------------
// 0x600 + node commands, 0x680 + node replies
// ---------------------------------------------------------------------------
const char* cmdResultName(CmdResult r) {
  switch (r) {
    case CmdResult::kOk: return "ok";
    case CmdResult::kUnknownCommand: return "unknown command";
    case CmdResult::kBadParam: return "bad parameter";
    case CmdResult::kNotAllowed: return "not allowed";
    case CmdResult::kEngineRunning: return "engine running";
    case CmdResult::kBusy: return "busy";
    case CmdResult::kSaveFailed: return "save failed";
  }
  return "?";
}

namespace {

// Node number of a per-node ID (base + node), or 0 if `in` is not one.
uint8_t senderOf(const CanFrame& in, uint16_t base) {
  if (in.dlc != kFrameDlc || in.extended || in.rtr) return 0;
  if (in.id <= base || in.id > static_cast<uint32_t>(base + kNodeMax)) return 0;
  return static_cast<uint8_t>(in.id - base);
}

}  // namespace

void packCommand(const Command& in, CanFrame& out) {
  startFrame(cmdId(in.sender), out);
  out.data[0] = in.target;
  out.data[1] = in.cmd_id;
  for (size_t i = 0; i < sizeof(in.param); ++i) out.data[2 + i] = in.param[i];
}

bool decodeCommand(const CanFrame& in, Command& out) {
  const uint8_t sender = senderOf(in, kIdCmdBase);
  if (sender == 0) return false;
  out.sender = sender;
  out.target = in.data[0];
  out.cmd_id = in.data[1];
  for (size_t i = 0; i < sizeof(out.param); ++i) out.param[i] = in.data[2 + i];
  return true;
}

void packReply(const Reply& in, CanFrame& out) {
  startFrame(replyId(in.sender), out);
  out.data[0] = in.to_node;
  out.data[1] = in.cmd_id;
  out.data[2] = static_cast<uint8_t>(in.result);
  for (size_t i = 0; i < sizeof(in.data); ++i) out.data[3 + i] = in.data[i];
}

bool decodeReply(const CanFrame& in, Reply& out) {
  const uint8_t sender = senderOf(in, kIdReplyBase);
  if (sender == 0) return false;
  out.sender = sender;
  out.to_node = in.data[0];
  out.cmd_id = in.data[1];
  out.result = static_cast<CmdResult>(in.data[2]);
  for (size_t i = 0; i < sizeof(out.data); ++i) out.data[i] = in.data[3 + i];
  return true;
}

Command makeSetInstalled(uint8_t sender, const SetInstalled& in) {
  Command c;
  c.sender = sender;
  c.target = kNodeEngine;
  c.cmd_id = cmd::kSetInstalled;
  putU16(&c.param[0], in.change_mask);
  putU16(&c.param[2], in.installed_bits);
  c.param[4] = in.token;
  c.param[5] = 0;  // reserved
  return c;
}

bool decodeSetInstalled(const Command& in, SetInstalled& out) {
  if (in.target != kNodeEngine || in.cmd_id != cmd::kSetInstalled) return false;
  out.change_mask = getU16(&in.param[0]);
  out.installed_bits = getU16(&in.param[2]);
  out.token = in.param[4];
  return true;
}

Reply makeSetInstalledReply(uint8_t to_node, const SetInstalledReply& in) {
  Reply r;
  r.sender = kNodeEngine;
  r.to_node = to_node;
  r.cmd_id = cmd::kSetInstalled;
  r.result = in.result;
  putU16(&r.data[0], in.installed_mask);
  r.data[2] = in.token;
  return r;
}

bool decodeSetInstalledReply(const Reply& in, SetInstalledReply& out) {
  if (in.sender != kNodeEngine || in.cmd_id != cmd::kSetInstalled) return false;
  out.result = in.result;
  out.installed_mask = getU16(&in.data[0]);
  out.token = in.data[2];
  return true;
}

Command makeSetFuel(uint8_t sender, const SetFuel& in) {
  Command c;
  c.sender = sender;
  c.target = kNodeEngine;
  c.cmd_id = cmd::kSetFuel;
  c.param[0] = in.fuel1_pct;
  c.param[1] = in.fuel1_octane;
  c.param[2] = in.fuel2_octane;
  c.param[3] = in.token;
  return c;
}

bool decodeSetFuel(const Command& in, SetFuel& out) {
  if (in.target != kNodeEngine || in.cmd_id != cmd::kSetFuel) return false;
  out.fuel1_pct = in.param[0];
  out.fuel1_octane = in.param[1];
  out.fuel2_octane = in.param[2];
  out.token = in.param[3];
  return true;
}

Reply makeSetFuelReply(uint8_t to_node, const SetFuelReply& in) {
  Reply r;
  r.sender = kNodeEngine;
  r.to_node = to_node;
  r.cmd_id = cmd::kSetFuel;
  r.result = in.result;
  r.data[0] = in.fuel1_pct;
  r.data[1] = in.fuel1_octane;
  r.data[2] = in.fuel2_octane;
  r.data[3] = in.token;
  return r;
}

bool decodeSetFuelReply(const Reply& in, SetFuelReply& out) {
  if (in.sender != kNodeEngine || in.cmd_id != cmd::kSetFuel) return false;
  out.result = in.result;
  out.fuel1_pct = in.data[0];
  out.fuel1_octane = in.data[1];
  out.fuel2_octane = in.data[2];
  out.token = in.data[3];
  return true;
}

Command makeGarageWifi(uint8_t sender, const GarageWifi& in) {
  Command c;
  c.sender = sender;
  c.target = kNodeEngine;
  c.cmd_id = cmd::kGarageWifi;
  c.param[0] = static_cast<uint8_t>(in.action);
  c.param[1] = in.token;
  return c;
}

bool decodeGarageWifi(const Command& in, GarageWifi& out) {
  if (in.target != kNodeEngine || in.cmd_id != cmd::kGarageWifi) return false;
  out.action = static_cast<WifiAction>(in.param[0]);
  out.token = in.param[1];
  return true;
}

Reply makeGarageWifiReply(uint8_t to_node, const GarageWifiReply& in) {
  Reply r;
  r.sender = kNodeEngine;
  r.to_node = to_node;
  r.cmd_id = cmd::kGarageWifi;
  r.result = in.result;
  r.data[0] = in.wifi;
  putU16(&r.data[1], in.ssid_suffix);
  r.data[3] = in.token;
  return r;
}

bool decodeGarageWifiReply(const Reply& in, GarageWifiReply& out) {
  if (in.sender != kNodeEngine || in.cmd_id != cmd::kGarageWifi) return false;
  out.result = in.result;
  out.wifi = in.data[0];
  out.ssid_suffix = getU16(&in.data[1]);
  out.token = in.data[3];
  return true;
}

Command makeUpdateOffer(const UpdateOffer& in) {
  Command c;
  c.sender = kNodeEngine;
  c.target = in.target;
  c.cmd_id = cmd::kUpdateAvailable;
  putU32(&c.param[0], in.image_bytes);
  putU16(&c.param[4], in.ssid_suffix);
  return c;
}

bool decodeUpdateOffer(const Command& in, UpdateOffer& out) {
  if (in.sender != kNodeEngine || in.cmd_id != cmd::kUpdateAvailable || !takesUpdates(in.target)) {
    return false;
  }
  out.target = in.target;
  out.image_bytes = getU32(&in.param[0]);
  out.ssid_suffix = getU16(&in.param[4]);
  return true;
}

Reply makeUpdateStatus(uint8_t node, const UpdateStatus& in) {
  Reply r;
  r.sender = node;
  r.to_node = kNodeEngine;
  r.cmd_id = cmd::kUpdateAvailable;
  r.result = in.stage == UpdateStage::kFailed ? CmdResult::kNotAllowed : CmdResult::kOk;
  r.data[0] = static_cast<uint8_t>(in.stage);
  r.data[1] = static_cast<uint8_t>(in.fail);
  r.data[2] = in.percent;
  return r;
}

bool decodeUpdateStatus(const Reply& in, UpdateStatus& out) {
  if (in.to_node != kNodeEngine || in.cmd_id != cmd::kUpdateAvailable || !takesUpdates(in.sender)) {
    return false;
  }
  out.stage = static_cast<UpdateStage>(in.data[0]);
  out.fail = static_cast<UpdateFail>(in.data[1]);
  out.percent = in.data[2];
  return true;
}

}  // namespace p914
