// Native unit tests for lib/p914_supply: INA226 identification, register
// conversions (values from the TI data sheet SBOS547C) and the rules for not
// fitted, ok and fault. No hardware calls.
//
// Run with: pio test -e native
#include <unity.h>

#include <ina226_math.h>

using p914::SignalState;

void setUp() {}
void tearDown() {}

namespace {
constexpr float kShunt = 10.0f;  // mOhm, "R010"
ina226::Tracker makeTracker() { return ina226::Tracker(kShunt, 3); }
}  // namespace

void test_chip_ids() {
  TEST_ASSERT_TRUE(ina226::isIna226(0x5449, 0x2260));
  TEST_ASSERT_TRUE(ina226::isIna226(0x5449, 0x2261));   // the other revision in the data sheet
  TEST_ASSERT_FALSE(ina226::isIna226(0x5449, 0x2270));  // another TI chip
  TEST_ASSERT_FALSE(ina226::isIna226(0x0000, 0x2260));
  TEST_ASSERT_FALSE(ina226::isIna226(0xFFFF, 0xFFFF));  // nothing on the bus
}

void test_config_value() { TEST_ASSERT_EQUAL_HEX16(0x4727, ina226::kConfigValue); }

void test_bus_volts() {
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, ina226::busMv(0));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 12000.0f, ina226::busMv(9600));
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 40958.75f, ina226::busMv(0x7FFF));
}

void test_amps_from_shunt() {
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.25f, ina226::currentMa(1, kShunt));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 1500.0f, ina226::currentMa(6000, kShunt));
  // Data sheet example: 0x8300 is -80 mV, which is -8 A through 10 mOhm.
  TEST_ASSERT_FLOAT_WITHIN(0.01f, -8000.0f,
                           ina226::currentMa(static_cast<int16_t>(0x8300), kShunt));
}

void test_shunt_clipping() {
  TEST_ASSERT_TRUE(ina226::shuntClipped(static_cast<int16_t>(0x7FFF)));
  TEST_ASSERT_TRUE(ina226::shuntClipped(static_cast<int16_t>(0x8000)));
  TEST_ASSERT_FALSE(ina226::shuntClipped(0x7FFE));
  TEST_ASSERT_FALSE(ina226::shuntClipped(0));
}

void test_never_found_is_not_fitted_and_no_fault() {
  ina226::Tracker t = makeTracker();
  for (int i = 0; i < 300; ++i) t.onFailedRead();
  TEST_ASSERT_FALSE(t.hasReading());
  TEST_ASSERT_FALSE(t.lost());
  TEST_ASSERT_EQUAL(SignalState::kNotFitted, t.voltsState());
  TEST_ASSERT_EQUAL(SignalState::kNotFitted, t.ampsState());
  TEST_ASSERT_EQUAL_HEX8(p914::fault::kNone, t.faults());
}

void test_good_reading() {
  ina226::Tracker t = makeTracker();
  t.onReading(11040, 6000);  // 13.8 V, 1.5 A
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 13800.0f, t.millivolts());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 1500.0f, t.milliamps());
  TEST_ASSERT_EQUAL(SignalState::kOk, t.voltsState());
  TEST_ASSERT_EQUAL(SignalState::kOk, t.ampsState());
  TEST_ASSERT_EQUAL_HEX8(p914::fault::kNone, t.faults());
}

void test_zero_volts_is_not_a_fault() {
  ina226::Tracker t = makeTracker();
  t.onReading(0, 0);
  TEST_ASSERT_EQUAL(SignalState::kOk, t.voltsState());
  TEST_ASSERT_EQUAL(SignalState::kOk, t.ampsState());
  TEST_ASSERT_EQUAL_HEX8(p914::fault::kNone, t.faults());
}

void test_clipped_amps_fault_only_the_amps() {
  ina226::Tracker t = makeTracker();
  t.onReading(9600, INT16_MAX);
  TEST_ASSERT_EQUAL(SignalState::kOk, t.voltsState());
  TEST_ASSERT_EQUAL(SignalState::kFault, t.ampsState());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 8191.75f, t.milliamps());  // value kept
  TEST_ASSERT_EQUAL_HEX8(p914::fault::kOutOfRange, t.faults());
  TEST_ASSERT_FALSE(t.lost());
  t.onReading(9600, 6000);
  TEST_ASSERT_EQUAL(SignalState::kOk, t.ampsState());
  TEST_ASSERT_EQUAL_HEX8(p914::fault::kNone, t.faults());
}

void test_over_36_volts_faults_only_the_volts() {
  ina226::Tracker t = makeTracker();
  t.onReading(28800, 100);  // exactly 36 V
  TEST_ASSERT_EQUAL(SignalState::kOk, t.voltsState());
  t.onReading(28801, 100);
  TEST_ASSERT_EQUAL(SignalState::kFault, t.voltsState());
  TEST_ASSERT_EQUAL(SignalState::kOk, t.ampsState());
}

void test_three_failed_reads_are_a_fault_that_stays_until_it_answers() {
  ina226::Tracker t = makeTracker();
  t.onReading(9600, 6000);
  t.onFailedRead();
  t.onFailedRead();
  TEST_ASSERT_EQUAL(SignalState::kOk, t.voltsState());  // two in a row: ignored
  t.onReading(9600, 6000);                              // and the count starts again
  t.onFailedRead();
  t.onFailedRead();
  TEST_ASSERT_FALSE(t.lost());
  t.onFailedRead();
  TEST_ASSERT_TRUE(t.lost());
  for (int i = 0; i < 300; ++i) t.onFailedRead();
  TEST_ASSERT_TRUE(t.lost());
  TEST_ASSERT_EQUAL(SignalState::kFault, t.voltsState());
  TEST_ASSERT_EQUAL(SignalState::kFault, t.ampsState());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 12000.0f, t.millivolts());  // last values kept
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 1500.0f, t.milliamps());
  TEST_ASSERT_EQUAL_HEX8(p914::fault::kCommError, t.faults());
  t.onReading(9600, 4000);
  TEST_ASSERT_FALSE(t.lost());
  TEST_ASSERT_EQUAL(SignalState::kOk, t.ampsState());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_chip_ids);
  RUN_TEST(test_config_value);
  RUN_TEST(test_bus_volts);
  RUN_TEST(test_amps_from_shunt);
  RUN_TEST(test_shunt_clipping);
  RUN_TEST(test_never_found_is_not_fitted_and_no_fault);
  RUN_TEST(test_good_reading);
  RUN_TEST(test_zero_volts_is_not_a_fault);
  RUN_TEST(test_clipped_amps_fault_only_the_amps);
  RUN_TEST(test_over_36_volts_faults_only_the_volts);
  RUN_TEST(test_three_failed_reads_are_a_fault_that_stays_until_it_answers);
  return UNITY_END();
}
