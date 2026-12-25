// Native unit tests for lib/p914_dash peaks (Peaks screen). No hardware calls.
//
// Run with: pio test -e native
#include <unity.h>

#include "../node_b_dash_bench.h"

using bench::Bench;
using dash::Peak;

void setUp() {}
void tearDown() {}

namespace {

void drive(Bench& b, dash::Peaks& p, uint32_t ms) {
  const int64_t end = b.now_us + static_cast<int64_t>(ms) * 1000;
  while (b.now_us < end) {
    b.run(50);
    p.update(b.store, b.now_us);
  }
}

}  // namespace

void test_nothing_before_a_reading() {
  Bench b;
  dash::Peaks p;
  p.update(b.store, b.now_us);
  TEST_ASSERT_FALSE(p.has(Peak::kMaxRpm));
  TEST_ASSERT_EQUAL_FLOAT(0.0f, p.value(Peak::kMaxRpm));
}

void test_tracks_highest_values() {
  Bench b;
  dash::Peaks p;
  b.car.rpm = 3000;
  b.car.cht1 = 180;
  b.car.cht2 = 200;
  b.car.egt = 700;
  b.car.oil_temp_c = 95.0f;
  drive(b, p, 500);
  b.car.rpm = 5800;
  b.car.cht1 = 210;
  b.car.egt = 780;
  b.car.oil_temp_c = 105.0f;
  drive(b, p, 500);
  b.car.rpm = 2500;
  b.car.cht1 = 170;
  drive(b, p, 500);
  TEST_ASSERT_EQUAL_FLOAT(5800.0f, p.value(Peak::kMaxRpm));
  TEST_ASSERT_EQUAL_FLOAT(210.0f, p.value(Peak::kMaxCht1));
  TEST_ASSERT_EQUAL_FLOAT(200.0f, p.value(Peak::kMaxCht2));
  TEST_ASSERT_EQUAL_FLOAT(780.0f, p.value(Peak::kMaxEgt));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 105.0f, p.value(Peak::kMaxOilTemp));
}

void test_tracks_highest_egt2() {
  Bench b;
  dash::Peaks p;
  b.car.egt2 = 650;
  drive(b, p, 500);
  b.car.egt2 = 820;
  drive(b, p, 500);
  b.car.egt2 = 700;
  drive(b, p, 500);
  TEST_ASSERT_EQUAL_FLOAT(820.0f, p.value(Peak::kMaxEgt2));
  b.car.egt2_state = bench::kFault;  // a faulted reading never sets a peak
  b.car.egt2 = 1000;
  drive(b, p, 500);
  TEST_ASSERT_EQUAL_FLOAT(820.0f, p.value(Peak::kMaxEgt2));
}

void test_min_oil_only_above_2000_rpm() {
  Bench b;
  dash::Peaks p;
  b.car.rpm = 900;  // idle: low oil pressure is normal, not counted
  b.car.oil_psi = 12.0f;
  drive(b, p, 500);
  TEST_ASSERT_FALSE(p.has(Peak::kMinOil));
  b.car.rpm = 3000;
  b.car.oil_psi = 45.0f;
  drive(b, p, 500);
  b.car.oil_psi = 38.0f;
  drive(b, p, 500);
  b.car.oil_psi = 50.0f;
  drive(b, p, 500);
  TEST_ASSERT_TRUE(p.has(Peak::kMinOil));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 38.0f, p.value(Peak::kMinOil));
}

void test_stale_or_fault_never_sets_a_peak() {
  Bench b;
  dash::Peaks p;
  b.car.egt = 600;
  drive(b, p, 500);
  b.car.egt = 1100;
  b.car.egt_state = bench::kFault;
  drive(b, p, 500);
  TEST_ASSERT_EQUAL_FLOAT(600.0f, p.value(Peak::kMaxEgt));
}

// Node A sends an RPM above 8500 as a fault and keeps the value: that over-rev
// is the peak worth seeing.
void test_over_rev_sets_the_rpm_peak() {
  Bench b;
  dash::Peaks p;
  b.car.rpm = 6000;
  drive(b, p, 500);
  b.car.rpm = 9100;
  b.car.rpm_state = bench::kFault;
  drive(b, p, 500);
  TEST_ASSERT_EQUAL_FLOAT(9100.0f, p.value(Peak::kMaxRpm));
}

void test_min_oil_still_tracked_during_over_rev() {
  Bench b;
  dash::Peaks p;
  b.car.rpm = 6000;
  b.car.oil_psi = 55.0f;
  drive(b, p, 500);
  b.car.rpm = 9100;
  b.car.rpm_state = bench::kFault;
  b.car.oil_psi = 20.0f;
  drive(b, p, 500);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 20.0f, p.value(Peak::kMinOil));
}

void test_reset_clears() {
  Bench b;
  dash::Peaks p;
  b.car.rpm = 5000;
  drive(b, p, 200);
  p.reset();
  TEST_ASSERT_FALSE(p.has(Peak::kMaxRpm));
  b.car.rpm = 2000;
  drive(b, p, 200);
  TEST_ASSERT_EQUAL_FLOAT(2000.0f, p.value(Peak::kMaxRpm));
}

void test_max_oil_pressure_and_top_speed() {
  Bench b;
  dash::Peaks p;
  b.car.rpm = 3000;
  b.car.oil_psi = 45.0f;
  b.car.gps_node_on = true;
  b.car.fix_type = 3;
  b.car.speed_kph_x10 = 800;
  drive(b, p, 500);
  b.car.oil_psi = 62.0f;
  b.car.speed_kph_x10 = 1200;
  drive(b, p, 500);
  b.car.oil_psi = 50.0f;
  b.car.speed_kph_x10 = 600;
  drive(b, p, 500);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 62.0f, p.value(Peak::kMaxOil));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 120.0f, p.value(Peak::kMaxSpeed));
}

void test_no_speed_peak_without_a_fix() {
  Bench b;
  dash::Peaks p;
  b.car.gps_node_on = true;
  b.car.fix_type = 1;  // no fix
  b.car.speed_kph_x10 = 900;
  drive(b, p, 500);
  TEST_ASSERT_FALSE(p.has(Peak::kMaxSpeed));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_nothing_before_a_reading);
  RUN_TEST(test_tracks_highest_values);
  RUN_TEST(test_tracks_highest_egt2);
  RUN_TEST(test_min_oil_only_above_2000_rpm);
  RUN_TEST(test_stale_or_fault_never_sets_a_peak);
  RUN_TEST(test_over_rev_sets_the_rpm_peak);
  RUN_TEST(test_min_oil_still_tracked_during_over_rev);
  RUN_TEST(test_reset_clears);
  RUN_TEST(test_max_oil_pressure_and_top_speed);
  RUN_TEST(test_no_speed_peak_without_a_fix);
  return UNITY_END();
}
