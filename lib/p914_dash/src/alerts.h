// alerts.h - Node B alert rules, acknowledge, alert ring and buzzer.
//
// Implements "Alerts and takeovers" in docs/node_b_ui.md: every rule has a
// hold time before it raises and hysteresis before it clears; rules run only
// on signals whose state is OK; a stale or faulted fitted sensor raises a
// sensor-fault warning instead; a lost node raises a node-lost warning.
//
// Pure C++17, no heap, no hardware: evaluate() is called at 20 Hz on the board
// and directly from the native unit tests.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "dash_store.h"

namespace dash {

enum class Level : uint8_t { kWarning, kCritical };

enum class AlertId : uint8_t {
  // Critical
  kLowOilPressure,
  kChtCritical,
  kOilTempCritical,
  kTransTempCritical,
  kOvercharging,
  kHeavyKnock,
  // Warning
  kChtHigh,
  kOilTempHigh,
  kTransTempHigh,
  kLeanUnderLoad,
  kEgtHigh,
  kNotCharging,
  kLowFuel,
  kLowFuelPressure,
  kHighFuelPressure,
  kOverRev,
  kKnock,
  kNodeLostEngine,
  kNodeLostSecurity,
  kNodeLostGps,
  kNodeLostChassis,
  kNodeLostKnock,
  // Sensor fault, one per signal, in Sig order.
  kSensorFaultFirst,
  kSensorFaultLast = kSensorFaultFirst + kSigCount - 1,
  kCount
};

constexpr size_t kAlertCount = static_cast<size_t>(AlertId::kCount);

constexpr AlertId sensorFaultAlert(Sig s) {
  return static_cast<AlertId>(static_cast<size_t>(AlertId::kSensorFaultFirst) +
                              static_cast<size_t>(s));
}

Level alertLevel(AlertId id);
// Banner text, e.g. "LOW OIL PRESSURE", "ENGINE NODE LOST". For a sensor
// fault this is "SENSOR FAULT"; pair it with alertSensor() for the name.
const char* alertName(AlertId id);
// The signal a sensor-fault alert is about (kCount for other alerts).
Sig alertSensor(AlertId id);

// Which side of the engine knocked, for the KNOCK and HEAVY KNOCK text.
enum class KnockSide : uint8_t {
  kUnknown,  // both banks, or the side could not be told
  kCyl12,    // bank 1 only
  kCyl34,    // bank 2 only
};

// Full text for a knock alert: "KNOCK CYL 1-2", "KNOCK CYL 3-4", "KNOCK",
// and the same with "HEAVY KNOCK". Plain alertName() for any other alert.
const char* knockAlertText(AlertId id, KnockSide side);

// Thresholds, in the wire's metric units. Defaults are the spec's starting
// values for the Type 4; the settings screen will override them.
struct AlertConfig {
  // Low oil pressure (critical)
  float oil_min_psi = 7.0f;
  float oil_min_high_rpm_psi = 25.0f;
  float oil_high_rpm = 3000.0f;
  float oil_clear_margin_psi = 3.0f;
  uint32_t oil_running_delay_ms = 3000;  // engine running this long first
  uint32_t oil_hold_ms = 1000;
  // CHT, either head
  float cht_warn_c = 232.0f;  // 450 F
  float cht_crit_c = 260.0f;  // 500 F
  float cht_clear_c = 11.1f;  // 20 F below
  uint32_t cht_hold_ms = 3000;
  // Oil temperature
  float oil_temp_warn_c = 110.0f;  // 230 F
  float oil_temp_crit_c = 121.0f;  // 250 F
  float oil_temp_clear_c = 5.6f;   // 10 F below
  uint32_t oil_temp_hold_ms = 5000;
  // Transmission temperature (James, 2026-12-25): the fluid starts to degrade
  // at 250 F; 275 F and up breaks it down and damages the seals.
  float trans_temp_warn_c = 121.1f;  // 250 F
  float trans_temp_crit_c = 135.0f;  // 275 F
  float trans_temp_clear_c = 5.6f;   // 10 F below
  uint32_t trans_temp_hold_ms = 5000;
  // Lean under load
  float lean_afr = 15.0f;
  float lean_map_kpa = 80.0f;
  float lean_clear_afr = 14.5f;
  uint32_t lean_hold_ms = 500;
  // EGT
  float egt_warn_c = 870.0f;   // 1600 F
  float egt_clear_c = 27.8f;   // 50 F below
  uint32_t egt_hold_ms = 2000;
  // Charging
  float not_charging_v = 13.0f;
  float not_charging_clear_v = 13.3f;
  uint32_t not_charging_hold_ms = 30000;
  float overcharge_v = 15.0f;
  float overcharge_clear_v = 14.7f;
  uint32_t overcharge_hold_ms = 2000;
  // Fuel level
  float low_fuel_pct = 12.0f;
  float low_fuel_clear_pct = 15.0f;
  uint32_t low_fuel_hold_ms = 10000;
  // Fuel pressure (carburettors, regulator 2.5-2.8 psi)
  float fuel_press_low_psi = 2.0f;
  float fuel_press_low_clear_psi = 2.3f;
  float fuel_press_high_psi = 3.5f;
  float fuel_press_high_clear_psi = 3.2f;
  uint32_t fuel_press_hold_ms = 1000;
  // Over-rev
  float over_rev_rpm = 7600.0f;  // the distributor limits at 7500, so only a failed limiter gets here
  float over_rev_clear_rpm = 7500.0f;
  // Knock (Node E already debounces: no hold time here). A bank counts
  // towards the side shown when its event counter rose this recently.
  uint32_t knock_side_window_ms = 2000;
  // Sensor fault
  uint32_t sensor_fault_hold_ms = 1000;
  // Presentation
  uint32_t flash_half_period_ms = 250;  // ring and LEDs flash at 2 Hz
  uint32_t beep_ms = 100;               // one beep, and the gap after it
  uint8_t beeps = 3;
  uint32_t beep_repeat_ms = 10000;      // until acknowledged
};

namespace detail {
// Result of one rule for one evaluation.
enum class Cond : uint8_t {
  kInvalid,  // inputs not OK or rule gated off: clear and reset hold
  kRaise,    // raise condition true
  kKeep,     // inside the hysteresis band
  kClear,    // clear condition true
};
}  // namespace detail

enum class Ring : uint8_t {
  kNone,      // no critical alert active
  kFlashing,  // critical not yet acknowledged: ring flashes, buzzer, LEDs flash red
  kSteady,    // every active critical acknowledged: ring stays, steady
};

// What the UI, buzzer and shift light should show right now.
struct AlertView {
  Ring ring = Ring::kNone;
  bool ring_lit = false;          // flash phase (always true when steady)
  bool has_critical = false;
  AlertId critical = AlertId::kCount;  // low oil pressure, else the newest critical
  float critical_value = 0.0f;         // its live value (metric)
  bool has_warning = false;
  AlertId warning = AlertId::kCount;   // newest active warning (amber banner)
  float warning_value = 0.0f;
  uint8_t active = 0;             // active alerts (a superseded warning not counted)
  uint8_t others = 0;             // active minus the one on screen ("+N")
  bool buzzer_on = false;         // drive the buzzer now
  bool leds_override = false;     // shift light shows the critical pattern
  bool leds_red = false;          // ... and it is in its lit phase
};

class AlertEngine {
 public:
  explicit AlertEngine(const AlertConfig& cfg = AlertConfig{});

  // Run every rule against the store. Call at 20 Hz.
  void evaluate(const DashStore& store, int64_t now_us);

  // Driver tapped the screen: acknowledge every active alert. The ring stays
  // (steady) until the condition clears; flashing, buzzer and red LEDs stop.
  void acknowledge();

  // Presentation for this moment (flash phase and buzzer pattern use now_us).
  AlertView view(int64_t now_us) const;

  bool active(AlertId id) const;
  bool acknowledged(AlertId id) const;
  float value(AlertId id) const;
  // Side for the KNOCK / HEAVY KNOCK text, as of the last evaluate().
  KnockSide knockSide() const { return knock_side_; }
  // Cylinder pair behind a CHT or EGT alert, "1-2" or "3-4" (the hotter one
  // as of the last evaluate()); "" for any other alert.
  const char* pairText(AlertId id) const;

  const AlertConfig& config() const { return cfg_; }
  void setConfig(const AlertConfig& cfg) { cfg_ = cfg; }

 private:
  using Cond = detail::Cond;
  struct Slot {
    bool active = false;
    bool acked = false;
    int64_t pending_us = -1;  // raise condition true since, -1 if not
    int64_t raised_us = 0;
    float value = 0.0f;
  };

  void apply(AlertId id, Cond c, float value, uint32_t hold_ms, int64_t now_us);
  bool superseded(AlertId id) const;

  AlertConfig cfg_;
  Slot slot_[kAlertCount];
  int64_t running_since_us_ = -1;
  KnockSide knock_side_ = KnockSide::kUnknown;
  bool cht_on_34_ = false;  // the hotter head, and the hotter EGT bank
  bool egt_on_34_ = false;
};

}  // namespace dash
