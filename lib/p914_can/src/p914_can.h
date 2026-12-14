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
constexpr uint8_t kProtocolVersion = 2;  // 2: 0x1F0 board check record (index 0xFE)

// ---------------------------------------------------------------------------
// Nodes
// ---------------------------------------------------------------------------
constexpr uint8_t kNodeEngine = 1;   // A: engine bay
constexpr uint8_t kNodeDash = 2;     // B: dash
constexpr uint8_t kNodeGps = 3;      // C: cellular / GPS
constexpr uint8_t kNodeChassis = 4;  // D: chassis (future)
constexpr uint8_t kNodeMax = kNodeChassis;

// ---------------------------------------------------------------------------
// CAN identifiers (11-bit). Lower ID = higher priority.
// ---------------------------------------------------------------------------
constexpr uint16_t kIdTimeSync = 0x050;     // C, 1 Hz
constexpr uint16_t kIdEngineFast = 0x100;   // A, 50 Hz: rpm, tps, map
constexpr uint16_t kIdRpmDetail = 0x101;    // A, 10 Hz
constexpr uint16_t kIdFluids = 0x102;       // A, 20 Hz: oil, fuel, afr
constexpr uint16_t kIdTemps = 0x103;        // A, 5 Hz: cht1, cht2, egt1
constexpr uint16_t kIdSlow = 0x104;         // A, 2 Hz: batt, fuel level, oil temp
constexpr uint16_t kIdNodeADiag = 0x1F0;    // A, 1 Hz rotating diagnostics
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
    kIdTemps,            kIdSlow,             kIdNodeADiag,        cmdId(kNodeDash),
    cmdId(kNodeGps),     cmdId(kNodeChassis), replyId(kNodeEngine), replyId(kNodeDash),
    replyId(kNodeGps),   replyId(kNodeChassis), heartbeatId(kNodeEngine),
    heartbeatId(kNodeDash), heartbeatId(kNodeGps), heartbeatId(kNodeChassis),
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
// 0x1F0 node A diagnostics, 1 Hz rotating
// [u8 index][u8 fault_flags][u16 raw][u32 detail]
// Index 0xFE = board check (below), index 0xFF = node health: raw = free internal heap KiB,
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

struct NodeHealth {
  uint8_t fault_flags = fault::kNone;
  uint16_t free_heap_kib = kNaU16;
  uint16_t free_psram_kib = kNaU16;
  LoggerState logger_state = LoggerState::kNotFitted;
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
// 0x700 + node heartbeat, 1 Hz (no sequence byte)
// [u32 uptime_s][u8 node_state][u8 reset_reason][u8 protocol_version][u8 node_specific]
// reset_reason is the sender's own reset cause code (ESP-IDF esp_reset_reason_t
// for ESP32 nodes), 0xFF if unknown. Node A puts the low byte of its boot
// counter in node_specific.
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

void packDiag(const Diag& in, CanFrame& out);
bool decodeDiag(const CanFrame& in, Diag& out);
void packNodeHealth(const NodeHealth& in, CanFrame& out);
bool decodeNodeHealth(const CanFrame& in, NodeHealth& out);  // false unless index 0xFF
void packBoardCheck(const BoardCheck& in, CanFrame& out);
bool decodeBoardCheck(const CanFrame& in, BoardCheck& out);  // false unless index 0xFE

void packHeartbeat(uint8_t node, const Heartbeat& in, CanFrame& out);
// On success `node` receives the sender's node number.
bool decodeHeartbeat(const CanFrame& in, uint8_t& node, Heartbeat& out);

}  // namespace p914
