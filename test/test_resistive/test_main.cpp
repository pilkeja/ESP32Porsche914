// Native unit tests for lib/p914_resistive: divider maths, sender tables
// (VDO oil temperature NTC, VDO fuel float), calibration limits, fault
// detection and debounce, filtering, and the ADS1115 register maths.
// No hardware calls.
//
// Run with: pio test -e native
#include <math.h>
#include <unity.h>

#include <resistive_math.h>

using p914::SignalState;
namespace fault = p914::fault;

namespace {

// Same values as src/config.h (the test cannot include it: it pulls in the
// board-side headers).
constexpr float kPullUp = 1000.0f;
constexpr float kRef = 3300.0f;

constexpr resistive::Point kOilTable[] = {
    {11.4f, 150.0f}, {22.4f, 120.0f}, {38.5f, 100.0f}, {70.1f, 80.0f},
    {134.0f, 60.0f}, {291.5f, 40.0f}, {700.0f, 20.0f}, {1900.0f, 0.0f},
};
constexpr resistive::Point kFuelTable[] = {{10.0f, 0.0f}, {180.0f, 100.0f}};

constexpr resistive::ChannelConfig kOil = {
    kOilTable, 8, true, kPullUp, 20000.0f, 3.0f, -30.0f, 160.0f, -30.0f, 160.0f, 0.3f, 3};
constexpr resistive::ChannelConfig kFuel = {
    kFuelTable, 2, false, kPullUp, 400.0f, 3.0f, -10.0f, 110.0f, 0.0f, 100.0f, 0.03f, 3};

constexpr resistive::Calibration kNoCal{};

// Sender voltage for a sender resistance on the 1 k pull-up.
float mvFor(float ohms, float ref = kRef) { return ref * ohms / (ohms + kPullUp); }

resistive::Result settle(resistive::Processor& p, float ohms,
                         const resistive::Calibration& cal = kNoCal) {
  resistive::Result r;
  for (int i = 0; i < 400; ++i) r = p.update(mvFor(ohms), kRef, cal);
  return r;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_sender_ohms_from_divider() {
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 1000.0f, resistive::senderOhms(1650.0f, 3300.0f, kPullUp));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, resistive::senderOhms(300.0f, 3300.0f, kPullUp));
  // Ratiometric: the same ohms whatever the rail.
  TEST_ASSERT_FLOAT_WITHIN(0.05f, 70.1f, resistive::senderOhms(mvFor(70.1f, 3100.0f), 3100.0f, kPullUp));
  TEST_ASSERT_EQUAL_FLOAT(0.0f, resistive::senderOhms(-2.0f, 3300.0f, kPullUp));
  TEST_ASSERT_TRUE(isinf(resistive::senderOhms(3300.0f, 3300.0f, kPullUp)));
  TEST_ASSERT_TRUE(isnan(resistive::senderOhms(NAN, 3300.0f, kPullUp)));
  TEST_ASSERT_TRUE(isnan(resistive::senderOhms(100.0f, 0.0f, kPullUp)));
}

void test_table_valid() {
  TEST_ASSERT_TRUE(resistive::tableValid(kOil));
  TEST_ASSERT_TRUE(resistive::tableValid(kFuel));
  static constexpr resistive::Point kBad[] = {{10.0f, 0.0f}, {10.0f, 100.0f}};
  const resistive::ChannelConfig bad = {kBad, 2, false, kPullUp, 400.0f, 3.0f,
                                        0.0f, 100.0f, 0.0f, 100.0f, 0.1f, 3};
  TEST_ASSERT_FALSE(resistive::tableValid(bad));
  TEST_ASSERT_TRUE(isnan(resistive::tableValue(50.0f, bad)));
  static constexpr resistive::Point kZero[] = {{0.0f, 0.0f}, {10.0f, 100.0f}};
  const resistive::ChannelConfig zero_log = {kZero, 2, true, kPullUp, 400.0f, 3.0f,
                                             0.0f, 100.0f, 0.0f, 100.0f, 0.1f, 3};
  TEST_ASSERT_FALSE(resistive::tableValid(zero_log));
}

void test_oil_table_points_and_log_interpolation() {
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, resistive::tableValue(38.5f, kOil));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 40.0f, resistive::tableValue(291.5f, kOil));
  // Geometric mean of 38.5 and 70.1 ohms sits half way in log(ohms): 90 C.
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 90.0f, resistive::tableValue(sqrtf(38.5f * 70.1f), kOil));
  // Hotter than the table: extrapolated past 150 C, not stuck at 150.
  TEST_ASSERT_TRUE(resistive::tableValue(8.0f, kOil) > 155.0f);
  // Colder than the table: below 0 C.
  TEST_ASSERT_TRUE(resistive::tableValue(3000.0f, kOil) < 0.0f);
}

void test_fuel_table_linear() {
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, resistive::tableValue(10.0f, kFuel));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 50.0f, resistive::tableValue(95.0f, kFuel));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, resistive::tableValue(180.0f, kFuel));
}

void test_calibration_limits() {
  TEST_ASSERT_TRUE(resistive::calibrationValid(kNoCal, kOil));
  TEST_ASSERT_TRUE(resistive::calibrationValid({-5.0f, 1.0f}, kOil));
  TEST_ASSERT_FALSE(resistive::calibrationValid({0.0f, 0.4f}, kOil));
  TEST_ASSERT_FALSE(resistive::calibrationValid({0.0f, 2.5f}, kOil));
  // Oil span 150 C: offset up to 37.5 C. Fuel span 100 %: up to 25 %.
  TEST_ASSERT_TRUE(resistive::calibrationValid({37.0f, 1.0f}, kOil));
  TEST_ASSERT_FALSE(resistive::calibrationValid({26.0f, 1.0f}, kFuel));
  TEST_ASSERT_FALSE(resistive::calibrationValid({NAN, 1.0f}, kFuel));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 150.0f, resistive::tableSpan(kOil));
}

void test_oil_temperature_reading() {
  resistive::Processor p(kOil);
  const resistive::Result r = settle(p, 51.0f);  // about 90 C
  TEST_ASSERT_EQUAL(SignalState::kOk, r.state);
  TEST_ASSERT_TRUE(r.publish);
  TEST_ASSERT_EQUAL_HEX8(fault::kNone, r.faults);
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 90.0f, r.value);
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 51.0f, r.ohms);
}

void test_fuel_level_reading_and_calibration() {
  resistive::Processor p(kFuel);
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 50.0f, settle(p, 95.0f).value);
  resistive::Processor q(kFuel);
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 45.0f, settle(q, 95.0f, {-5.0f, 1.0f}).value);
  // Clamped into 0-100 % while still plausible.
  resistive::Processor e(kFuel);
  const resistive::Result r = settle(e, 8.0f);
  TEST_ASSERT_EQUAL(SignalState::kOk, r.state);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, r.value);
}

void test_open_circuit_debounced() {
  resistive::Processor p(kOil);
  settle(p, 51.0f);
  // Wire off: the pin sits at the reference.
  resistive::Result r = p.update(kRef, kRef, kNoCal);
  TEST_ASSERT_FALSE(r.publish);
  r = p.update(kRef, kRef, kNoCal);
  TEST_ASSERT_FALSE(r.publish);
  r = p.update(kRef, kRef, kNoCal);
  TEST_ASSERT_TRUE(r.publish);
  TEST_ASSERT_EQUAL(SignalState::kFault, r.state);
  TEST_ASSERT_EQUAL_HEX8(fault::kOpenCircuit, r.faults);
  TEST_ASSERT_TRUE(isnan(r.value));
}

void test_single_glitch_is_ignored() {
  resistive::Processor p(kFuel);
  settle(p, 95.0f);
  resistive::Result r = p.update(0.0f, kRef, kNoCal);  // one bad read
  TEST_ASSERT_FALSE(r.publish);
  r = p.update(mvFor(95.0f), kRef, kNoCal);
  TEST_ASSERT_TRUE(r.publish);
  TEST_ASSERT_EQUAL(SignalState::kOk, r.state);
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 50.0f, r.value);
}

void test_short_to_ground() {
  resistive::Processor p(kFuel);
  resistive::Result r;
  for (int i = 0; i < 3; ++i) r = p.update(mvFor(1.0f), kRef, kNoCal);
  TEST_ASSERT_EQUAL(SignalState::kFault, r.state);
  TEST_ASSERT_EQUAL_HEX8(fault::kShortCircuit, r.faults);
}

void test_out_of_range_keeps_value() {
  resistive::Processor p(kOil);
  resistive::Result r;
  for (int i = 0; i < 3; ++i) r = p.update(mvFor(5.0f), kRef, kNoCal);  // over 160 C
  TEST_ASSERT_EQUAL(SignalState::kFault, r.state);
  TEST_ASSERT_EQUAL_HEX8(fault::kOutOfRange, r.faults);
  TEST_ASSERT_TRUE(r.value > 160.0f);
}

void test_comm_error_debounced_and_recovery_is_instant() {
  resistive::Processor p(kOil);
  settle(p, 51.0f);
  resistive::Result r;
  for (int i = 0; i < 3; ++i) r = p.updateBad(fault::kCommError);
  TEST_ASSERT_EQUAL(SignalState::kFault, r.state);
  TEST_ASSERT_EQUAL_HEX8(fault::kCommError, r.faults);
  TEST_ASSERT_FALSE(p.hasValue());
  // Back: the true value at once, not filtered up from the old one.
  r = p.update(mvFor(291.5f), kRef, kNoCal);
  TEST_ASSERT_EQUAL(SignalState::kOk, r.state);
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 40.0f, r.value);
}

void test_fuel_filter_is_slow() {
  resistive::Processor p(kFuel);
  settle(p, 95.0f);  // 50 %
  const resistive::Result r = p.update(mvFor(180.0f), kRef, kNoCal);  // slosh to full
  TEST_ASSERT_TRUE(r.value < 52.0f);
}

void test_ads1115_start_word() {
  // AIN0, +-4.096 V, single shot, 128 SPS, comparator off: 0xC383.
  TEST_ASSERT_EQUAL_HEX16(0xC383, ads1115::startWord(0, ads1115::Pga::k4096mV, ads1115::Rate::k128));
  TEST_ASSERT_EQUAL_HEX16(0xE383, ads1115::startWord(2, ads1115::Pga::k4096mV, ads1115::Rate::k128));
  TEST_ASSERT_EQUAL_HEX16(0xD583, ads1115::startWord(1, ads1115::Pga::k2048mV, ads1115::Rate::k128));
}

void test_ads1115_conversion_done() {
  const uint16_t start = ads1115::startWord(1, ads1115::Pga::k4096mV, ads1115::Rate::k128);
  TEST_ASSERT_TRUE(ads1115::conversionDone(start, start));
  TEST_ASSERT_FALSE(ads1115::conversionDone(start & 0x7FFF, start));  // still converting
  // Power-on default (chip reset): AIN0-AIN1 differential, 2.048 V.
  TEST_ASSERT_FALSE(ads1115::conversionDone(0x8583, start));
  // Another input.
  TEST_ASSERT_FALSE(ads1115::conversionDone(ads1115::startWord(0, ads1115::Pga::k4096mV,
                                                               ads1115::Rate::k128),
                                            start));
}

void test_ads1115_counts_to_mv() {
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.125f, ads1115::countsToMv(1, ads1115::Pga::k4096mV));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 3300.0f, ads1115::countsToMv(26400, ads1115::Pga::k4096mV));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, -4096.0f, ads1115::countsToMv(-32768, ads1115::Pga::k4096mV));
  TEST_ASSERT_EQUAL_UINT32(8594, ads1115::conversionUs(ads1115::Rate::k128));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_sender_ohms_from_divider);
  RUN_TEST(test_table_valid);
  RUN_TEST(test_oil_table_points_and_log_interpolation);
  RUN_TEST(test_fuel_table_linear);
  RUN_TEST(test_calibration_limits);
  RUN_TEST(test_oil_temperature_reading);
  RUN_TEST(test_fuel_level_reading_and_calibration);
  RUN_TEST(test_open_circuit_debounced);
  RUN_TEST(test_single_glitch_is_ignored);
  RUN_TEST(test_short_to_ground);
  RUN_TEST(test_out_of_range_keeps_value);
  RUN_TEST(test_comm_error_debounced_and_recovery_is_instant);
  RUN_TEST(test_fuel_filter_is_slow);
  RUN_TEST(test_ads1115_start_word);
  RUN_TEST(test_ads1115_conversion_done);
  RUN_TEST(test_ads1115_counts_to_mv);
  return UNITY_END();
}
