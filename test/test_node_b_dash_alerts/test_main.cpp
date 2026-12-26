// Native unit tests for lib/p914_dash AlertEngine: every rule's raise, hold
// and clear, engine-off gating, bad-data handling, acknowledge, the red ring,
// buzzer pattern and priority. No hardware calls.
//
// Run with: pio test -e native
#include <unity.h>

#include "../node_b_dash_bench.h"

using bench::Bench;
using dash::AlertId;
using dash::Ring;
using dash::Sig;

void setUp() {}
void tearDown() {}

namespace {

// A healthy car, engine running for 5 s at idle.
Bench& warm(Bench& b) {
  b.run(5000);
  return b;
}

}  // namespace

// ---------------------------------------------------------------------------
// Healthy car
// ---------------------------------------------------------------------------
void test_healthy_car_has_no_alerts() {
  Bench b;
  warm(b);
  const dash::AlertView v = b.view();
  TEST_ASSERT_EQUAL_UINT8(0, v.active);
  TEST_ASSERT_EQUAL(Ring::kNone, v.ring);
  TEST_ASSERT_FALSE(v.buzzer_on);
  TEST_ASSERT_FALSE(v.leds_override);
}

// ---------------------------------------------------------------------------
// Low oil pressure (critical)
// ---------------------------------------------------------------------------
void test_low_oil_raises_after_hold() {
  Bench b;
  warm(b);
  b.car.oil_psi = 5.0f;
  b.run(950);
  TEST_ASSERT_FALSE(b.active(AlertId::kLowOilPressure));
  b.run(100);
  TEST_ASSERT_TRUE(b.active(AlertId::kLowOilPressure));
  const dash::AlertView v = b.view();
  TEST_ASSERT_TRUE(v.has_critical);
  TEST_ASSERT_EQUAL(AlertId::kLowOilPressure, v.critical);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 5.0f, v.critical_value);
  TEST_ASSERT_EQUAL(Ring::kFlashing, v.ring);
}

void test_low_oil_single_dip_does_not_fire() {
  Bench b;
  warm(b);
  b.car.oil_psi = 5.0f;
  b.run(500);
  b.car.oil_psi = 8.0f;  // above 7: hold restarts
  b.run(50);
  b.car.oil_psi = 5.0f;
  b.run(900);
  TEST_ASSERT_FALSE(b.active(AlertId::kLowOilPressure));
}

void test_low_oil_hysteresis() {
  Bench b;
  warm(b);
  b.car.oil_psi = 5.0f;
  b.run(1100);
  TEST_ASSERT_TRUE(b.active(AlertId::kLowOilPressure));
  b.car.oil_psi = 9.5f;  // above 7 but not 3 above
  b.run(500);
  TEST_ASSERT_TRUE(b.active(AlertId::kLowOilPressure));
  b.car.oil_psi = 10.5f;
  b.run(50);
  TEST_ASSERT_FALSE(b.active(AlertId::kLowOilPressure));
}

void test_low_oil_higher_limit_above_3000_rpm() {
  Bench b;
  warm(b);
  b.car.rpm = 3500;
  b.car.oil_psi = 20.0f;
  b.run(1100);
  TEST_ASSERT_TRUE(b.active(AlertId::kLowOilPressure));
  b.car.rpm = 2500;  // limit back to 7: 20 psi clears
  b.run(50);
  TEST_ASSERT_FALSE(b.active(AlertId::kLowOilPressure));
}

void test_low_oil_quiet_with_engine_off_and_first_3_s() {
  Bench b;
  b.car.rpm = 0;
  b.car.stopped_bit = true;
  b.car.oil_psi = 0.0f;  // key on, engine off
  b.run(10000);
  TEST_ASSERT_FALSE(b.active(AlertId::kLowOilPressure));
  // Engine starts: oil still building for the first 3 s
  b.car.rpm = 900;
  b.car.stopped_bit = false;
  b.run(2900);
  TEST_ASSERT_FALSE(b.active(AlertId::kLowOilPressure));
  // ... and it never comes up: alert 3 s + 1 s hold after start
  b.run(1200);
  TEST_ASSERT_TRUE(b.active(AlertId::kLowOilPressure));
  // Engine stalls: alert goes quiet
  b.car.rpm = 0;
  b.car.stopped_bit = true;
  b.run(100);
  TEST_ASSERT_FALSE(b.active(AlertId::kLowOilPressure));
}

void test_bad_oil_data_gives_sensor_fault_not_low_oil() {
  Bench b;
  warm(b);
  b.car.oil_psi = 0.0f;
  b.car.oil_state = bench::kFault;
  b.run(3000);
  TEST_ASSERT_FALSE(b.active(AlertId::kLowOilPressure));
  TEST_ASSERT_TRUE(b.active(dash::sensorFaultAlert(Sig::kOil)));
  TEST_ASSERT_EQUAL(Ring::kNone, b.view().ring);
}

// ---------------------------------------------------------------------------
// Temperatures
// ---------------------------------------------------------------------------
void test_cht_warning_then_critical_supersedes() {
  Bench b;
  warm(b);
  b.car.cht2 = 240;  // over 232 C (450 F)
  b.run(3100);
  TEST_ASSERT_TRUE(b.active(AlertId::kChtHigh));
  dash::AlertView v = b.view();
  TEST_ASSERT_TRUE(v.has_warning);
  TEST_ASSERT_EQUAL(AlertId::kChtHigh, v.warning);
  TEST_ASSERT_FALSE(v.has_critical);
  TEST_ASSERT_EQUAL_STRING("3-4", b.alerts.pairText(AlertId::kChtHigh));

  b.car.cht2 = 265;  // over 260 C (500 F)
  b.run(3100);
  v = b.view();
  TEST_ASSERT_TRUE(v.has_critical);
  TEST_ASSERT_EQUAL(AlertId::kChtCritical, v.critical);
  TEST_ASSERT_FALSE(v.has_warning);  // the warning is superseded
  TEST_ASSERT_EQUAL_UINT8(1, v.active);
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 265.0f, v.critical_value);

  b.car.cht2 = 245;  // under 260 - 11.1: critical clears, warning shows again
  b.run(50);
  v = b.view();
  TEST_ASSERT_FALSE(v.has_critical);
  TEST_ASSERT_EQUAL(AlertId::kChtHigh, v.warning);
}

void test_cht_uses_the_ok_head() {
  Bench b;
  warm(b);
  b.car.cht1 = 270;
  b.car.cht2_state = bench::kFault;
  b.run(3100);
  TEST_ASSERT_TRUE(b.active(AlertId::kChtCritical));
  TEST_ASSERT_EQUAL_STRING("1-2", b.alerts.pairText(AlertId::kChtCritical));
}

void test_oil_temp_levels() {
  Bench b;
  warm(b);
  b.car.oil_temp_c = 115.0f;
  b.run(4900);
  TEST_ASSERT_FALSE(b.active(AlertId::kOilTempHigh));
  b.run(200);
  TEST_ASSERT_TRUE(b.active(AlertId::kOilTempHigh));
  b.car.oil_temp_c = 125.0f;
  b.run(5100);
  TEST_ASSERT_TRUE(b.active(AlertId::kOilTempCritical));
  b.car.oil_temp_c = 104.0f;  // 110 - 5.6 = 104.4
  b.run(50);
  TEST_ASSERT_FALSE(b.active(AlertId::kOilTempCritical));
  TEST_ASSERT_FALSE(b.active(AlertId::kOilTempHigh));
}

void test_trans_temp_levels() {
  Bench b;
  warm(b);
  b.car.trans_temp_c = 121.0f;  // just under 250 F
  b.run(10000);
  TEST_ASSERT_FALSE(b.active(AlertId::kTransTempHigh));
  b.car.trans_temp_c = 122.0f;  // over 250 F, for 5 s
  b.run(4900);
  TEST_ASSERT_FALSE(b.active(AlertId::kTransTempHigh));
  b.run(200);
  TEST_ASSERT_TRUE(b.active(AlertId::kTransTempHigh));
  TEST_ASSERT_FALSE(b.active(AlertId::kTransTempCritical));
  b.car.trans_temp_c = 136.0f;  // over 275 F
  b.run(5100);
  dash::AlertView v = b.view();
  TEST_ASSERT_TRUE(v.has_critical);
  TEST_ASSERT_EQUAL(AlertId::kTransTempCritical, v.critical);
  TEST_ASSERT_FALSE(v.has_warning);  // the warning is superseded
  b.car.trans_temp_c = 129.0f;  // 135 - 5.6 = 129.4: back to the warning
  b.run(250);
  v = b.view();
  TEST_ASSERT_FALSE(v.has_critical);
  TEST_ASSERT_EQUAL(AlertId::kTransTempHigh, v.warning);
  b.car.trans_temp_c = 115.0f;  // 121.1 - 5.6 = 115.5
  b.run(250);
  TEST_ASSERT_FALSE(b.active(AlertId::kTransTempHigh));
}

void test_bad_trans_temp_gives_sensor_fault_only() {
  Bench b;
  warm(b);
  b.car.trans_temp_c = 150.0f;
  b.car.trans_temp_state = bench::kFault;
  b.run(6000);
  TEST_ASSERT_FALSE(b.active(AlertId::kTransTempHigh));
  TEST_ASSERT_FALSE(b.active(AlertId::kTransTempCritical));
  TEST_ASSERT_TRUE(b.active(dash::sensorFaultAlert(Sig::kTransTemp)));
}

void test_egt_alert_follows_the_hotter_bank() {
  Bench b;
  warm(b);
  b.car.egt2 = 880;  // only EGT cylinders 3-4 is hot
  b.run(2100);
  TEST_ASSERT_TRUE(b.active(AlertId::kEgtHigh));
  TEST_ASSERT_EQUAL_STRING("3-4", b.alerts.pairText(AlertId::kEgtHigh));
  b.car.egt2 = 600;
  b.run(500);
  TEST_ASSERT_FALSE(b.active(AlertId::kEgtHigh));
  // EGT 1-2 faulted: the other bank still raises it.
  b.car.egt_state = bench::kFault;
  b.car.egt2 = 880;
  b.run(2100);
  TEST_ASSERT_TRUE(b.active(AlertId::kEgtHigh));
}

void test_egt_high() {
  Bench b;
  warm(b);
  b.car.egt = 880;
  b.run(2100);
  TEST_ASSERT_TRUE(b.active(AlertId::kEgtHigh));
  b.car.egt = 850;  // inside 27.8 C hysteresis
  b.run(500);
  TEST_ASSERT_TRUE(b.active(AlertId::kEgtHigh));
  b.car.egt = 840;
  b.run(50);
  TEST_ASSERT_FALSE(b.active(AlertId::kEgtHigh));
}

// ---------------------------------------------------------------------------
// Mixture, electrical, fuel
// ---------------------------------------------------------------------------
void test_lean_only_under_load() {
  Bench b;
  warm(b);
  b.car.afr = 15.5f;
  b.car.map_kpa = 50.0f;  // cruise, light load
  b.run(1000);
  TEST_ASSERT_FALSE(b.active(AlertId::kLeanUnderLoad));
  b.car.map_kpa = 95.0f;
  b.run(600);
  TEST_ASSERT_TRUE(b.active(AlertId::kLeanUnderLoad));
  b.car.afr = 14.8f;  // between 14.5 and 15.0: stays
  b.run(200);
  TEST_ASSERT_TRUE(b.active(AlertId::kLeanUnderLoad));
  b.car.afr = 14.0f;
  b.run(50);
  TEST_ASSERT_FALSE(b.active(AlertId::kLeanUnderLoad));
}

void test_not_charging_needs_30_s_and_running() {
  Bench b;
  warm(b);
  b.car.batt_v = 12.4f;
  b.run(29000);
  TEST_ASSERT_FALSE(b.active(AlertId::kNotCharging));
  b.run(1500);
  TEST_ASSERT_TRUE(b.active(AlertId::kNotCharging));
  b.car.batt_v = 13.2f;
  b.run(500);
  TEST_ASSERT_TRUE(b.active(AlertId::kNotCharging));
  b.car.batt_v = 13.5f;
  b.run(600);
  TEST_ASSERT_FALSE(b.active(AlertId::kNotCharging));

  Bench off;
  off.car.rpm = 0;
  off.car.stopped_bit = true;
  off.car.batt_v = 12.4f;
  off.run(40000);
  TEST_ASSERT_FALSE(off.active(AlertId::kNotCharging));
}

void test_overcharging_is_critical_even_engine_off() {
  Bench b;
  b.car.rpm = 0;
  b.car.stopped_bit = true;
  b.car.batt_v = 15.4f;
  b.run(2600);
  TEST_ASSERT_TRUE(b.active(AlertId::kOvercharging));
  TEST_ASSERT_EQUAL(Ring::kFlashing, b.view().ring);
  b.car.batt_v = 14.6f;
  b.run(600);
  TEST_ASSERT_FALSE(b.active(AlertId::kOvercharging));
}

void test_low_fuel() {
  Bench b;
  warm(b);
  b.car.fuel_pct = 10.0f;
  b.run(9000);
  TEST_ASSERT_FALSE(b.active(AlertId::kLowFuel));
  b.run(1600);
  TEST_ASSERT_TRUE(b.active(AlertId::kLowFuel));
  b.car.fuel_pct = 14.0f;  // sloshing back up a bit: stays
  b.run(600);
  TEST_ASSERT_TRUE(b.active(AlertId::kLowFuel));
  b.car.fuel_pct = 40.0f;  // filled up
  b.run(600);
  TEST_ASSERT_FALSE(b.active(AlertId::kLowFuel));
}

void test_fuel_pressure_low_and_high_running_only() {
  Bench b;
  warm(b);
  b.car.fuel_psi = 1.5f;
  b.run(1100);
  TEST_ASSERT_TRUE(b.active(AlertId::kLowFuelPressure));
  b.car.fuel_psi = 2.2f;  // not yet back to 2.3
  b.run(200);
  TEST_ASSERT_TRUE(b.active(AlertId::kLowFuelPressure));
  b.car.fuel_psi = 2.6f;
  b.run(50);
  TEST_ASSERT_FALSE(b.active(AlertId::kLowFuelPressure));

  b.car.fuel_psi = 4.0f;
  b.run(1100);
  TEST_ASSERT_TRUE(b.active(AlertId::kHighFuelPressure));
  b.car.fuel_psi = 3.0f;
  b.run(50);
  TEST_ASSERT_FALSE(b.active(AlertId::kHighFuelPressure));

  // Key on, pump running, engine off: quiet
  b.car.rpm = 0;
  b.car.stopped_bit = true;
  b.car.fuel_psi = 4.0f;
  b.run(3000);
  TEST_ASSERT_FALSE(b.active(AlertId::kHighFuelPressure));
}

// ---------------------------------------------------------------------------
// Over-rev
// ---------------------------------------------------------------------------
void test_over_rev_no_hold_and_hysteresis() {
  Bench b;
  warm(b);
  // The distributor limits at 7500: the limiter holding there is normal.
  b.car.rpm = 7500;
  b.run(50);
  TEST_ASSERT_FALSE(b.active(AlertId::kOverRev));
  b.car.rpm = 7650;
  b.run(50);
  TEST_ASSERT_TRUE(b.active(AlertId::kOverRev));
  b.car.rpm = 7550;
  b.run(50);
  TEST_ASSERT_TRUE(b.active(AlertId::kOverRev));
  b.car.rpm = 7450;
  b.run(50);
  TEST_ASSERT_FALSE(b.active(AlertId::kOverRev));
}

void test_over_rev_on_rpm_fault() {
  Bench b;
  warm(b);
  b.car.rpm = 9000;
  b.car.rpm_state = bench::kFault;  // Node A: over its plausible limit
  b.run(50);
  TEST_ASSERT_TRUE(b.active(AlertId::kOverRev));
}

// Past Node A's plausible limit the RPM is sent as a fault, but the engine is
// very much running: the oil pressure watch must stay on.
void test_low_oil_stays_on_while_over_revving() {
  Bench b;
  warm(b);
  b.car.rpm = 9000;
  b.car.rpm_state = bench::kFault;
  b.car.oil_psi = 5.0f;
  b.run(1500);
  TEST_ASSERT_TRUE(b.store.engineRunning(b.now_us));
  TEST_ASSERT_TRUE(b.active(AlertId::kLowOilPressure));
}

// ---------------------------------------------------------------------------
// Node lost and sensor faults
// ---------------------------------------------------------------------------
void test_engine_node_lost_is_a_warning_and_hides_sensor_faults() {
  Bench b;
  warm(b);
  b.car.engine_node_on = false;
  b.run(3100);
  TEST_ASSERT_TRUE(b.active(AlertId::kNodeLostEngine));
  const dash::AlertView v = b.view();
  TEST_ASSERT_FALSE(v.has_critical);
  TEST_ASSERT_EQUAL(Ring::kNone, v.ring);
  TEST_ASSERT_TRUE(v.has_warning);
  TEST_ASSERT_EQUAL(AlertId::kNodeLostEngine, v.warning);
  TEST_ASSERT_EQUAL_STRING("ENGINE NODE LOST", dash::alertName(v.warning));
  TEST_ASSERT_EQUAL_UINT8(1, v.active);  // no sensor-fault pile-up
  TEST_ASSERT_FALSE(v.buzzer_on);

  b.car.engine_node_on = true;
  b.run(100);
  TEST_ASSERT_FALSE(b.active(AlertId::kNodeLostEngine));
}

void test_engine_node_never_seen_lost_after_3_s() {
  Bench b;
  b.car.engine_node_on = false;
  b.silence(2900);
  TEST_ASSERT_FALSE(b.active(AlertId::kNodeLostEngine));
  b.silence(200);
  TEST_ASSERT_TRUE(b.active(AlertId::kNodeLostEngine));
}

void test_unfitted_gps_node_never_lost() {
  Bench b;
  warm(b);
  TEST_ASSERT_FALSE(b.active(AlertId::kNodeLostGps));
  TEST_ASSERT_FALSE(b.active(AlertId::kNodeLostChassis));
}

void test_silent_frame_raises_sensor_fault_after_hold() {
  Bench b;
  warm(b);
  b.car.fluids_on = false;
  b.run(1000);  // stale after 150 ms, then 1 s hold
  TEST_ASSERT_FALSE(b.active(dash::sensorFaultAlert(Sig::kOil)));
  b.run(300);
  TEST_ASSERT_TRUE(b.active(dash::sensorFaultAlert(Sig::kOil)));
  TEST_ASSERT_TRUE(b.active(dash::sensorFaultAlert(Sig::kFuelPress)));
  TEST_ASSERT_TRUE(b.active(dash::sensorFaultAlert(Sig::kAfr)));
  TEST_ASSERT_EQUAL_STRING("SENSOR FAULT", dash::alertName(dash::sensorFaultAlert(Sig::kAfr)));
  TEST_ASSERT_EQUAL(Sig::kAfr, dash::alertSensor(dash::sensorFaultAlert(Sig::kAfr)));
  TEST_ASSERT_EQUAL_STRING("AFR", dash::sigName(Sig::kAfr));
  b.car.fluids_on = true;
  b.run(50);
  TEST_ASSERT_FALSE(b.active(dash::sensorFaultAlert(Sig::kOil)));
}

void test_not_fitted_sensor_never_warns() {
  Bench b;
  b.car.oil_state = bench::kNf;
  b.car.cht1_state = bench::kNf;
  b.car.cht2_state = bench::kNf;
  b.car.egt_state = bench::kNf;
  b.car.oil_psi = 0.0f;
  b.run(20000);
  TEST_ASSERT_EQUAL_UINT8(0, b.view().active);
}

// ---------------------------------------------------------------------------
// Acknowledge, ring, buzzer, LEDs, priority
// ---------------------------------------------------------------------------
void test_ring_flashes_at_2_hz_and_leds_follow() {
  Bench b;
  warm(b);
  b.car.batt_v = 15.5f;
  b.run(2050);  // pending from the first step, raised 2 s later (this step)
  TEST_ASSERT_TRUE(b.active(AlertId::kOvercharging));
  const int64_t t0 = b.now_us;  // raised now
  dash::AlertView v = b.alerts.view(t0);
  TEST_ASSERT_TRUE(v.ring_lit);
  TEST_ASSERT_TRUE(v.leds_override);
  TEST_ASSERT_TRUE(v.leds_red);
  v = b.alerts.view(t0 + 300000);
  TEST_ASSERT_FALSE(v.ring_lit);
  TEST_ASSERT_FALSE(v.leds_red);
  v = b.alerts.view(t0 + 520000);
  TEST_ASSERT_TRUE(v.ring_lit);
}

void test_buzzer_three_beeps_every_10_s() {
  Bench b;
  warm(b);
  b.car.batt_v = 15.5f;
  b.run(2050);
  const int64_t t0 = b.now_us;
  const int64_t on[] = {0, 50000, 200000, 450000, 10000000, 10250000};
  const int64_t off[] = {150000, 350000, 550000, 1000000, 9990000, 10600000};
  for (int64_t t : on) TEST_ASSERT_TRUE(b.alerts.view(t0 + t).buzzer_on);
  for (int64_t t : off) TEST_ASSERT_FALSE(b.alerts.view(t0 + t).buzzer_on);
}

void test_acknowledge_keeps_steady_ring_until_clear() {
  Bench b;
  warm(b);
  b.car.oil_psi = 4.0f;
  b.run(1100);
  b.alerts.acknowledge();
  dash::AlertView v = b.view();
  TEST_ASSERT_EQUAL(Ring::kSteady, v.ring);
  TEST_ASSERT_TRUE(v.ring_lit);
  TEST_ASSERT_TRUE(v.has_critical);
  TEST_ASSERT_FALSE(v.buzzer_on);
  TEST_ASSERT_FALSE(v.leds_override);
  // Still there 30 s later: cannot be dismissed while the fault is present
  b.run(30000);
  TEST_ASSERT_EQUAL(Ring::kSteady, b.view().ring);
  // Condition clears: ring goes
  b.car.oil_psi = 40.0f;
  b.run(50);
  TEST_ASSERT_EQUAL(Ring::kNone, b.view().ring);
}

void test_returning_alert_flashes_again() {
  Bench b;
  warm(b);
  b.car.oil_psi = 4.0f;
  b.run(1100);
  b.alerts.acknowledge();
  b.car.oil_psi = 40.0f;
  b.run(100);
  b.car.oil_psi = 4.0f;
  b.run(1100);
  const dash::AlertView v = b.view();
  TEST_ASSERT_EQUAL(Ring::kFlashing, v.ring);
  TEST_ASSERT_FALSE(b.alerts.acknowledged(AlertId::kLowOilPressure));
}

void test_new_critical_after_ack_flashes_again() {
  Bench b;
  warm(b);
  b.car.oil_psi = 4.0f;
  b.run(1100);
  b.alerts.acknowledge();
  TEST_ASSERT_EQUAL(Ring::kSteady, b.view().ring);
  b.car.batt_v = 15.5f;
  b.run(2100);
  const dash::AlertView v = b.view();
  TEST_ASSERT_EQUAL(Ring::kFlashing, v.ring);
  TEST_ASSERT_EQUAL(AlertId::kLowOilPressure, v.critical);  // oil stays on screen
  TEST_ASSERT_EQUAL_UINT8(1, v.others);
}

void test_low_oil_shows_first_whichever_raised_first() {
  Bench b;
  warm(b);
  b.car.batt_v = 15.5f;
  b.run(2100);
  b.car.oil_psi = 4.0f;
  b.run(1100);
  TEST_ASSERT_EQUAL(AlertId::kLowOilPressure, b.view().critical);
  b.car.oil_psi = 40.0f;  // oil back: the other critical takes the screen again
  b.run(200);
  TEST_ASSERT_EQUAL(AlertId::kOvercharging, b.view().critical);
}

void test_newest_critical_shows_without_low_oil() {
  Bench b;
  warm(b);
  b.car.batt_v = 15.5f;
  b.run(2100);
  b.car.cht2 = 265;
  b.run(3100);
  const dash::AlertView v = b.view();
  TEST_ASSERT_EQUAL(AlertId::kChtCritical, v.critical);
  TEST_ASSERT_EQUAL_UINT8(1, v.others);
}

void test_critical_beats_warning_and_counts_others() {
  Bench b;
  warm(b);
  b.car.fuel_pct = 5.0f;
  b.run(10100);
  b.car.oil_psi = 4.0f;
  b.run(1100);
  b.car.rpm = 8100;  // over-rev is newest, but only a warning
  b.car.oil_psi = 4.0f;
  b.run(50);
  const dash::AlertView v = b.view();
  TEST_ASSERT_EQUAL(AlertId::kLowOilPressure, v.critical);
  TEST_ASSERT_EQUAL(AlertId::kOverRev, v.warning);
  TEST_ASSERT_EQUAL_UINT8(3, v.active);
  TEST_ASSERT_EQUAL_UINT8(2, v.others);
}

void test_levels() {
  TEST_ASSERT_EQUAL(dash::Level::kCritical, dash::alertLevel(AlertId::kLowOilPressure));
  TEST_ASSERT_EQUAL(dash::Level::kCritical, dash::alertLevel(AlertId::kChtCritical));
  TEST_ASSERT_EQUAL(dash::Level::kCritical, dash::alertLevel(AlertId::kOilTempCritical));
  TEST_ASSERT_EQUAL(dash::Level::kCritical, dash::alertLevel(AlertId::kTransTempCritical));
  TEST_ASSERT_EQUAL(dash::Level::kWarning, dash::alertLevel(AlertId::kTransTempHigh));
  TEST_ASSERT_EQUAL(dash::Level::kCritical, dash::alertLevel(AlertId::kOvercharging));
  TEST_ASSERT_EQUAL(dash::Level::kWarning, dash::alertLevel(AlertId::kNodeLostEngine));
  TEST_ASSERT_EQUAL(dash::Level::kWarning, dash::alertLevel(AlertId::kLowFuelPressure));
  TEST_ASSERT_EQUAL(dash::Level::kWarning,
                    dash::alertLevel(dash::sensorFaultAlert(Sig::kOilTemp)));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_healthy_car_has_no_alerts);
  RUN_TEST(test_low_oil_raises_after_hold);
  RUN_TEST(test_low_oil_single_dip_does_not_fire);
  RUN_TEST(test_low_oil_hysteresis);
  RUN_TEST(test_low_oil_higher_limit_above_3000_rpm);
  RUN_TEST(test_low_oil_quiet_with_engine_off_and_first_3_s);
  RUN_TEST(test_bad_oil_data_gives_sensor_fault_not_low_oil);
  RUN_TEST(test_cht_warning_then_critical_supersedes);
  RUN_TEST(test_cht_uses_the_ok_head);
  RUN_TEST(test_oil_temp_levels);
  RUN_TEST(test_trans_temp_levels);
  RUN_TEST(test_bad_trans_temp_gives_sensor_fault_only);
  RUN_TEST(test_egt_high);
  RUN_TEST(test_egt_alert_follows_the_hotter_bank);
  RUN_TEST(test_lean_only_under_load);
  RUN_TEST(test_not_charging_needs_30_s_and_running);
  RUN_TEST(test_overcharging_is_critical_even_engine_off);
  RUN_TEST(test_low_fuel);
  RUN_TEST(test_fuel_pressure_low_and_high_running_only);
  RUN_TEST(test_over_rev_no_hold_and_hysteresis);
  RUN_TEST(test_over_rev_on_rpm_fault);
  RUN_TEST(test_low_oil_stays_on_while_over_revving);
  RUN_TEST(test_engine_node_lost_is_a_warning_and_hides_sensor_faults);
  RUN_TEST(test_engine_node_never_seen_lost_after_3_s);
  RUN_TEST(test_unfitted_gps_node_never_lost);
  RUN_TEST(test_silent_frame_raises_sensor_fault_after_hold);
  RUN_TEST(test_not_fitted_sensor_never_warns);
  RUN_TEST(test_ring_flashes_at_2_hz_and_leds_follow);
  RUN_TEST(test_buzzer_three_beeps_every_10_s);
  RUN_TEST(test_acknowledge_keeps_steady_ring_until_clear);
  RUN_TEST(test_returning_alert_flashes_again);
  RUN_TEST(test_new_critical_after_ack_flashes_again);
  RUN_TEST(test_low_oil_shows_first_whichever_raised_first);
  RUN_TEST(test_newest_critical_shows_without_low_oil);
  RUN_TEST(test_critical_beats_warning_and_counts_others);
  RUN_TEST(test_levels);
  return UNITY_END();
}
