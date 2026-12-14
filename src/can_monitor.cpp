#include "can_monitor.h"

#include <Arduino.h>

#include "boot_info.h"

namespace {

// Print a scaled u16 value, or "--" when not available.
void printU16(const char* label, uint16_t raw, uint16_t div, p914::SignalState st) {
  if (raw == p914::kNaU16) {
    Serial.printf(" %s=--(%s)", label, p914::stateName(st));
  } else if (div <= 1) {
    Serial.printf(" %s=%u(%s)", label, static_cast<unsigned>(raw), p914::stateName(st));
  } else {
    Serial.printf(" %s=%u.%0*u(%s)", label, static_cast<unsigned>(raw / div), div == 10 ? 1 : 2,
                  static_cast<unsigned>(raw % div), p914::stateName(st));
  }
}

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
  Serial.printf("[RX] 0x%0*lX x%lu", f.extended ? 8 : 3, static_cast<unsigned long>(f.id),
                static_cast<unsigned long>(count));

  p914::EngineFast ef;
  p914::RpmDetail rd;
  p914::NodeHealth nh;
  p914::Diag dg;
  p914::Heartbeat hb;
  uint8_t node = 0;

  if (p914::decodeEngineFast(f, ef)) {
    Serial.print(" ENGINE");
    printU16("rpm", ef.rpm, 1, ef.rpm_state);
    printU16("tps%", ef.tps_x10, 10, ef.tps_state);
    printU16("map_kpa", ef.map_kpa_x10, 10, ef.map_state);
    Serial.printf(" seq=%u\n", ef.seq);
  } else if (p914::decodeRpmDetail(f, rd)) {
    Serial.print(" RPM_DETAIL");
    if (rd.rpm_raw == p914::kNaU16) {
      Serial.print(" raw=--");
    } else {
      Serial.printf(" raw=%u", static_cast<unsigned>(rd.rpm_raw));
    }
    if (rd.period_us_div10 == p914::kNaU16) {
      Serial.print(" period=--");
    } else {
      Serial.printf(" period=%luus", static_cast<unsigned long>(rd.period_us_div10) * 10ul);
    }
    Serial.printf(" stopped=%u glitch=%u", (rd.bits & p914::rpm_bits::kEngineStopped) ? 1u : 0u,
                  (rd.bits & p914::rpm_bits::kGlitchSeen) ? 1u : 0u);
    if (rd.glitches == p914::kNaU8) {
      Serial.printf(" glitches=-- seq=%u\n", rd.seq);
    } else {
      Serial.printf(" glitches=%u seq=%u\n", rd.glitches, rd.seq);
    }
  } else if (p914::decodeNodeHealth(f, nh)) {
    Serial.printf(" NODE_HEALTH faults=0x%02X heap=%uKiB psram=%uKiB logger=%u\n",
                  nh.fault_flags, static_cast<unsigned>(nh.free_heap_kib),
                  static_cast<unsigned>(nh.free_psram_kib),
                  static_cast<unsigned>(static_cast<uint8_t>(nh.logger_state)));
  } else if (p914::decodeDiag(f, dg)) {
    Serial.printf(" DIAG index=%u faults=0x%02X raw=%u detail=0x%08lX\n", dg.index,
                  dg.fault_flags, static_cast<unsigned>(dg.raw),
                  static_cast<unsigned long>(dg.detail));
  } else if (p914::decodeHeartbeat(f, node, hb)) {
    Serial.printf(" HEARTBEAT node=%u uptime=%lus state=%u reset=%s proto=%u boot#=%u\n", node,
                  static_cast<unsigned long>(hb.uptime_s),
                  static_cast<unsigned>(static_cast<uint8_t>(hb.node_state)),
                  resetReasonName(hb.reset_reason), hb.protocol_version, hb.node_specific);
  } else {
    Serial.printf(" %s dlc=%u :", f.rtr ? "RTR" : "DATA", f.dlc);
    for (uint8_t i = 0; i < f.dlc && !f.rtr; ++i) Serial.printf(" %02X", f.data[i]);
    Serial.println();
  }
}
