#include "can_monitor.h"

#include <Arduino.h>
#include <stdarg.h>
#include <stdio.h>

#include <algorithm>

#include <selftest.h>

#include "../shared/boot_info.h"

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
  // Signed value: integer for div 1, one decimal for div 10. Without a
  // state (thermocouple record) only the value is printed.
  void addI16(const char* label, int16_t raw, int16_t div, p914::SignalState st) {
    if (raw == p914::kNaI16) {
      add(" %s=--(%s)", label, p914::stateName(st));
    } else if (div <= 1) {
      add(" %s=%d(%s)", label, static_cast<int>(raw), p914::stateName(st));
    } else {
      add(" %s=%.1f(%s)", label, static_cast<double>(raw) / static_cast<double>(div),
          p914::stateName(st));
    }
  }
  void addI16(const char* label, int16_t raw, int16_t div) {
    if (raw == p914::kNaI16) {
      add(" %s=--", label);
    } else {
      add(" %s=%.1f", label, static_cast<double>(raw) / static_cast<double>(div));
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
  p914::Temps tp;
  p914::Temps2 t2;
  p914::Slow sl;
  p914::Air air;
  p914::Fuel fuel;
  p914::Supply feed;
  p914::MotionAxes mo;
  p914::SetFuel sf;
  p914::SetFuelReply sfr;
  p914::ThermoDiag td;
  p914::SensorSetup ss;
  p914::NodeHealth nh;
  p914::BoardCheck bc;
  p914::Diag dg;
  p914::Heartbeat hb;
  p914::Command cmd;
  p914::Reply rp;
  p914::SetInstalled si;
  p914::SetInstalledReply sir;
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
  } else if (p914::decodeTemps(f, tp)) {
    line.add(" TEMPS");
    line.addI16("cht1_c", tp.cht1_c, 1, tp.cht1_state);
    line.addI16("cht2_c", tp.cht2_c, 1, tp.cht2_state);
    line.addI16("egt1_c", tp.egt1_c, 1, tp.egt1_state);
    line.add(" seq=%u", tp.seq);
  } else if (p914::decodeTemps2(f, t2)) {
    line.add(" TEMPS2");
    line.addI16("egt2_c", t2.egt2_c, 1, t2.egt2_state);
    line.addI16("trans_temp_c", t2.trans_temp_c_x10, 10, t2.trans_temp_state);
    line.add(" seq=%u", t2.seq);
  } else if (p914::decodeSlow(f, sl)) {
    line.add(" SLOW");
    line.addU16("batt_mv", sl.batt_mv, 1, sl.batt_state);
    line.addU16("fuel_lvl%", sl.fuel_lvl_x10, 10, sl.fuel_state);
    line.addI16("oil_temp_c", sl.oil_temp_c_x10, 10, sl.oil_temp_state);
    line.add(" seq=%u", sl.seq);
  } else if (p914::decodeAir(f, air)) {
    line.add(" AIR");
    line.addU16("baro_hpa", air.baro_hpa_x10, 10, air.baro_state);
    line.addI16("air_c", air.air_temp_c_x10, 10, air.temp_state);
    line.addU16("humidity%", air.humidity_pct_x10, 10, air.humidity_state);
    line.add(" seq=%u", air.seq);
  } else if (p914::decodeFuel(f, fuel)) {
    if (fuel.state == p914::SignalState::kOk) {
      line.add(" FUEL %u%% of octane %u + %u%% of octane %u, est %u.%u octane seq=%u",
               fuel.fuel1_pct, fuel.fuel1_octane, 100u - fuel.fuel1_pct, fuel.fuel2_octane,
               static_cast<unsigned>(fuel.est_octane_x10 / 10u),
               static_cast<unsigned>(fuel.est_octane_x10 % 10u), fuel.seq);
    } else {
      line.add(" FUEL not set seq=%u", fuel.seq);
    }
  } else if (p914::decodeSupply(f, feed)) {
    line.add(" SUPPLY");
    line.addU16("supply_mv", feed.supply_mv, 1, feed.volts_state);
    line.addI16("current_ma", feed.current_ma, 1, feed.amps_state);
    line.add(" seq=%u", feed.seq);
  } else if (p914::decodeAccel(f, mo)) {
    line.add(" ACCEL");
    line.addI16("x_mg", mo.x, 1, mo.state);
    line.addI16("y_mg", mo.y, 1, mo.state);
    line.addI16("z_mg", mo.z, 1, mo.state);
    line.add(" seq=%u", mo.seq);
  } else if (p914::decodeGyro(f, mo)) {
    line.add(" GYRO");
    line.addI16("x_dps", mo.x, 10, mo.state);
    line.addI16("y_dps", mo.y, 10, mo.state);
    line.addI16("z_dps", mo.z, 10, mo.state);
    line.add(" seq=%u", mo.seq);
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
  } else if (p914::decodeThermoDiag(f, td)) {
    line.add(" THERMO_DIAG %s faults=0x%02X chip=0x%02X bad_reads=%u",
             p914::thermoChannelName(td.channel), td.fault_flags, td.chip_faults,
             static_cast<unsigned>(td.bad_reads));
    line.addI16("cj_c", td.cold_junction_c_x10, 10);
  } else if (p914::decodeDiag(f, dg)) {
    line.add(" DIAG index=%u faults=0x%02X raw=%u detail=0x%08lX", dg.index, dg.fault_flags,
             static_cast<unsigned>(dg.raw), static_cast<unsigned long>(dg.detail));
  } else if (p914::decodeCommand(f, cmd) && p914::decodeSetInstalled(cmd, si)) {
    line.add(" CMD from=%u to=%u SET_INSTALLED change=0x%04X on=0x%04X token=%u", cmd.sender,
             cmd.target, static_cast<unsigned>(si.change_mask),
             static_cast<unsigned>(si.installed_bits), si.token);
  } else if (p914::decodeCommand(f, cmd) && p914::decodeSetFuel(cmd, sf)) {
    line.add(" CMD from=%u to=%u SET_FUEL fuel1=%u%% octane1=%u octane2=%u token=%u", cmd.sender,
             cmd.target, sf.fuel1_pct, sf.fuel1_octane, sf.fuel2_octane, sf.token);
  } else if (p914::decodeCommand(f, cmd)) {
    line.add(" CMD from=%u to=%u cmd=%u", cmd.sender, cmd.target, cmd.cmd_id);
  } else if (p914::decodeReply(f, rp) && p914::decodeSetInstalledReply(rp, sir)) {
    line.add(" REPLY from=%u to=%u SET_INSTALLED result=%s installed=0x%04X token=%u", rp.sender,
             rp.to_node, p914::cmdResultName(sir.result),
             static_cast<unsigned>(sir.installed_mask), sir.token);
  } else if (p914::decodeReply(f, rp) && p914::decodeSetFuelReply(rp, sfr)) {
    line.add(" REPLY from=%u to=%u SET_FUEL result=%s fuel1=%u%% octane1=%u octane2=%u token=%u",
             rp.sender, rp.to_node, p914::cmdResultName(sfr.result), sfr.fuel1_pct,
             sfr.fuel1_octane, sfr.fuel2_octane, sfr.token);
  } else if (p914::decodeReply(f, rp)) {
    line.add(" REPLY from=%u to=%u cmd=%u result=%s", rp.sender, rp.to_node, rp.cmd_id,
             p914::cmdResultName(rp.result));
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
