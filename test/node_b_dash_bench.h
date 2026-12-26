// node_b_dash_bench.h - Test bench for the lib/p914_dash native tests: a fake car
// that sends Node A (and optionally Node C) frames into a DashStore while
// time moves on, and runs the alert engine like the 20 Hz alerts task.
#pragma once

#include <p914_can.h>
#include <p914_dash.h>

namespace bench {

using p914::SignalState;

constexpr SignalState kOk = SignalState::kOk;
constexpr SignalState kStale = SignalState::kStale;
constexpr SignalState kFault = SignalState::kFault;
constexpr SignalState kNf = SignalState::kNotFitted;

constexpr uint8_t kEngineOnly = 1u << p914::kNodeEngine;
constexpr uint8_t kEngineAndGps = kEngineOnly | (1u << p914::kNodeGps);
constexpr uint8_t kEngineAndSecurity = kEngineOnly | (1u << p914::kNodeSecurity);
constexpr uint8_t kEngineAndKnock = kEngineOnly | (1u << p914::kNodeKnock);

struct Car {
  // Engine node signals, metric wire units. Everything fitted and healthy.
  uint16_t rpm = 900;
  SignalState rpm_state = kOk;
  bool stopped_bit = false;
  float tps = 5.0f;
  float map_kpa = 40.0f;
  float oil_psi = 40.0f;
  float fuel_psi = 2.6f;
  float afr = 13.5f;
  int16_t cht1 = 150, cht2 = 150, egt = 600;
  int16_t egt2 = 580;           // EGT cylinders 3-4 (0x105)
  float trans_temp_c = 85.0f;   // transmission (0x105)
  float batt_v = 14.0f;
  float fuel_pct = 60.0f;
  float oil_temp_c = 90.0f;
  SignalState tps_state = kOk, map_state = kOk;
  SignalState oil_state = kOk, fuel_state = kOk, afr_state = kOk;
  SignalState cht1_state = kOk, cht2_state = kOk, egt_state = kOk;
  SignalState batt_state = kOk, fuel_lvl_state = kOk, oil_temp_state = kOk;
  SignalState egt2_state = kOk, trans_temp_state = kOk;
  // Optional 12 V feed monitor (0x108): not fitted unless a test says so.
  float feed_v = 12.0f, feed_a = 1.5f;
  SignalState feed_v_state = kNf, feed_a_state = kNf;
  bool feed_frame_on = true;   // 0x108 sent (false = that frame goes silent)
  bool engine_node_on = true;  // sends frames and heartbeats
  bool fluids_on = true;       // 0x102 sent (false = that frame goes silent)
  // Node C (security)
  bool sec_node_on = false;
  p914::NodeState sec_node_state = p914::NodeState::kRunning;
  uint8_t sec_protocol = p914::kProtocolVersion;
  bool sec_status_on = true;
  uint8_t cell_signal = p914::kNaU8;  // heartbeat node_specific, 0-31
  uint8_t immobilizer = p914::immobilizerState(p914::ImmobilizerMode::kArmed, true);
  // Node F (GPS)
  bool gps_node_on = false;
  p914::NodeState gps_node_state = p914::NodeState::kRunning;
  uint8_t gps_protocol = p914::kProtocolVersion;
  bool gps_status_on = true;
  uint16_t speed_kph_x10 = p914::kNaU16;  // no fix: speed not available
  uint8_t sats = p914::kNaU8;
  uint8_t fix_type = p914::kNaU8;
  // Node E (knock monitor): both banks fitted and listening, quiet engine.
  bool knock_node_on = false;
  bool knock_frame_on = true;  // 0x110 sent (false = that frame goes silent)
  uint8_t ratio1_x10 = 10, ratio2_x10 = 10;  // 1.0x background
  uint8_t events1 = 0, events2 = 0;          // wrapping counters
  p914::KnockLevel knock_level = p914::KnockLevel::kNone;
  uint8_t threshold_x10 = 20;                // 2.0x
  SignalState bank1_state = kOk, bank2_state = kOk;
};

struct Bench {
  explicit Bench(uint8_t fitted_nodes = kEngineOnly) : store(makeCfg(fitted_nodes)) {
    store.begin(0);
  }

  static dash::StoreConfig makeCfg(uint8_t fitted) {
    dash::StoreConfig c;
    c.fitted_nodes = fitted;
    return c;
  }

  void send(const p914::CanFrame& f) { store.onFrame(f, now_us); }

  void sendAll() {
    p914::CanFrame f;
    if (car.engine_node_on) {
      p914::EngineFast ef;
      ef.rpm = car.rpm;
      ef.rpm_state = car.rpm_state;
      ef.tps_x10 = p914::encodeU16(car.tps, 10.0f);
      ef.tps_state = car.tps_state;
      ef.map_kpa_x10 = p914::encodeU16(car.map_kpa, 10.0f);
      ef.map_state = car.map_state;
      p914::packEngineFast(ef, f);
      send(f);

      p914::RpmDetail rd;
      rd.bits = car.stopped_bit ? p914::rpm_bits::kEngineStopped : 0;
      p914::packRpmDetail(rd, f);
      send(f);

      if (car.fluids_on) {
        p914::Fluids fl;
        fl.oil_psi_x10 = p914::encodeU16(car.oil_psi, 10.0f);
        fl.fuel_psi_x10 = p914::encodeU16(car.fuel_psi, 10.0f);
        fl.afr_x100 = p914::encodeU16(car.afr, 100.0f);
        fl.oil_state = car.oil_state;
        fl.fuel_state = car.fuel_state;
        fl.afr_state = car.afr_state;
        p914::packFluids(fl, f);
        send(f);
      }

      p914::Temps t;
      t.cht1_c = car.cht1;
      t.cht2_c = car.cht2;
      t.egt1_c = car.egt;
      t.cht1_state = car.cht1_state;
      t.cht2_state = car.cht2_state;
      t.egt1_state = car.egt_state;
      p914::packTemps(t, f);
      send(f);

      p914::Temps2 t2;
      t2.egt2_c = car.egt2;
      t2.trans_temp_c_x10 = p914::encodeI16(car.trans_temp_c, 10.0f);
      t2.egt2_state = car.egt2_state;
      t2.trans_temp_state = car.trans_temp_state;
      p914::packTemps2(t2, f);
      send(f);

      p914::Slow s;
      s.batt_mv = p914::encodeU16(car.batt_v, 1000.0f);
      s.fuel_lvl_x10 = p914::encodeU16(car.fuel_pct, 10.0f);
      s.oil_temp_c_x10 = p914::encodeI16(car.oil_temp_c, 10.0f);
      s.batt_state = car.batt_state;
      s.fuel_state = car.fuel_lvl_state;
      s.oil_temp_state = car.oil_temp_state;
      p914::packSlow(s, f);
      send(f);

      if (car.feed_frame_on) {
        p914::Supply sup;
        if (car.feed_v_state != kNf) sup.supply_mv = p914::encodeU16(car.feed_v, 1000.0f);
        if (car.feed_a_state != kNf) sup.current_ma = p914::encodeI16(car.feed_a, 1000.0f);
        sup.volts_state = car.feed_v_state;
        sup.amps_state = car.feed_a_state;
        p914::packSupply(sup, f);
        send(f);
      }

      p914::Heartbeat hb;
      hb.node_state = p914::NodeState::kRunning;
      p914::packHeartbeat(p914::kNodeEngine, hb, f);
      send(f);
    }
    if (car.sec_node_on) {
      if (car.sec_status_on) {
        p914::SecurityFrame sf;
        sf.immobilizer_state = car.immobilizer;
        p914::packSecurity(sf, f);
        send(f);
      }
      p914::Heartbeat hb;
      hb.node_state = car.sec_node_state;
      hb.protocol_version = car.sec_protocol;
      hb.node_specific = car.cell_signal;
      p914::packHeartbeat(p914::kNodeSecurity, hb, f);
      send(f);
    }
    if (car.gps_node_on) {
      if (car.gps_status_on) {
        p914::GpsStatus gs;
        gs.speed_kph_x10 = car.speed_kph_x10;
        gs.sats = car.sats;
        gs.fix_type = car.fix_type;
        p914::packGpsStatus(gs, f);
        send(f);
      }
      p914::Heartbeat hb;
      hb.node_state = car.gps_node_state;
      hb.protocol_version = car.gps_protocol;
      p914::packHeartbeat(p914::kNodeGps, hb, f);
      send(f);
    }
    if (car.knock_node_on) sendKnock();
  }

  void sendKnock() {
    p914::CanFrame f;
    if (car.knock_frame_on) {
      p914::Knock k;
      k.ratio1_x10 = car.ratio1_x10;
      k.ratio2_x10 = car.ratio2_x10;
      k.events1 = car.events1;
      k.events2 = car.events2;
      k.level = car.knock_level;
      k.threshold_x10 = car.threshold_x10;
      k.bank1_state = car.bank1_state;
      k.bank2_state = car.bank2_state;
      p914::packKnock(k, f);
      send(f);
    }
    p914::Heartbeat hb;
    hb.node_state = p914::NodeState::kRunning;
    p914::packHeartbeat(p914::kNodeKnock, hb, f);
    send(f);
  }

  // Move time on in 50 ms steps (the alerts task rate), sending every frame
  // and evaluating the alerts at each step.
  void run(uint32_t ms) {
    const int64_t end = now_us + static_cast<int64_t>(ms) * 1000;
    while (now_us < end) {
      now_us += 50000;
      sendAll();
      alerts.evaluate(store, now_us);
    }
  }

  // Move time on without any frames arriving.
  void silence(uint32_t ms) {
    const int64_t end = now_us + static_cast<int64_t>(ms) * 1000;
    while (now_us < end) {
      now_us += 50000;
      alerts.evaluate(store, now_us);
    }
  }

  dash::AlertView view() const { return alerts.view(now_us); }
  bool active(dash::AlertId id) const { return alerts.active(id); }

  Car car;
  dash::DashStore store;
  dash::AlertEngine alerts;
  int64_t now_us = 0;
};

}  // namespace bench
