#include "can_monitor.h"

#include <Arduino.h>
#include <stdarg.h>
#include <stdio.h>

#include <algorithm>

#include <selftest.h>

#include "boot_info.h"

namespace {

// Builds one console line in a fixed buffer so it reaches Serial in a single
// write and cannot interleave with lines from other tasks.
class Line {
 public:
  void add(const char* fmt, ...) __attribute__((format(printf, 2, 3))) {
    if (len_ >= sizeof(buf_) - 1) return;
    va_list args;
    va_start(args, fmt);
    const int n = vsnprintf(buf_ + len_, sizeof(buf_) - len_, fmt, args);
    va_end(args);
    if (n > 0) len_ = std::min(sizeof(buf_) - 1, len_ + static_cast<size_t>(n));
  }
  // Scaled u16 value with its state, or "--" when not available.
  void addU16(const char* label, uint16_t raw, uint16_t div, p914::SignalState st) {
    if (raw == p914::kNaU16) {
      add(" %s=--(%s)", label, p914::stateName(st));
    } else if (div <= 1) {
      add(" %s=%u(%s)", label, static_cast<unsigned>(raw), p914::stateName(st));
    } else {
      int decimals = 0;  // digits after the point: 1 for div 10, 2 for div 100
      for (uint16_t d = div; d > 1; d = static_cast<uint16_t>(d / 10)) ++decimals;
      add(" %s=%u.%0*u(%s)", label, static_cast<unsigned>(raw / div), decimals,
          static_cast<unsigned>(raw % div), p914::stateName(st));
    }
  }
  // Ends the line with CR LF (plain LF makes some terminals stair-step).
  void emit() {
    add("\r\n");
    Serial.write(reinterpret_cast<const uint8_t*>(buf_), len_);
  }

 private:
  char buf_[cfg::kConsoleLineMax] = {};
  size_t len_ = 0;
};

}  // namespace

CanMonitor::Entry* CanMonitor::find(const p914::CanFrame& frame) {
  for (Entry& e : entries_) {
    if (e.used && e.id == frame.id && e.extended == frame.extended) return &e;
  }
  for (Entry& e : entries_) {
    if (!e.used) {
      e.used = true;
      e.id = frame.id;
      e.extended = frame.extended;
      return &e;
    }
  }
  return &overflow_;
}

void CanMonitor::onFrame(const p914::CanFrame& frame, int64_t now_us) {
  Entry* e = find(frame);
  ++e->count;
  if (now_us < e->next_print_us) return;
  e->next_print_us = now_us + static_cast<int64_t>(cfg::kRxPrintIntervalMs) * 1000;
  print(frame, e->count);
  e->count = 0;
}

void CanMonitor::print(const p914::CanFrame& f, uint32_t count) {
  Line line;
  line.add("[RX] 0x%0*lX x%lu", f.extended ? 8 : 3, static_cast<unsigned long>(f.id),
           static_cast<unsigned long>(count));

  p914::EngineFast ef;
  p914::RpmDetail rd;
  p914::Fluids fl;
  p914::Slow sl;
  p914::SensorSetup ss;
  p914::NodeHealth nh;
  p914::BoardCheck bc;
  p914::Diag dg;
  p914::Heartbeat hb;
  uint8_t node = 0;

  if (p914::decodeEngineFast(f, ef)) {
    line.add(" ENGINE");
    line.addU16("rpm", ef.rpm, 1, ef.rpm_state);
    line.addU16("tps%", ef.tps_x10, 10, ef.tps_state);
    line.addU16("map_kpa", ef.map_kpa_x10, 10, ef.map_state);
    line.add(" seq=%u", ef.seq);
  } else if (p914::decodeRpmDetail(f, rd)) {
    line.add(" RPM_DETAIL");
    if (rd.rpm_raw == p914::kNaU16) {
      line.add(" raw=--");
    } else {
      line.add(" raw=%u", static_cast<unsigned>(rd.rpm_raw));
    }
    if (rd.period_us_div10 == p914::kNaU16) {
      line.add(" period=--");
    } else {
      line.add(" period=%luus", static_cast<unsigned long>(rd.period_us_div10) * 10ul);
    }
    line.add(" stopped=%u glitch=%u", (rd.bits & p914::rpm_bits::kEngineStopped) ? 1u : 0u,
             (rd.bits & p914::rpm_bits::kGlitchSeen) ? 1u : 0u);
    if (rd.glitches == p914::kNaU8) {
      line.add(" glitches=-- seq=%u", rd.seq);
    } else {
      line.add(" glitches=%u seq=%u", rd.glitches, rd.seq);
    }
  } else if (p914::decodeFluids(f, fl)) {
    line.add(" FLUIDS");
    line.addU16("oil_psi", fl.oil_psi_x10, 10, fl.oil_state);
    line.addU16("fuel_psi", fl.fuel_psi_x10, 10, fl.fuel_state);
    line.addU16("afr", fl.afr_x100, 100, fl.afr_state);
    line.add(" seq=%u", fl.seq);
  } else if (p914::decodeSlow(f, sl)) {
    line.add(" SLOW");
    line.addU16("batt_mv", sl.batt_mv, 1, sl.batt_state);
    line.addU16("fuel_lvl%", sl.fuel_lvl_x10, 10, sl.fuel_state);
    if (sl.oil_temp_c_x10 == p914::kNaI16) {
      line.add(" oil_temp_c=--(%s)", p914::stateName(sl.oil_temp_state));
    } else {
      line.add(" oil_temp_c=%.1f(%s)", static_cast<double>(sl.oil_temp_c_x10) / 10.0,
               p914::stateName(sl.oil_temp_state));
    }
    line.add(" seq=%u", sl.seq);
  } else if (p914::decodeSensorSetup(f, ss)) {
    line.add(" SENSOR_SETUP installed=0x%04X fault=0x%04X stale=0x%04X",
             static_cast<unsigned>(ss.installed_mask), static_cast<unsigned>(ss.fault_mask),
             static_cast<unsigned>(ss.stale_mask));
  } else if (p914::decodeNodeHealth(f, nh)) {
    line.add(" NODE_HEALTH faults=0x%02X heap=%uKiB psram=%uKiB logger=%u", nh.fault_flags,
             static_cast<unsigned>(nh.free_heap_kib), static_cast<unsigned>(nh.free_psram_kib),
             static_cast<unsigned>(static_cast<uint8_t>(nh.logger_state)));
  } else if (p914::decodeBoardCheck(f, bc)) {
    line.add(" BOARD_CHECK %s fail=0x%04X warn=0x%04X reset_streak=%u bringup=v%u",
             selftest::verdictName(bc.verdict), static_cast<unsigned>(bc.fail_mask),
             static_cast<unsigned>(bc.warn_mask), bc.reset_streak, bc.bringup_version);
  } else if (p914::decodeDiag(f, dg)) {
    line.add(" DIAG index=%u faults=0x%02X raw=%u detail=0x%08lX", dg.index, dg.fault_flags,
             static_cast<unsigned>(dg.raw), static_cast<unsigned long>(dg.detail));
  } else if (p914::decodeHeartbeat(f, node, hb)) {
    line.add(" HEARTBEAT node=%u uptime=%lus state=%u reset=%s proto=%u boot#=%u", node,
             static_cast<unsigned long>(hb.uptime_s),
             static_cast<unsigned>(static_cast<uint8_t>(hb.node_state)),
             resetReasonName(hb.reset_reason), hb.protocol_version, hb.node_specific);
  } else {
    line.add(" %s dlc=%u :", f.rtr ? "RTR" : "DATA", f.dlc);
    for (uint8_t i = 0; i < f.dlc && !f.rtr; ++i) line.add(" %02X", f.data[i]);
  }
  line.emit();
}
