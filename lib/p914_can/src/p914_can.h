// p914_can.h - P914 CAN protocol: IDs, constants, byte helpers and the
// pack/decode functions shared by every node.
//
// This is the code form of docs/can_map.md and docs/p914.dbc. Change all
// three in the same commit and bump kProtocolVersion when a layout changes.
//
// Pure C++17: no Arduino or ESP-IDF headers, so it also builds and is unit
// tested on the native platform.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace p914 {

// ---------------------------------------------------------------------------
// Protocol version (carried in every heartbeat)
// ---------------------------------------------------------------------------
// 2: 0x1F0 board check record (index 0xFE)
// 3: 0x1F0 sensor setup record (index 0xFD): installed, fault and stale channels
// 4: 0x1F0 thermocouple records (index 6-8)
// 5: knock node (Node E): 0x110 knock, 0x111 knock detail, heartbeat 0x705
// 6: 0x301 immobilizer mode 4 "block pending"
// 7: command / reply layouts; command 1 "set installed" (0x602 -> Node A, reply 0x681)
// 8: air (0x106) and fuel blend (0x107) frames; command 2 "set fuel" (0x602 -> Node A)
// 9: 0x105 EGT 3&4 and transmission temperature; sensor channels 13 (transmission
//    temp) and 14 (EGT2); 0x1F0 thermocouple record for index 14
// 10: 0x400 shift light settings and alert flash from the dash (Node B -> Node C,
//     which drives the strip)
// 11: Node F (node 6) sends the GPS frames 0x050, 0x300 and 0x301; 0x310 security
//     status from Node C; byte 6 of 0x301 is reserved
// 12: command 3 "garage Wi-Fi" (0x602 -> Node A, reply 0x681); byte 7 of the
//     0x1F0 node health record is the garage Wi-Fi state
// 13: command 4 "update available" (0x601, Node A -> Node B or E) and its status
//     replies (0x682, 0x685)
// 14: 0x108 supply monitor (volts and amps of the telemetry 12 V feed, Node A)
// 15: 0x401 g-forces and 0x402 turn rates from the dash board's motion sensor (Node B)
constexpr uint8_t kProtocolVersion = 15;

// ---------------------------------------------------------------------------
// Nodes
// ---------------------------------------------------------------------------
constexpr uint8_t kNodeEngine = 1;   // A: engine bay
constexpr uint8_t kNodeDash = 2;     // B: dash
constexpr uint8_t kNodeSecurity = 3; // C: cellular / immobilizer
constexpr uint8_t kNodeChassis = 4;  // D: chassis (future)
constexpr uint8_t kNodeKnock = 5;    // E: knock monitor
constexpr uint8_t kNodeGps = 6;      // F: GPS
constexpr uint8_t kNodeMax = kNodeGps;

// ---------------------------------------------------------------------------
// CAN identifiers (11-bit). Lower ID = higher priority.
// ---------------------------------------------------------------------------
constexpr uint16_t kIdTimeSync = 0x050;     // F, 1 Hz
constexpr uint16_t kIdEngineFast = 0x100;   // A, 50 Hz: rpm, tps, map
constexpr uint16_t kIdRpmDetail = 0x101;    // A, 10 Hz
constexpr uint16_t kIdFluids = 0x102;       // A, 20 Hz: oil, fuel, afr
constexpr uint16_t kIdTemps = 0x103;        // A, 5 Hz: cht1, cht2, egt1
constexpr uint16_t kIdSlow = 0x104;         // A, 2 Hz: batt, fuel level, oil temp
constexpr uint16_t kIdTemps2 = 0x105;       // A, 5 Hz: egt2 (cylinders 3&4), transmission temp
constexpr uint16_t kIdAir = 0x106;          // A, every 10 s: air pressure, temperature, humidity
constexpr uint16_t kIdFuel = 0x107;         // A, on change and every 30 s: fuel blend
constexpr uint16_t kIdSupply = 0x108;       // A, 2 Hz: telemetry 12 V feed, volts and amps
constexpr uint16_t kIdKnock = 0x110;        // E, 20 Hz: knock per bank
constexpr uint16_t kIdKnockDetail = 0x111;  // E, 2 Hz: background levels, diagnostics
constexpr uint16_t kIdNodeADiag = 0x1F0;    // A, 1 Hz rotating diagnostics
constexpr uint16_t kIdGpsPos = 0x300;       // F, 10 Hz: lat, lon
constexpr uint16_t kIdGpsStatus = 0x301;    // F, 5 Hz: speed, heading, satellites, fix
constexpr uint16_t kIdSecurity = 0x310;     // C, 5 Hz: immobilizer state
constexpr uint16_t kIdShiftLight = 0x400;   // B, 20 Hz: shift light settings and alert flash
constexpr uint16_t kIdAccel = 0x401;        // B, 50 Hz: g-forces, dash board axes
constexpr uint16_t kIdGyro = 0x402;         // B, 50 Hz: turn rates, dash board axes
constexpr uint16_t kIdCmdBase = 0x600;      // + sender node
constexpr uint16_t kIdReplyBase = 0x680;    // + sender node
constexpr uint16_t kIdHeartbeatBase = 0x700;  // + sender node

constexpr uint16_t kMaxStdId = 0x7FF;

constexpr uint16_t cmdId(uint8_t node) { return static_cast<uint16_t>(kIdCmdBase + node); }
constexpr uint16_t replyId(uint8_t node) { return static_cast<uint16_t>(kIdReplyBase + node); }
constexpr uint16_t heartbeatId(uint8_t node) {
  return static_cast<uint16_t>(kIdHeartbeatBase + node);
}

// Every ID in use, including the per-node ranges, for the uniqueness check.
constexpr uint16_t kAllIds[] = {
    kIdTimeSync,         kIdEngineFast,       kIdRpmDetail,        kIdFluids,
    kIdTemps,            kIdSlow,             kIdTemps2,           kIdAir,
    kIdFuel,             kIdSupply,           kIdShiftLight,       kIdAccel,
    kIdGyro,
    kIdKnock,            kIdKnockDetail,
    kIdNodeADiag,        kIdGpsPos,           kIdGpsStatus,        kIdSecurity,
    cmdId(kNodeSecurity), replyId(kNodeSecurity), heartbeatId(kNodeSecurity), cmdId(kNodeDash),
    cmdId(kNodeGps),     cmdId(kNodeChassis), cmdId(kNodeKnock),   replyId(kNodeEngine),
    cmdId(kNodeEngine),
    replyId(kNodeDash),  replyId(kNodeGps),   replyId(kNodeChassis), replyId(kNodeKnock),
    heartbeatId(kNodeEngine), heartbeatId(kNodeDash), heartbeatId(kNodeGps),
    heartbeatId(kNodeChassis), heartbeatId(kNodeKnock),
};

constexpr bool allIdsStandard() {
  for (uint16_t id : kAllIds) {
    if (id > kMaxStdId) return false;
  }
  return true;
}

constexpr bool allIdsUnique() {
  constexpr size_t n = sizeof(kAllIds) / sizeof(kAllIds[0]);
  for (size_t i = 0; i < n; ++i) {
    for (size_t j = i + 1; j < n; ++j) {
      if (kAllIds[i] == kAllIds[j]) return false;
    }
  }
  return true;
}

static_assert(allIdsStandard(), "Every P914 CAN ID must fit in 11 bits");
static_assert(allIdsUnique(), "P914 CAN IDs must be unique");
static_assert(kIdCmdBase + kNodeMax < kIdReplyBase, "Command range overlaps reply range");
static_assert(kIdReplyBase + kNodeMax < kIdHeartbeatBase, "Reply range overlaps heartbeats");

// ---------------------------------------------------------------------------
// Signal status (2 bits per signal in a frame's status byte)
// ---------------------------------------------------------------------------
enum class SignalState : uint8_t {
  kOk = 0,
  kStale = 1,      // stale or not ready
  kFault = 2,      // details in the sender's diagnostics frame
  kNotFitted = 3,  // no sensor for this signal
};

// Pack up to four states, first signal in bits 0-1. Unused slots read as
// not fitted.
constexpr uint8_t statusByte(SignalState s0, SignalState s1 = SignalState::kNotFitted,
                             SignalState s2 = SignalState::kNotFitted,
                             SignalState s3 = SignalState::kNotFitted) {
  return static_cast<uint8_t>((static_cast<uint8_t>(s0) & 0x3u) |
                              ((static_cast<uint8_t>(s1) & 0x3u) << 2) |
                              ((static_cast<uint8_t>(s2) & 0x3u) << 4) |
                              ((static_cast<uint8_t>(s3) & 0x3u) << 6));
}

// State of signal `index` (0-3) in a status byte.
constexpr SignalState statusAt(uint8_t status, uint8_t index) {
  return static_cast<SignalState>((status >> ((index & 0x3u) * 2u)) & 0x3u);
}

const char* stateName(SignalState s);

// ---------------------------------------------------------------------------
// Not-available sentinels. A missing value is never sent as 0.
// ---------------------------------------------------------------------------
constexpr uint16_t kNaU16 = 0xFFFF;
constexpr int16_t kNaI16 = 0x7FFF;
constexpr int32_t kNaI32 = 0x7FFFFFFF;
constexpr uint8_t kNaU8 = 0xFF;

// Scale a physical value to a wire integer: round(value * scale), saturated
// to the valid range so a real value never collides with the sentinel.
// NaN or infinity encodes as not-available.
uint16_t encodeU16(float value, float scale);
int16_t encodeI16(float value, float scale);

// ---------------------------------------------------------------------------
// Sensor fault bits (0x1F0 fault_flags). 0 = no fault.
// ---------------------------------------------------------------------------
namespace fault {
constexpr uint8_t kNone = 0;
constexpr uint8_t kStale = 1u << 0;           // no fresh reading in time
constexpr uint8_t kOutOfRange = 1u << 1;      // value outside plausible limits
constexpr uint8_t kOpenCircuit = 1u << 2;     // sender or wire open
constexpr uint8_t kShortCircuit = 1u << 3;    // short to ground or supply
constexpr uint8_t kNotInitialized = 1u << 4;  // init() failed or not called
constexpr uint8_t kCommError = 1u << 5;       // bus or IO error talking to the sensor
}  // namespace fault

// ---------------------------------------------------------------------------
// Neutral classic CAN frame
// ---------------------------------------------------------------------------
constexpr uint8_t kFrameDlc = 8;

struct CanFrame {
  uint32_t id = 0;
  uint8_t dlc = 0;
  bool extended = false;  // false = 11-bit, true = 29-bit
  bool rtr = false;
  uint8_t data[8] = {};
};

// ---------------------------------------------------------------------------
// Little-endian byte helpers
// ---------------------------------------------------------------------------
inline void putU16(uint8_t* dst, uint16_t v) {
  dst[0] = static_cast<uint8_t>(v);
  dst[1] = static_cast<uint8_t>(v >> 8);
}
inline void putI16(uint8_t* dst, int16_t v) { putU16(dst, static_cast<uint16_t>(v)); }
inline void putU32(uint8_t* dst, uint32_t v) {
  dst[0] = static_cast<uint8_t>(v);
  dst[1] = static_cast<uint8_t>(v >> 8);
  dst[2] = static_cast<uint8_t>(v >> 16);
  dst[3] = static_cast<uint8_t>(v >> 24);
}
inline void putI32(uint8_t* dst, int32_t v) { putU32(dst, static_cast<uint32_t>(v)); }

inline uint16_t getU16(const uint8_t* src) {
  return static_cast<uint16_t>(static_cast<uint16_t>(src[0]) |
                               (static_cast<uint16_t>(src[1]) << 8));
}
inline int16_t getI16(const uint8_t* src) { return static_cast<int16_t>(getU16(src)); }
inline uint32_t getU32(const uint8_t* src) {
  return static_cast<uint32_t>(src[0]) | (static_cast<uint32_t>(src[1]) << 8) |
         (static_cast<uint32_t>(src[2]) << 16) | (static_cast<uint32_t>(src[3]) << 24);
}
inline int32_t getI32(const uint8_t* src) { return static_cast<int32_t>(getU32(src)); }

// ---------------------------------------------------------------------------
// 0x100 engine fast, 50 Hz
// [u16 rpm][u16 tps_x10 %][u16 map_kpa_x10][u8 status: rpm, tps, map][u8 seq]
// ---------------------------------------------------------------------------
struct EngineFast {
  uint16_t rpm = kNaU16;
  uint16_t tps_x10 = kNaU16;
  uint16_t map_kpa_x10 = kNaU16;
  SignalState rpm_state = SignalState::kNotFitted;
  SignalState tps_state = SignalState::kNotFitted;
  SignalState map_state = SignalState::kNotFitted;
  uint8_t seq = 0;
};

// ---------------------------------------------------------------------------
// 0x101 RPM detail, 10 Hz
// [u16 rpm_raw][u16 period_us/10][u8 rpm_bits][u8 glitches][u8 rsv][u8 seq]
// ---------------------------------------------------------------------------
namespace rpm_bits {
constexpr uint8_t kEngineStopped = 1u << 0;
constexpr uint8_t kGlitchSeen = 1u << 1;
}  // namespace rpm_bits

struct RpmDetail {
  uint16_t rpm_raw = kNaU16;
  uint16_t period_us_div10 = kNaU16;
  uint8_t bits = 0;
  uint8_t glitches = kNaU8;
  uint8_t seq = 0;
};

// ---------------------------------------------------------------------------
// 0x102 fluids, 20 Hz
// [u16 oil_psi_x10][u16 fuel_psi_x10][u16 afr_x100][u8 status: oil, fuel, afr][u8 seq]
// ---------------------------------------------------------------------------
struct Fluids {
  uint16_t oil_psi_x10 = kNaU16;
  uint16_t fuel_psi_x10 = kNaU16;
  uint16_t afr_x100 = kNaU16;
  SignalState oil_state = SignalState::kNotFitted;
  SignalState fuel_state = SignalState::kNotFitted;
  SignalState afr_state = SignalState::kNotFitted;
  uint8_t seq = 0;
};

// ---------------------------------------------------------------------------
// 0x103 temperatures, 5 Hz
// [i16 cht1_c][i16 cht2_c][i16 egt1_c][u8 status: cht1, cht2, egt1][u8 seq]
// ---------------------------------------------------------------------------
struct Temps {
  int16_t cht1_c = kNaI16;
  int16_t cht2_c = kNaI16;
  int16_t egt1_c = kNaI16;
  SignalState cht1_state = SignalState::kNotFitted;
  SignalState cht2_state = SignalState::kNotFitted;
  SignalState egt1_state = SignalState::kNotFitted;
  uint8_t seq = 0;
};

// ---------------------------------------------------------------------------
// 0x105 more temperatures, 5 Hz
// [i16 egt2_c][i16 trans_temp_c_x10][u16 reserved 0xFFFF][u8 status: egt2, trans temp][u8 seq]
// egt2 = exhaust gas, cylinders 3&4 (egt1 in 0x103 is cylinders 1&2).
// ---------------------------------------------------------------------------
struct Temps2 {
  int16_t egt2_c = kNaI16;
  int16_t trans_temp_c_x10 = kNaI16;
  SignalState egt2_state = SignalState::kNotFitted;
  SignalState trans_temp_state = SignalState::kNotFitted;
  uint8_t seq = 0;
};

// ---------------------------------------------------------------------------
// 0x104 slow channels, 2 Hz
// [u16 batt_mv][u16 fuel_lvl_x10 %][i16 oil_temp_c_x10][u8 status: batt, fuel, oil temp][u8 seq]
// ---------------------------------------------------------------------------
struct Slow {
  uint16_t batt_mv = kNaU16;
  uint16_t fuel_lvl_x10 = kNaU16;
  int16_t oil_temp_c_x10 = kNaI16;
  SignalState batt_state = SignalState::kNotFitted;
  SignalState fuel_state = SignalState::kNotFitted;
  SignalState oil_temp_state = SignalState::kNotFitted;
  uint8_t seq = 0;
};

// ---------------------------------------------------------------------------
// 0x106 air, every 10 s (logged for tuning; the dash does not show it)
// [u16 baro_hpa_x10][i16 air_temp_c_x10][u16 humidity_pct_x10][u8 status: baro, temp,
//  humidity][u8 seq]
// Pressure is the sensor's own (station) pressure, not corrected to sea level.
// ---------------------------------------------------------------------------
struct Air {
  uint16_t baro_hpa_x10 = kNaU16;
  int16_t air_temp_c_x10 = kNaI16;
  uint16_t humidity_pct_x10 = kNaU16;
  SignalState baro_state = SignalState::kNotFitted;
  SignalState temp_state = SignalState::kNotFitted;
  SignalState humidity_state = SignalState::kNotFitted;
  uint8_t seq = 0;
};

// ---------------------------------------------------------------------------
// 0x107 fuel blend, on change and every 30 s
// [u8 fuel1_pct][u8 fuel1_octane][u8 fuel2_octane][u16 est_octane_x10][u8 rsv 0]
//  [u8 status: fuel][u8 seq]
// The blend is fuel1_pct % of fuel 1 plus (100 - fuel1_pct) % of fuel 2. est_octane is
// the straight-line mix of the two octane numbers (an estimate). Status 0 = set by the
// driver, 3 = never set (the other fields are then not-available: 0xFF, 0xFF, 0xFF, 0xFFFF).
// ---------------------------------------------------------------------------
constexpr uint8_t kFuelOctaneMin = 80;
constexpr uint8_t kFuelOctaneMax = 120;

struct Fuel {
  uint8_t fuel1_pct = kNaU8;
  uint8_t fuel1_octane = kNaU8;
  uint8_t fuel2_octane = kNaU8;
  uint16_t est_octane_x10 = kNaU16;
  SignalState state = SignalState::kNotFitted;
  uint8_t seq = 0;
};

// ---------------------------------------------------------------------------
// 0x108 supply monitor (INA226), 2 Hz
// [u16 supply_mv][i16 current_ma][u16 reserved 0xFFFF][u8 status: volts, amps][u8 seq]
// The fused 12 V feed from the latched relay to Nodes A, E and F. Positive
// current flows to the nodes. Not the battery's charging current; the battery
// voltage stays in 0x104.
// ---------------------------------------------------------------------------
struct Supply {
  uint16_t supply_mv = kNaU16;
  int16_t current_ma = kNaI16;
  SignalState volts_state = SignalState::kNotFitted;
  SignalState amps_state = SignalState::kNotFitted;
  uint8_t seq = 0;
};

// ---------------------------------------------------------------------------
// 0x110 knock (Node E), 20 Hz
// [u8 ratio1_x10][u8 ratio2_x10][u8 events1][u8 events2][u8 level]
// [u8 threshold_x10][u8 status: bank1, bank2][u8 seq]
// ratioN_x10: loudest knock reading of bank N in the last 50 ms, as a ratio
// to that bank's learned background noise, x10 (20 = 2.0x). Saturates at 254;
// 0xFF = no reading (bank not ready, not fitted or faulty).
// eventsN: knock events on bank N since boot, wrapping u8 (receivers take the
// difference between frames).
// level: KnockLevel (0 none, 1 knock in the last second, 2 heavy), 0xFF n/a.
// threshold_x10: the ratio at which a reading counts as knock (20 = 2.0x), so
// a receiver can scale a bar without knowing Node E's settings.
// Banks: 1 = cylinders 1 and 2, 2 = cylinders 3 and 4 (one sensor each).
// ---------------------------------------------------------------------------
enum class KnockLevel : uint8_t {
  kNone = 0,
  kKnock = 1,  // at least one knock event in the last second
  kHeavy = 2,  // repeated knock: the rate stayed high for a while
  kUnknown = 0xFF,
};

struct Knock {
  uint8_t ratio1_x10 = kNaU8;
  uint8_t ratio2_x10 = kNaU8;
  uint8_t events1 = 0;
  uint8_t events2 = 0;
  KnockLevel level = KnockLevel::kUnknown;
  uint8_t threshold_x10 = kNaU8;
  SignalState bank1_state = SignalState::kNotFitted;
  SignalState bank2_state = SignalState::kNotFitted;
  uint8_t seq = 0;
};

// ---------------------------------------------------------------------------
// 0x111 knock detail (Node E), 2 Hz
// [u16 background1][u16 background2][u16 rpm][u8 diag_bits][u8 seq]
// backgroundN: bank N's learned background noise, raw TPIC8101 integrator
// counts (0-1023), 0xFFFF = not available. rpm: the engine speed Node E
// measures from its own ignition input, 0xFFFF = not available.
// ---------------------------------------------------------------------------
namespace knock_diag {
constexpr uint8_t kChipNoAnswer = 1u << 0;    // TPIC8101 does not answer on SPI
constexpr uint8_t kBank1NoSignal = 1u << 1;   // sensor 1 silent: open wire or sensor
constexpr uint8_t kBank2NoSignal = 1u << 2;   // sensor 2 silent
constexpr uint8_t kWindowMissed = 1u << 3;    // a listening window was skipped (late)
constexpr uint8_t kOutsideRpm = 1u << 4;      // rpm outside the monitoring range
constexpr uint8_t kLearning = 1u << 5;        // still learning the background noise
constexpr uint8_t kClockFault = 1u << 6;      // chip clock or window output not running
}  // namespace knock_diag

struct KnockDetail {
  uint16_t background1 = kNaU16;
  uint16_t background2 = kNaU16;
  uint16_t rpm = kNaU16;
  uint8_t diag_bits = 0;
  uint8_t seq = 0;
};

// ---------------------------------------------------------------------------
// 0x301 GPS status (Node C), 5 Hz
// [u16 speed_kph_x10][u16 heading_x10][u8 sats][u8 fix_type][u8 immobilizer_state][u8 seq]
// No status byte: 0xFFFF / 0xFF mark a value that is not available.
// fix_type: 0 no fix, 2 = 2D, 3 = 3D, 0xFF not available.
// immobilizer_state: bits 0-2 mode (ImmobilizerMode), bit 7 cellular link up,
// bits 3-6 reserved 0. 0xFF = not available.
// ---------------------------------------------------------------------------
enum class ImmobilizerMode : uint8_t {
  kDisarmed = 0,     // security off
  kArmed = 1,        // will block a restart if triggered
  kImmobilized = 2,  // restart blocked now
  kFault = 3,        // immobilizer self-check failed
  kBlockPending = 4, // KILL accepted while running or moving; blocks the next safe restart
  kUnknown = 7,      // not available
};

namespace immobilizer {
constexpr uint8_t kModeMask = 0x07;
constexpr uint8_t kLinkUp = 1u << 7;
}  // namespace immobilizer

constexpr uint8_t immobilizerState(ImmobilizerMode mode, bool link_up) {
  return static_cast<uint8_t>((static_cast<uint8_t>(mode) & immobilizer::kModeMask) |
                              (link_up ? immobilizer::kLinkUp : 0u));
}
constexpr ImmobilizerMode immobilizerMode(uint8_t state) {
  return state == kNaU8 ? ImmobilizerMode::kUnknown
                        : static_cast<ImmobilizerMode>(state & immobilizer::kModeMask);
}
constexpr bool immobilizerLinkUp(uint8_t state) {
  return state != kNaU8 && (state & immobilizer::kLinkUp) != 0;
}

// 0x050 time sync (Node C), 1 Hz. Before GPS time is valid: time_source 0
// (none), unix_s 0xFFFFFFFF and ms 0xFFFF.
constexpr uint32_t kNaU32 = 0xFFFFFFFF;
namespace time_source {
constexpr uint8_t kNone = 0;
constexpr uint8_t kGps = 1;
constexpr uint8_t kRtc = 2;
}  // namespace time_source

struct TimeSync {
  uint32_t unix_s = kNaU32;
  uint16_t ms = kNaU16;
  uint8_t time_source = time_source::kNone;
  uint8_t seq = 0;
};

// 0x300 GPS position (Node C), 10 Hz: degrees x 1e7, 0x7FFFFFFF without a
// fix. No status or sequence byte (no room); fix and staleness are in 0x301.
struct GpsPos {
  int32_t lat_e7 = kNaI32;
  int32_t lon_e7 = kNaI32;
};

struct GpsStatus {
  uint16_t speed_kph_x10 = kNaU16;
  uint16_t heading_x10 = kNaU16;
  uint8_t sats = kNaU8;
  uint8_t fix_type = kNaU8;
  uint8_t seq = 0;
};

// 0x310, from Node C. Status only: the immobilizer decision is made on Node C.
struct SecurityFrame {
  uint8_t immobilizer_state = kNaU8;  // immobilizerState(), kNaU8 = not available
  uint8_t seq = 0;
};

// ---------------------------------------------------------------------------
// Sensor channels: one bit each in the installed, fault and stale masks of
// the 0x1F0 sensor setup record (index 0xFD). A channel that is not
// installed is sent as not fitted and never counts as a fault.
// ---------------------------------------------------------------------------
namespace sensor_channel {
constexpr uint8_t kRpm = 0;
constexpr uint8_t kTps = 1;
constexpr uint8_t kMap = 2;
constexpr uint8_t kOilPressure = 3;
constexpr uint8_t kFuelPressure = 4;
constexpr uint8_t kAfr = 5;
constexpr uint8_t kCht1 = 6;
constexpr uint8_t kCht2 = 7;
constexpr uint8_t kEgt1 = 8;
constexpr uint8_t kBattery = 9;
constexpr uint8_t kFuelLevel = 10;
constexpr uint8_t kOilTemp = 11;
constexpr uint8_t kSensorSupply = 12;  // 5 V sensor supply monitor (not on the bus itself)
constexpr uint8_t kTransTemp = 13;     // transmission temperature (0x105)
constexpr uint8_t kEgt2 = 14;          // exhaust gas, cylinders 3&4 (0x105)
constexpr uint8_t kCount = 15;

constexpr uint16_t mask(uint8_t channel) {
  return channel < kCount ? static_cast<uint16_t>(1u << channel) : 0;
}
}  // namespace sensor_channel

// ---------------------------------------------------------------------------
// Commands (0x600 + sender node) and replies (0x680 + sender node), on demand
// Command: [u8 target_node][u8 cmd_id][u8 param0..5]
// Reply:   [u8 to_node][u8 cmd_id][u8 result][u8 data0..4]
// A node acts only on commands whose target_node is itself and reads only
// replies whose to_node is itself. Commands never touch ignition or fuel.
// ---------------------------------------------------------------------------
namespace cmd {
constexpr uint8_t kSelfTestEcho = 0;  // reply only: boot-time CAN path check
constexpr uint8_t kSetInstalled = 1;  // B -> A: switch sensor channels installed or not
constexpr uint8_t kSetFuel = 2;       // B -> A: set the fuel blend that goes into the log
constexpr uint8_t kGarageWifi = 3;    // B -> A: garage Wi-Fi off, on, or just say
constexpr uint8_t kUpdateAvailable = 4;  // A -> B or E: fetch your new firmware from Node A
}  // namespace cmd

enum class CmdResult : uint8_t {
  kOk = 0,
  kUnknownCommand = 1,  // this node has no such command
  kBadParam = 2,        // parameters out of range
  kNotAllowed = 3,      // this sender may not send this command
  kEngineRunning = 4,   // refused while the engine turns (settings only when stopped)
  kBusy = 5,            // too soon after the last change: send it again later
  kSaveFailed = 6,      // accepted, but NVS could not save it (nothing changed)
};

const char* cmdResultName(CmdResult r);

struct Command {
  uint8_t sender = 0;  // node number, from the frame ID
  uint8_t target = 0;
  uint8_t cmd_id = 0;
  uint8_t param[6] = {};
};

struct Reply {
  uint8_t sender = 0;  // node number, from the frame ID
  uint8_t to_node = 0;
  uint8_t cmd_id = 0;
  CmdResult result = CmdResult::kOk;
  uint8_t data[5] = {};
};

// ---------------------------------------------------------------------------
// Command 1, set installed (0x602, Node B -> Node A).
// params: [u16 change_mask][u16 installed_bits][u8 token][u8 rsv 0]
// Every channel whose bit is set in change_mask becomes installed or not, as
// its bit in installed_bits says; the others keep their setting. Sending the
// same command twice is harmless, so the dash can simply repeat it when no
// reply comes. token: any number; the reply echoes it.
// Reply (0x681): data [u16 installed_mask after the command][u8 token][u8 rsv 0][u8 rsv 0]
// Node A sends its installed mask in every reply, so a refused command still
// tells the dash what is set.
// ---------------------------------------------------------------------------
struct SetInstalled {
  uint16_t change_mask = 0;
  uint16_t installed_bits = 0;
  uint8_t token = 0;
};

struct SetInstalledReply {
  CmdResult result = CmdResult::kOk;
  uint16_t installed_mask = 0;
  uint8_t token = 0;
};

// Every sensor channel bit (sensor_channel::kCount bits).
constexpr uint16_t kAllSensorChannels =
    static_cast<uint16_t>((1u << sensor_channel::kCount) - 1u);

// Node A's rule for a set-installed command: only the dash may send it, it
// must name at least one real channel and set no bit outside change_mask,
// and it is refused while the engine turns.
constexpr CmdResult checkSetInstalled(uint8_t sender, const SetInstalled& req,
                                      bool engine_running) {
  return sender != kNodeDash ? CmdResult::kNotAllowed
         : (req.change_mask == 0 || (req.change_mask & ~kAllSensorChannels) != 0 ||
            (req.installed_bits & ~req.change_mask) != 0)
             ? CmdResult::kBadParam
         : engine_running ? CmdResult::kEngineRunning
                          : CmdResult::kOk;
}

// The installed mask after applying an accepted command.
constexpr uint16_t applySetInstalled(uint16_t current, const SetInstalled& req) {
  return static_cast<uint16_t>((current & static_cast<uint16_t>(~req.change_mask)) |
                               (req.installed_bits & req.change_mask));
}

// ---------------------------------------------------------------------------
// Command 2, set fuel (0x602, Node B -> Node A).
// params: [u8 fuel1_pct][u8 fuel1_octane][u8 fuel2_octane][u8 token][u8 rsv 0][u8 rsv 0]
// Sets the fuel blend Node A writes into every log: fuel1_pct % of fuel 1 and the rest
// fuel 2. Absolute values, so the dash can simply resend it when no reply comes.
// Reply (0x681): data [u8 fuel1_pct][u8 fuel1_octane][u8 fuel2_octane] (as saved now;
// 0xFF each while never set)[u8 token]
// ---------------------------------------------------------------------------
struct SetFuel {
  uint8_t fuel1_pct = 0;
  uint8_t fuel1_octane = 0;
  uint8_t fuel2_octane = 0;
  uint8_t token = 0;
};

struct SetFuelReply {
  CmdResult result = CmdResult::kOk;
  uint8_t fuel1_pct = kNaU8;
  uint8_t fuel1_octane = kNaU8;
  uint8_t fuel2_octane = kNaU8;
  uint8_t token = 0;
};

// Node A's rule for a set-fuel command: only the dash may send it, the percentage is
// 0-100, both octane numbers are kFuelOctaneMin-kFuelOctaneMax, and it is refused
// while the engine turns (the fuel changes at a fill-up, not on the move).
constexpr CmdResult checkSetFuel(uint8_t sender, const SetFuel& req, bool engine_running) {
  return sender != kNodeDash ? CmdResult::kNotAllowed
         : (req.fuel1_pct > 100 || req.fuel1_octane < kFuelOctaneMin ||
            req.fuel1_octane > kFuelOctaneMax || req.fuel2_octane < kFuelOctaneMin ||
            req.fuel2_octane > kFuelOctaneMax)
             ? CmdResult::kBadParam
         : engine_running ? CmdResult::kEngineRunning
                          : CmdResult::kOk;
}

// ---------------------------------------------------------------------------
// Command 3, garage Wi-Fi (0x602, Node B -> Node A).
// params: [u8 action][u8 token][u8 rsv 0 x4]
// action: 0 off, 1 on, 2 query (change nothing, just answer).
// Reply (0x681): data [u8 wifiByte(state, reason)][u16 ssid_suffix][u8 token][u8 rsv 0]
// ssid_suffix: the hotspot is "P914-" plus these four hex digits.
// "On" is a request: the radio starts only when Node A's own rules hold (key
// off, engine stopped, ...), and the reason says what it is waiting for.
// ---------------------------------------------------------------------------
enum class WifiAction : uint8_t { kOff = 0, kOn = 1, kQuery = 2 };

struct GarageWifi {
  WifiAction action = WifiAction::kQuery;
  uint8_t token = 0;
};

struct GarageWifiReply {
  CmdResult result = CmdResult::kOk;
  uint8_t wifi = 0;  // wifiByte()
  uint16_t ssid_suffix = 0;
  uint8_t token = 0;
};

// Node A's rule: only the dash may send it, and "on" is refused while the
// engine turns. "Off" and "query" are always allowed.
constexpr CmdResult checkGarageWifi(uint8_t sender, const GarageWifi& req, bool engine_running) {
  return sender != kNodeDash ? CmdResult::kNotAllowed
         : static_cast<uint8_t>(req.action) > static_cast<uint8_t>(WifiAction::kQuery)
             ? CmdResult::kBadParam
         : (req.action == WifiAction::kOn && engine_running) ? CmdResult::kEngineRunning
                                                            : CmdResult::kOk;
}

// ---------------------------------------------------------------------------
// Command 4, update available (0x601, Node A -> Node B or Node E).
// params: [u32 image_bytes][u16 ssid_suffix]
// Node A holds a firmware file for the target node and has its hotspot open.
// The target decides for itself: its own evidence that the engine is
// stopped, then its own signature, node and version checks.
// Reply (0x682 / 0x685), first as the answer and then once a second and on
// every change until it is over: data [u8 stage][u8 fail][u8 percent][u8 rsv 0 x2]
// Node A repeats the command until the first reply; repeats are harmless.
// No password is ever sent: the target has its own copy, set over USB.
// ---------------------------------------------------------------------------
enum class UpdateStage : uint8_t {
  kIdle = 0,
  kJoining = 1,      // joining Node A's hotspot
  kDownloading = 2,  // percent counts
  kRestarting = 3,   // installed, signature OK, restarting into it
  kKept = 4,         // the new firmware ran 60 s and is kept
  kRolledBack = 5,   // the new firmware failed; the old one is back
  kFailed = 6,       // nothing changed: see fail
};

enum class UpdateFail : uint8_t {
  kNone = 0,
  kBoardFailed = 1,    // the target's boot check failed: no radio
  kEngine = 2,         // the target sees the engine turn or the car move
  kNoPassword = 3,     // the hotspot password was never set on the target
  kNoKey = 4,          // the target's firmware has no signing key built in
  kJoin = 5,           // could not join the hotspot (wrong password, too far)
  kDownload = 6,       // the download stopped
  kWrongFile = 7,      // not a firmware for this node
  kNotNewer = 8,       // same or older build
  kBadSignature = 9,
  kFlash = 10,         // could not write or start the new firmware
};

struct UpdateOffer {
  uint8_t target = 0;
  uint32_t image_bytes = 0;
  uint16_t ssid_suffix = 0;
};

struct UpdateStatus {
  UpdateStage stage = UpdateStage::kIdle;
  UpdateFail fail = UpdateFail::kNone;
  uint8_t percent = 0;
};

// Nodes that take updates from Node A. Never Node C (docs/wifi_service.md).
constexpr bool takesUpdates(uint8_t node) { return node == kNodeDash || node == kNodeKnock; }

// ---------------------------------------------------------------------------
// 0x400 shift light (Node B -> Node C), 20 Hz
// [u8 flags][u8 brightness_pct][5 x u8 rsv 0][u8 seq]
// flags: bit 0 RPM lights switched on, bit 1 a critical alert takes over the
// strip, bit 2 that alert's flash is in its red half. Node C takes the RPM
// itself from 0x100; this frame only carries what the dash alone knows.
// ---------------------------------------------------------------------------
namespace shift_flags {
constexpr uint8_t kEnabled = 1u << 0;
constexpr uint8_t kAlertOverride = 1u << 1;
constexpr uint8_t kAlertRed = 1u << 2;
}  // namespace shift_flags

struct ShiftLightState {
  bool enabled = true;
  bool alert_override = false;
  bool alert_red = false;
  uint8_t brightness_pct = 100;
  uint8_t seq = 0;
};

// ---------------------------------------------------------------------------
// 0x401 g-forces and 0x402 turn rates (Node B), 50 Hz each, logged by Node A
// 0x401: [i16 x_mg][i16 y_mg][i16 z_mg][u8 status: accel][u8 seq]
// 0x402: [i16 x_dps_x10][i16 y_dps_x10][i16 z_dps_x10][u8 status: gyro][u8 seq]
// Axes are the motion sensor's own (QMI8658 on the dash board), not the car's:
// which way they point depends on how the dash is mounted. Gravity is
// included, so a dash at rest reads 1000 mg in total. Both frames of one
// reading carry the same seq. State 2 with a value: at the end of the range.
// ---------------------------------------------------------------------------
struct MotionAxes {
  int16_t x = kNaI16;
  int16_t y = kNaI16;
  int16_t z = kNaI16;
  SignalState state = SignalState::kNotFitted;
  uint8_t seq = 0;
};

// ---------------------------------------------------------------------------
// 0x1F0 node A diagnostics, 1 Hz rotating
// [u8 index][u8 fault_flags][u16 raw][u32 detail]
// Index 0xFD = sensor setup and 0xFE = board check (below); index 0xFF = node health: raw = free internal heap KiB,
// detail = [u16 free_psram_kib][u8 logger_state][u8 rsv].
// ---------------------------------------------------------------------------
constexpr uint8_t kDiagIndexNodeHealth = 0xFF;

enum class LoggerState : uint8_t {
  kOff = 0,
  kLogging = 1,
  kError = 2,
  kNotFitted = 0xFF,
};

struct Diag {
  uint8_t index = kDiagIndexNodeHealth;
  uint8_t fault_flags = fault::kNone;
  uint16_t raw = kNaU16;
  uint32_t detail = 0xFFFFFFFFu;
};

// Garage Wi-Fi on Node A, as told to the dash (docs/wifi_service.md). The
// numbers of WifiReason match garage::Reason in lib/p914_garage (Node A
// checks that at compile time).
enum class WifiState : uint8_t {
  kOff = 0,        // radio off, nothing asked for
  kWaiting = 1,    // asked for; waiting for the reason to clear (radio off)
  kOn = 2,         // hotspot open, no device yet
  kConnected = 3,  // a phone or PC is connected
  kUpdating = 4,   // a firmware file is being installed
};

enum class WifiReason : uint8_t {
  kNone = 0,
  kStoppedByUser = 1,
  kBoardFailed = 2,
  kNoPasswords = 3,
  kIgnitionNotFitted = 4,
  kRpmNotInstalled = 5,
  kKeyOn = 6,
  kEngineTurning = 7,
  kMoving = 8,
  kSettling = 9,
  kRequestExpired = 10,
  kIdleTimeout = 11,
  kMaxTime = 12,
};

// One byte: state in bits 0-3, reason in bits 4-7.
constexpr uint8_t wifiByte(WifiState state, WifiReason reason) {
  return static_cast<uint8_t>((static_cast<uint8_t>(state) & 0x0Fu) |
                              (static_cast<uint8_t>(reason) << 4));
}
constexpr WifiState wifiStateOf(uint8_t b) { return static_cast<WifiState>(b & 0x0Fu); }
constexpr WifiReason wifiReasonOf(uint8_t b) { return static_cast<WifiReason>(b >> 4); }

struct NodeHealth {
  uint8_t fault_flags = fault::kNone;
  uint16_t free_heap_kib = kNaU16;
  uint16_t free_psram_kib = kNaU16;
  LoggerState logger_state = LoggerState::kNotFitted;
  uint8_t wifi = 0;  // wifiByte(); 0 = off
};

// ---------------------------------------------------------------------------
// 0x1F0 index 0xFE: board check (hardware gate), sent alternately with node
// health. [u8 index 0xFE][u8 verdict][u16 fail_mask]
// [u16 warn_mask][u8 reset_streak][u8 bringup_version]
// One bit per check in fail_mask and warn_mask (board_check::k*).
// ---------------------------------------------------------------------------
constexpr uint8_t kDiagIndexBoardCheck = 0xFE;

namespace board_check {
constexpr uint16_t kChip = 1u << 0;            // chip model and core count
constexpr uint16_t kFlashSize = 1u << 1;       // physical flash size
constexpr uint16_t kFlashRw = 1u << 2;         // erase/write/read a scratch area
constexpr uint16_t kPsramSize = 1u << 3;       // PSRAM detected, expected size
constexpr uint16_t kPsramRw = 1u << 4;         // PSRAM pattern test
constexpr uint16_t kInternalRam = 1u << 5;     // heap integrity, internal RAM pattern
constexpr uint16_t kEfuse = 1u << 6;           // eFuse coding errors, MAC CRC
constexpr uint16_t kNvs = 1u << 7;             // NVS read/write
constexpr uint16_t kGpio = 1u << 8;            // pull-up/down and pin-to-pin shorts
constexpr uint16_t kAdc = 1u << 9;             // ADC1 channels read their pulls
constexpr uint16_t kCanLoopback = 1u << 10;    // controller + pins (+ transceiver) echo
constexpr uint16_t kCanBus = 1u << 11;         // another node acknowledged a frame
constexpr uint16_t kSupply5v = 1u << 12;       // 5 V sensor supply in range
constexpr uint16_t kSupplyBatt = 1u << 13;     // battery voltage in range
constexpr uint16_t kResetHistory = 1u << 14;   // no run of crash or brownout resets
constexpr uint16_t kBringUpRecord = 1u << 15;  // bring-up firmware passed on this board
constexpr size_t kCount = 16;
}  // namespace board_check

enum class BoardVerdict : uint8_t {
  kPass = 0,
  kPassWithWarnings = 1,
  kFail = 2,  // live operation blocked
  kNotRun = 0xFF,
};

struct BoardCheck {
  BoardVerdict verdict = BoardVerdict::kNotRun;
  uint16_t fail_mask = 0;
  uint16_t warn_mask = 0;
  uint8_t reset_streak = kNaU8;  // consecutive crash/brownout resets, 0xFF = not available
  uint8_t bringup_version = 0;   // bring-up firmware version that passed, 0 = never
};

// ---------------------------------------------------------------------------
// 0x1F0 index 0xFD: sensor setup, sent in rotation with node health and the
// board check. [u8 index 0xFD][u8 rsv 0][u16 installed_mask]
// [u16 fault_mask][u16 stale_mask]
// One bit per sensor_channel. fault_mask: installed channels whose state is
// fault; stale_mask: installed channels with no fresh reading (silent or
// still warming up).
// ---------------------------------------------------------------------------
constexpr uint8_t kDiagIndexSensorSetup = 0xFD;

struct SensorSetup {
  uint16_t installed_mask = 0;
  uint16_t fault_mask = 0;
  uint16_t stale_mask = 0;
};

// ---------------------------------------------------------------------------
// 0x1F0 index = sensor channel (0x06 CHT1, 0x07 CHT2, 0x08 EGT1, 0x0E EGT2): thermocouple
// record, one channel per frame in the rotation.
// [u8 index][u8 fault_flags][i16 cold_junction_c_x10]
// [u8 chip_faults][u8 rsv 0][u16 bad_reads]
// fault_flags: the channel's fault bits (fault::k*), 0 = OK.
// chip_faults: bit 0 probe open, bit 1 probe shorted to GND, bit 2 probe
// shorted to VCC, bit 3 no response on SPI, bit 4 cold junction out of range.
// bad_reads: bad reads since boot, including ones debounced away
// (saturates at 0xFFFF): a rising count with no fault points at EMI.
// ---------------------------------------------------------------------------
namespace thermo_fault {
constexpr uint8_t kOpen = 1u << 0;
constexpr uint8_t kShortGnd = 1u << 1;
constexpr uint8_t kShortVcc = 1u << 2;
constexpr uint8_t kNoResponse = 1u << 3;
constexpr uint8_t kColdJunction = 1u << 4;
}  // namespace thermo_fault

constexpr bool isThermoDiagIndex(uint8_t index) {
  return index == sensor_channel::kCht1 || index == sensor_channel::kCht2 ||
         index == sensor_channel::kEgt1 || index == sensor_channel::kEgt2;
}

// "CHT1", "CHT2", "EGT1" or "EGT2"; "?" for any other channel.
const char* thermoChannelName(uint8_t channel);

struct ThermoDiag {
  uint8_t channel = sensor_channel::kCht1;  // sensor_channel::kCht1 / kCht2 / kEgt1 / kEgt2
  uint8_t fault_flags = fault::kNone;
  int16_t cold_junction_c_x10 = kNaI16;
  uint8_t chip_faults = 0;
  uint16_t bad_reads = 0;
};

// ---------------------------------------------------------------------------
// 0x700 + node heartbeat, 1 Hz (no sequence byte)
// [u32 uptime_s][u8 node_state][u8 reset_reason][u8 protocol_version][u8 node_specific]
// reset_reason is the sender's own reset cause code (ESP-IDF esp_reset_reason_t
// for ESP32 nodes), 0xFF if unknown. Node A and Node E put the low byte of
// their boot counter in node_specific, Node C its cellular signal strength
// (0-31, 0xFF unknown).
// ---------------------------------------------------------------------------
enum class NodeState : uint8_t {
  kBooting = 0,
  kRunning = 1,
  kDegraded = 2,  // running, but a sensor or service failed
  kFault = 3,
};

struct Heartbeat {
  uint32_t uptime_s = 0;
  NodeState node_state = NodeState::kBooting;
  uint8_t reset_reason = kNaU8;
  uint8_t protocol_version = kProtocolVersion;
  uint8_t node_specific = 0;
};

// ---------------------------------------------------------------------------
// Pack and decode. pack* always produce an 8-byte standard data frame.
// decode* return false if the ID, DLC or frame type does not match.
// ---------------------------------------------------------------------------
void packEngineFast(const EngineFast& in, CanFrame& out);
bool decodeEngineFast(const CanFrame& in, EngineFast& out);

void packRpmDetail(const RpmDetail& in, CanFrame& out);
bool decodeRpmDetail(const CanFrame& in, RpmDetail& out);

void packFluids(const Fluids& in, CanFrame& out);
bool decodeFluids(const CanFrame& in, Fluids& out);

void packTemps(const Temps& in, CanFrame& out);
bool decodeTemps(const CanFrame& in, Temps& out);
void packTemps2(const Temps2& in, CanFrame& out);
bool decodeTemps2(const CanFrame& in, Temps2& out);

void packSlow(const Slow& in, CanFrame& out);
bool decodeSlow(const CanFrame& in, Slow& out);
void packAir(const Air& in, CanFrame& out);
bool decodeAir(const CanFrame& in, Air& out);
void packFuel(const Fuel& in, CanFrame& out);
bool decodeFuel(const CanFrame& in, Fuel& out);
void packSupply(const Supply& in, CanFrame& out);
bool decodeSupply(const CanFrame& in, Supply& out);

void packShiftLight(const ShiftLightState& in, CanFrame& out);
bool decodeShiftLight(const CanFrame& in, ShiftLightState& out);

void packAccel(const MotionAxes& in, CanFrame& out);
bool decodeAccel(const CanFrame& in, MotionAxes& out);
void packGyro(const MotionAxes& in, CanFrame& out);
bool decodeGyro(const CanFrame& in, MotionAxes& out);

void packTimeSync(const TimeSync& in, CanFrame& out);
bool decodeTimeSync(const CanFrame& in, TimeSync& out);

void packGpsPos(const GpsPos& in, CanFrame& out);
bool decodeGpsPos(const CanFrame& in, GpsPos& out);

void packKnock(const Knock& in, CanFrame& out);
bool decodeKnock(const CanFrame& in, Knock& out);

void packKnockDetail(const KnockDetail& in, CanFrame& out);
bool decodeKnockDetail(const CanFrame& in, KnockDetail& out);

void packGpsStatus(const GpsStatus& in, CanFrame& out);
bool decodeGpsStatus(const CanFrame& in, GpsStatus& out);
void packSecurity(const SecurityFrame& in, CanFrame& out);
bool decodeSecurity(const CanFrame& in, SecurityFrame& out);

void packDiag(const Diag& in, CanFrame& out);
bool decodeDiag(const CanFrame& in, Diag& out);
void packNodeHealth(const NodeHealth& in, CanFrame& out);
bool decodeNodeHealth(const CanFrame& in, NodeHealth& out);  // false unless index 0xFF
void packBoardCheck(const BoardCheck& in, CanFrame& out);
bool decodeBoardCheck(const CanFrame& in, BoardCheck& out);  // false unless index 0xFE
void packSensorSetup(const SensorSetup& in, CanFrame& out);
bool decodeSensorSetup(const CanFrame& in, SensorSetup& out);  // false unless index 0xFD
// False unless the index is a thermocouple channel (isThermoDiagIndex).
void packThermoDiag(const ThermoDiag& in, CanFrame& out);
bool decodeThermoDiag(const CanFrame& in, ThermoDiag& out);

// Commands and replies. The frame ID carries the sender (0x600 / 0x680 +
// node); decode* return false for any other ID or a sender outside 1..kNodeMax.
void packCommand(const Command& in, CanFrame& out);
bool decodeCommand(const CanFrame& in, Command& out);
void packReply(const Reply& in, CanFrame& out);
bool decodeReply(const CanFrame& in, Reply& out);

// Set installed (command 1): from `sender` to Node A, and Node A's reply.
// decode* return false unless the command / reply is a set-installed one
// (the command also only when it targets Node A).
Command makeSetInstalled(uint8_t sender, const SetInstalled& in);
bool decodeSetInstalled(const Command& in, SetInstalled& out);
Reply makeSetInstalledReply(uint8_t to_node, const SetInstalledReply& in);
bool decodeSetInstalledReply(const Reply& in, SetInstalledReply& out);
Command makeSetFuel(uint8_t sender, const SetFuel& in);
bool decodeSetFuel(const Command& in, SetFuel& out);
Reply makeSetFuelReply(uint8_t to_node, const SetFuelReply& in);
bool decodeSetFuelReply(const Reply& in, SetFuelReply& out);

Command makeGarageWifi(uint8_t sender, const GarageWifi& in);
bool decodeGarageWifi(const Command& in, GarageWifi& out);
Reply makeGarageWifiReply(uint8_t to_node, const GarageWifiReply& in);
bool decodeGarageWifiReply(const Reply& in, GarageWifiReply& out);

Command makeUpdateOffer(const UpdateOffer& in);
// Only an offer sent by Node A to a node that takes updates decodes.
bool decodeUpdateOffer(const Command& in, UpdateOffer& out);
Reply makeUpdateStatus(uint8_t node, const UpdateStatus& in);
bool decodeUpdateStatus(const Reply& in, UpdateStatus& out);  // in.sender = the node

void packHeartbeat(uint8_t node, const Heartbeat& in, CanFrame& out);
// On success `node` receives the sender's node number.
bool decodeHeartbeat(const CanFrame& in, uint8_t& node, Heartbeat& out);

}  // namespace p914
