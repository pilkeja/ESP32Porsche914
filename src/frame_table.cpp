#include "frame_table.h"

#include "config.h"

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

// 0x1F0 alternates the node-health record (index 0xFF, even counts) and the
// board check record (index 0xFE, odd counts); it will rotate over sensors
// too once they report diagnostics. `count` is the frame's send counter.
void packNodeDiag(const SignalStore& s, int64_t now_us, uint8_t count, p914::CanFrame& out) {
  if (count & 1u) {
    packBoardCheck(s, now_us, out);
    return;
  }
  p914::NodeHealth h;
  h.fault_flags = u8Of(s.get(SignalId::kNodeFaults, now_us), p914::fault::kNone);
  h.free_heap_kib = u16Of(s.get(SignalId::kFreeHeapKib, now_us), 1.0f);
  h.free_psram_kib = u16Of(s.get(SignalId::kFreePsramKib, now_us), 1.0f);
  h.logger_state = p914::LoggerState::kNotFitted;  // no SD logger yet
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

void FrameScheduler::run(int64_t now_us, const SignalStore& store, FrameSink sink) {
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
