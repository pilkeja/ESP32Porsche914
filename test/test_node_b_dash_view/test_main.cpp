// Native unit tests for lib/p914_dash display model (dash_view): what each
// value looks like on the screens. No hardware calls.
//
// Run with: pio test -e native
#include <unity.h>

#include <cstring>

#include "../node_b_dash_bench.h"

using bench::Bench;
using dash::Tone;

void setUp() {}
void tearDown() {}

namespace {

struct Rig {
  explicit Rig(uint8_t fitted = bench::kEngineOnly) : b(fitted) {}

  dash::DashView view(dash::Units units = dash::Units::kImperial) {
    knock.update(b.store, b.now_us);
    knock_peaks.update(b.store, b.now_us);
    peaks.update(b.store, b.now_us);
    dash::ViewSources src;
    src.store = &b.store;
    src.alerts = &b.alerts;
    src.knock = &knock;
    src.knock_peaks = &knock_peaks;
    src.peaks = &peaks;
    src.settings.units = units;
    dash::DashView v;
    dash::buildView(src, b.now_us, v);
    return v;
  }

  Bench b;
  dash::KnockBars knock;
  dash::KnockPeaks knock_peaks;
  dash::Peaks peaks;
};

void cruise(bench::Car& c) {
  c.rpm = 3254;
  c.tps = 34.0f;
  c.map_kpa = 72.0f;
  c.oil_psi = 52.0f;
  c.fuel_psi = 2.7f;
  c.afr = 13.4f;
  c.cht1 = 188;
  c.cht2 = 196;
  c.egt = 705;
  c.batt_v = 14.2f;
  c.fuel_pct = 72.0f;
  c.oil_temp_c = 98.0f;
}

}  // namespace

void test_values_in_display_units_imperial() {
  Rig r;
  cruise(r.b.car);
  r.b.run(1000);
  const dash::DashView v = r.view();
  TEST_ASSERT_EQUAL_STRING("3250", v.rpm.text);  // nearest 10 RPM
  TEST_ASSERT_EQUAL_STRING("52", v.oil.text);
  TEST_ASSERT_EQUAL_STRING("208", v.oil_temp.text);  // 98 C
  TEST_ASSERT_EQUAL_STRING("2.7", v.fuel_press.text);
  TEST_ASSERT_EQUAL_STRING("385", v.cht.text);  // hotter head, 196 C
  TEST_ASSERT_EQUAL_UINT8(2, v.cht_head);
  TEST_ASSERT_EQUAL_STRING("1301", v.egt.text);  // 705 C
  TEST_ASSERT_EQUAL_STRING("13.4", v.afr.text);
  TEST_ASSERT_EQUAL_STRING("10.4", v.map.text);  // 72 kPa
  TEST_ASSERT_EQUAL_STRING("34", v.tps.text);
  TEST_ASSERT_EQUAL_STRING("14.2", v.battery.text);
  TEST_ASSERT_EQUAL_STRING("72", v.fuel_level.text);
  TEST_ASSERT_EQUAL_STRING("PSI", v.press_unit);
  TEST_ASSERT_EQUAL_STRING("\xC2\xB0" "F", v.temp_unit);
  TEST_ASSERT_EQUAL_STRING("MPH", v.speed_unit);
  TEST_ASSERT_EQUAL(Tone::kNormal, v.oil.tone);
  TEST_ASSERT_TRUE(v.oil.visible);
  TEST_ASSERT_TRUE(v.oil.has_value);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 52.0f / 80.0f, v.oil.fraction);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 3254.0f / 7500.0f, v.rpm.fraction);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 6500.0f / 7500.0f, v.shift_fraction);
}

void test_values_in_display_units_metric() {
  Rig r;
  cruise(r.b.car);
  r.b.run(1000);
  const dash::DashView v = r.view(dash::Units::kMetric);
  TEST_ASSERT_EQUAL_STRING("359", v.oil.text);  // 52 psi in kPa
  TEST_ASSERT_EQUAL_STRING("98", v.oil_temp.text);
  TEST_ASSERT_EQUAL_STRING("196", v.cht.text);
  TEST_ASSERT_EQUAL_STRING("72", v.map.text);
  TEST_ASSERT_EQUAL_STRING("KPA", v.press_unit);
  TEST_ASSERT_EQUAL_STRING("\xC2\xB0" "C", v.temp_unit);
  TEST_ASSERT_EQUAL_STRING("KM/H", v.speed_unit);
}

void test_not_fitted_is_hidden() {
  Rig r;
  r.b.car.egt_state = bench::kNf;
  r.b.run(1000);
  const dash::DashView v = r.view();
  TEST_ASSERT_FALSE(v.egt.visible);
  TEST_ASSERT_FALSE(v.egt.has_value);
  TEST_ASSERT_TRUE(v.oil.visible);
}

void test_stale_shows_grey_dashes() {
  Rig r;
  r.b.run(1000);
  r.b.car.fluids_on = false;  // 0x102 stops
  r.b.run(500);
  const dash::DashView v = r.view();
  TEST_ASSERT_TRUE(v.oil.visible);
  TEST_ASSERT_FALSE(v.oil.has_value);
  TEST_ASSERT_EQUAL(Tone::kStale, v.oil.tone);
  TEST_ASSERT_EQUAL_STRING("---", v.oil.text);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, v.oil.fraction);
}

void test_fault_keeps_value_in_amber() {
  Rig r;
  cruise(r.b.car);
  r.b.car.fuel_state = bench::kFault;
  r.b.run(2000);
  const dash::DashView v = r.view();
  TEST_ASSERT_EQUAL(Tone::kFault, v.fuel_press.tone);
  TEST_ASSERT_EQUAL_STRING("2.7", v.fuel_press.text);
  TEST_ASSERT_EQUAL_UINT32(1, v.fault_count);
  TEST_ASSERT_EQUAL(dash::Sig::kFuelPress, v.faults[0]);
  TEST_ASSERT_EQUAL_STRING("SENSOR FAULT FUEL PRESSURE", v.banner);
}

void test_warning_turns_value_amber_with_banner() {
  Rig r;
  cruise(r.b.car);
  r.b.car.oil_temp_c = 113.0f;  // over 110 C for 5 s
  r.b.run(6000);
  const dash::DashView v = r.view();
  TEST_ASSERT_EQUAL(Tone::kWarning, v.oil_temp.tone);
  TEST_ASSERT_TRUE(v.alert.has_warning);
  TEST_ASSERT_EQUAL_STRING("OIL TEMP HIGH", v.banner);
  TEST_ASSERT_EQUAL_STRING("235 \xC2\xB0" "F", v.banner_value);
  TEST_ASSERT_EQUAL(Tone::kNormal, v.oil.tone);
}

void test_trans_temp_warning_turns_its_tile_amber() {
  Rig r;
  cruise(r.b.car);
  r.b.car.trans_temp_c = 124.0f;  // over 121.1 C for 5 s
  r.b.run(6000);
  const dash::DashView v = r.view();
  TEST_ASSERT_EQUAL(Tone::kWarning, v.trans_temp.tone);
  TEST_ASSERT_EQUAL_STRING("TRANS TEMP HIGH", v.banner);
  TEST_ASSERT_EQUAL_STRING("255 \xC2\xB0" "F", v.banner_value);
  TEST_ASSERT_EQUAL(Tone::kNormal, v.oil_temp.tone);
}

void test_critical_turns_value_red_with_ring_text() {
  Rig r;
  cruise(r.b.car);
  r.b.run(4000);
  r.b.car.oil_psi = 4.0f;
  r.b.run(1500);
  const dash::DashView v = r.view();
  TEST_ASSERT_EQUAL(Tone::kCritical, v.oil.tone);
  TEST_ASSERT_EQUAL(dash::Ring::kFlashing, v.alert.ring);
  TEST_ASSERT_EQUAL_STRING("LOW OIL PRESSURE", v.ring_title);
  TEST_ASSERT_EQUAL_STRING("4 PSI", v.ring_value);
}

void test_speed_needs_gps_fix() {
  Rig r(bench::kEngineAndGps);
  r.b.car.gps_node_on = true;
  r.b.car.fix_type = 0;
  r.b.car.sats = 2;
  r.b.run(1000);
  dash::DashView v = r.view();
  TEST_ASSERT_TRUE(v.gps_fitted);
  TEST_ASSERT_FALSE(v.gps_fix);
  TEST_ASSERT_FALSE(v.speed.has_value);
  TEST_ASSERT_EQUAL_STRING("NO FIX", v.fix_text);
  TEST_ASSERT_EQUAL_UINT8(2, v.sats);

  r.b.car.fix_type = 3;
  r.b.car.sats = 11;
  r.b.car.speed_kph_x10 = 998;  // 99.8 km/h
  r.b.run(500);
  v = r.view();
  TEST_ASSERT_TRUE(v.gps_fix);
  TEST_ASSERT_EQUAL_STRING("62", v.speed.text);
  TEST_ASSERT_EQUAL_STRING("3D FIX", v.fix_text);
}

void test_speed_without_gps_node() {
  Rig r;  // Node C not fitted
  r.b.run(1000);
  const dash::DashView v = r.view();
  TEST_ASSERT_FALSE(v.gps_fitted);
  TEST_ASSERT_FALSE(v.speed.has_value);
  TEST_ASSERT_EQUAL_STRING("---", v.speed.text);
}

void test_charge_state() {
  Rig r;
  cruise(r.b.car);
  r.b.run(1000);
  TEST_ASSERT_EQUAL(dash::Charge::kCharging, r.view().charge);
  r.b.car.batt_v = 12.4f;
  r.b.run(600);
  TEST_ASSERT_EQUAL(dash::Charge::kNotCharging, r.view().charge);
  r.b.car.rpm = 0;
  r.b.car.stopped_bit = true;
  r.b.run(600);
  TEST_ASSERT_EQUAL(dash::Charge::kEngineOff, r.view().charge);
}

void test_cht_tile_shows_the_problem_head() {
  Rig r;
  cruise(r.b.car);  // head 2 hotter
  r.b.car.cht1_state = bench::kFault;
  r.b.run(1000);
  dash::DashView v = r.view();
  TEST_ASSERT_EQUAL_UINT8(1, v.cht_head);
  TEST_ASSERT_EQUAL(Tone::kFault, v.cht.tone);

  r.b.car.cht1_state = bench::kOk;
  r.b.car.cht2_state = bench::kNf;  // only one head fitted: still named
  r.b.run(1000);
  v = r.view();
  TEST_ASSERT_EQUAL_UINT8(1, v.cht_head);
  TEST_ASSERT_EQUAL_STRING("370", v.cht.text);  // 188 C
}

// One head (or bank) faulted while the other is over the limit: the one that
// is overheating still takes the alert colour on the Critical screen.
void test_alert_tone_stays_on_hot_side_when_other_faulted() {
  Rig r;
  cruise(r.b.car);
  r.b.car.cht1 = 280;
  r.b.car.cht2_state = bench::kFault;
  r.b.car.egt2 = 900;
  r.b.car.egt_state = bench::kFault;
  r.b.car.egt = 990;  // out of range high: a number, but not to be trusted
  r.b.run(5000);
  const dash::DashView v = r.view();
  TEST_ASSERT_TRUE(r.b.active(dash::AlertId::kChtCritical));
  TEST_ASSERT_EQUAL(Tone::kCritical, v.cht1.tone);
  TEST_ASSERT_EQUAL(Tone::kFault, v.cht2.tone);
  TEST_ASSERT_TRUE(r.b.active(dash::AlertId::kEgtHigh));
  TEST_ASSERT_EQUAL(Tone::kWarning, v.egt2.tone);
  TEST_ASSERT_EQUAL(Tone::kFault, v.egt.tone);
}

void test_second_egt_and_trans_temp() {
  Rig r;
  cruise(r.b.car);
  r.b.car.egt2 = 668;
  r.b.car.trans_temp_c = 88.0f;
  r.b.run(1000);
  dash::DashView v = r.view();
  TEST_ASSERT_TRUE(v.egt2.visible);
  TEST_ASSERT_TRUE(v.trans_temp.visible);
  TEST_ASSERT_EQUAL_STRING("1234", v.egt2.text);       // 668 C in F
  TEST_ASSERT_EQUAL_STRING("190", v.trans_temp.text);  // 88 C in F
  TEST_ASSERT_EQUAL(Tone::kNormal, v.egt2.tone);

  // The bank that is over the limit takes the EGT alert tone, the other stays normal.
  r.b.car.egt2 = 880;
  r.b.run(2100);
  v = r.view();
  TEST_ASSERT_EQUAL(Tone::kWarning, v.egt2.tone);
  TEST_ASSERT_EQUAL(Tone::kNormal, v.egt.tone);

  // Not fitted: both tiles are hidden.
  r.b.car.egt2_state = bench::kNf;
  r.b.car.trans_temp_state = bench::kNf;
  r.b.run(1000);
  v = r.view();
  TEST_ASSERT_FALSE(v.egt2.visible);
  TEST_ASSERT_FALSE(v.trans_temp.visible);
}

void test_node_supply_text() {
  Rig r;
  r.b.run(1000);
  dash::DashView v = r.view();  // no INA226: the frame says not fitted
  TEST_ASSERT_FALSE(v.supply_v.visible);
  TEST_ASSERT_FALSE(v.supply_a.visible);
  r.b.car.feed_v = 13.84f;
  r.b.car.feed_a = 1.46f;
  r.b.car.feed_v_state = r.b.car.feed_a_state = bench::kOk;
  r.b.run(1000);
  v = r.view();
  TEST_ASSERT_EQUAL_STRING("13.8", v.supply_v.text);
  TEST_ASSERT_EQUAL_STRING("1.5", v.supply_a.text);
  r.b.car.feed_v = 0.0f;  // on USB with the car supply off
  r.b.car.feed_a = -0.004f;
  r.b.run(1000);
  v = r.view();
  TEST_ASSERT_EQUAL_STRING("0.0", v.supply_v.text);
  TEST_ASSERT_EQUAL_STRING("0.0", v.supply_a.text);  // never "-0.0"
  TEST_ASSERT_EQUAL(dash::Tone::kNormal, v.supply_v.tone);
  r.b.car.feed_a = 8.19f;  // amps at the end of the shunt's range
  r.b.car.feed_a_state = bench::kFault;
  r.b.run(1000);
  v = r.view();
  TEST_ASSERT_EQUAL_STRING("8.2", v.supply_a.text);
  TEST_ASSERT_EQUAL(dash::Tone::kFault, v.supply_a.tone);
  TEST_ASSERT_EQUAL(dash::Tone::kNormal, v.supply_v.tone);
}

// The feed monitor is information only: a fault, a low voltage or a silent
// frame raises no alert and does not join the fault log.
void test_node_supply_never_alerts() {
  Rig r;
  r.b.car.feed_v = 5.0f;
  r.b.car.feed_v_state = r.b.car.feed_a_state = bench::kFault;
  r.b.run(10000);
  dash::DashView v = r.view();
  TEST_ASSERT_EQUAL_UINT8(0, v.alert.active);
  TEST_ASSERT_EQUAL_UINT(0, v.fault_count);
  r.b.car.feed_frame_on = false;
  r.b.run(10000);
  v = r.view();
  TEST_ASSERT_TRUE(v.supply_v.visible);
  TEST_ASSERT_FALSE(v.supply_v.has_value);
  TEST_ASSERT_EQUAL_STRING("---", v.supply_v.text);
  TEST_ASSERT_EQUAL_UINT8(0, v.alert.active);
  TEST_ASSERT_EQUAL_UINT(0, v.fault_count);
}

void test_waiting_for_engine_node() {
  Rig r;
  r.b.car.engine_node_on = false;
  r.b.run(1000);
  TEST_ASSERT_TRUE(r.view().waiting_engine);
  r.b.car.engine_node_on = true;
  r.b.run(100);
  TEST_ASSERT_FALSE(r.view().waiting_engine);
}

void test_nodes_on_diagnostics() {
  Rig r(bench::kEngineAndGps);
  r.b.run(500);
  dash::DashView v = r.view();
  TEST_ASSERT_TRUE(v.node[p914::kNodeEngine].online);
  TEST_ASSERT_EQUAL_STRING("RUNNING", v.node[p914::kNodeEngine].state);
  TEST_ASSERT_TRUE(v.node[p914::kNodeDash].fitted);
  TEST_ASSERT_FALSE(v.node[p914::kNodeKnock].fitted);
  TEST_ASSERT_TRUE(v.node[p914::kNodeGps].fitted);
  TEST_ASSERT_FALSE(v.node[p914::kNodeGps].online);
  r.b.run(3000);  // Node F never heard: lost after the grace time
  v = r.view();
  TEST_ASSERT_TRUE(v.node[p914::kNodeGps].lost);
  TEST_ASSERT_EQUAL_STRING("LOST", v.node[p914::kNodeGps].state);
}

void test_knock_text() {
  Rig r(bench::kEngineAndKnock);
  r.b.car.knock_node_on = true;
  r.b.car.ratio1_x10 = 14;
  r.b.run(500);
  const dash::DashView v = r.view();
  TEST_ASSERT_TRUE(v.knock[0].visible);
  TEST_ASSERT_EQUAL_STRING("1.4x", v.knock_text[0]);
  TEST_ASSERT_EQUAL_STRING("1.0x", v.knock_text[1]);
  TEST_ASSERT_TRUE(v.knock_peak_has[0]);
  TEST_ASSERT_EQUAL_STRING("1.4x", v.knock_peak_text[0]);
}

void test_counter_text_stays_short() {
  const struct {
    uint32_t count;
    const char* text;
  } cases[] = {{0, "0"},           {99999, "99999"},    {100000, "100k"},   {999999, "999k"},
               {1000000, "1.0M"},  {9999999, "9.9M"},   {10000000, "10M"},  {999999999, "999M"},
               {1000000000, "1.0G"}, {4294967295u, "4.2G"}};
  for (const auto& c : cases) {
    char out[12];
    dash::formatCount(c.count, out, sizeof(out));
    TEST_ASSERT_EQUAL_STRING(c.text, out);
  }
}

void test_reset_reason_text() {
  TEST_ASSERT_EQUAL_STRING("POWER ON", dash::resetReasonText(1));
  TEST_ASSERT_EQUAL_STRING("BROWNOUT", dash::resetReasonText(9));
  TEST_ASSERT_EQUAL_STRING("--", dash::resetReasonText(0xFF));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_values_in_display_units_imperial);
  RUN_TEST(test_values_in_display_units_metric);
  RUN_TEST(test_not_fitted_is_hidden);
  RUN_TEST(test_stale_shows_grey_dashes);
  RUN_TEST(test_fault_keeps_value_in_amber);
  RUN_TEST(test_warning_turns_value_amber_with_banner);
  RUN_TEST(test_trans_temp_warning_turns_its_tile_amber);
  RUN_TEST(test_critical_turns_value_red_with_ring_text);
  RUN_TEST(test_speed_needs_gps_fix);
  RUN_TEST(test_speed_without_gps_node);
  RUN_TEST(test_charge_state);
  RUN_TEST(test_cht_tile_shows_the_problem_head);
  RUN_TEST(test_alert_tone_stays_on_hot_side_when_other_faulted);
  RUN_TEST(test_second_egt_and_trans_temp);
  RUN_TEST(test_node_supply_text);
  RUN_TEST(test_node_supply_never_alerts);
  RUN_TEST(test_waiting_for_engine_node);
  RUN_TEST(test_nodes_on_diagnostics);
  RUN_TEST(test_knock_text);
  RUN_TEST(test_reset_reason_text);
  RUN_TEST(test_counter_text_stays_short);
  return UNITY_END();
}
