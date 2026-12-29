// Native unit tests for lib/p914_motion: QMI8658 set-up values (data sheet
// 13-52-25), conversions and the rules for ok, not ready and fault.
//
// Run with: pio test -e native
#include <unity.h>

#include <qmi8658.h>

using p914::SignalState;

void setUp() {}
void tearDown() {}

namespace {
constexpr uint8_t kBad = 3;
// 1 g = 4096 = 0x1000 on z, -0.5 g on x, 100 deg/s = 6400 = 0x1900 on gyro z.
constexpr uint8_t kGood[qmi8658::kDataLen] = {0x00, 0xF8, 0, 0, 0x00, 0x10, 0, 0, 0, 0, 0x00, 0x19};
}  // namespace

void test_setup_values() {
  const uint8_t expected[][2] = {{0x02, 0x40}, {0x03, 0x23}, {0x04, 0x53}, {0x06, 0x11}, {0x08, 0x03}};
  TEST_ASSERT_EQUAL(5, sizeof(qmi8658::kSetup) / sizeof(qmi8658::kSetup[0]));
  for (int i = 0; i < 5; ++i) {
    TEST_ASSERT_EQUAL_HEX8(expected[i][0], qmi8658::kSetup[i].reg);
    TEST_ASSERT_EQUAL_HEX8(expected[i][1], qmi8658::kSetup[i].value);
  }
}

void test_conversions() {
  TEST_ASSERT_EQUAL_INT16(0, qmi8658::accelMg(0));
  TEST_ASSERT_EQUAL_INT16(1000, qmi8658::accelMg(4096));
  TEST_ASSERT_EQUAL_INT16(-1000, qmi8658::accelMg(-4096));
  TEST_ASSERT_EQUAL_INT16(8000, qmi8658::accelMg(INT16_MAX));
  TEST_ASSERT_EQUAL_INT16(-8000, qmi8658::accelMg(INT16_MIN));
  TEST_ASSERT_EQUAL_INT16(10, qmi8658::gyroDpsX10(64));
  TEST_ASSERT_EQUAL_INT16(-5120, qmi8658::gyroDpsX10(INT16_MIN));
}

void test_new_data_needs_both_sensors() {
  TEST_ASSERT_TRUE(qmi8658::hasNewData(0x03));
  TEST_ASSERT_FALSE(qmi8658::hasNewData(0x01));
  TEST_ASSERT_FALSE(qmi8658::hasNewData(0x02));
  TEST_ASSERT_FALSE(qmi8658::hasNewData(0x00));
}

void test_starts_not_ready() {
  const qmi8658::Tracker t(kBad);
  TEST_ASSERT_EQUAL(SignalState::kStale, t.accel().state);
  TEST_ASSERT_EQUAL(SignalState::kStale, t.gyro().state);
  TEST_ASSERT_EQUAL_INT16(p914::kNaI16, t.accel().z);
  TEST_ASSERT_FALSE(t.lost());
}

void test_good_reading() {
  qmi8658::Tracker t(kBad);
  t.onReading(kGood);
  TEST_ASSERT_EQUAL(SignalState::kOk, t.accel().state);
  TEST_ASSERT_EQUAL_INT16(-500, t.accel().x);
  TEST_ASSERT_EQUAL_INT16(0, t.accel().y);
  TEST_ASSERT_EQUAL_INT16(1000, t.accel().z);
  TEST_ASSERT_EQUAL(SignalState::kOk, t.gyro().state);
  TEST_ASSERT_EQUAL_INT16(0, t.gyro().x);
  TEST_ASSERT_EQUAL_INT16(1000, t.gyro().z);
}

void test_end_of_range_faults_only_that_sensor_and_keeps_the_value() {
  qmi8658::Tracker t(kBad);
  uint8_t data[qmi8658::kDataLen] = {0xFF, 0x7F};
  t.onReading(data);
  TEST_ASSERT_EQUAL(SignalState::kFault, t.accel().state);
  TEST_ASSERT_EQUAL_INT16(8000, t.accel().x);
  TEST_ASSERT_EQUAL(SignalState::kOk, t.gyro().state);
}

void test_missed_readings_never_hold_an_old_value() {
  qmi8658::Tracker t(kBad);
  t.onReading(kGood);
  t.onMissedReading();
  TEST_ASSERT_EQUAL(SignalState::kStale, t.accel().state);
  TEST_ASSERT_EQUAL_INT16(p914::kNaI16, t.accel().z);
  TEST_ASSERT_EQUAL_INT16(p914::kNaI16, t.gyro().z);
  t.onMissedReading();
  TEST_ASSERT_FALSE(t.lost());
  t.onMissedReading();
  TEST_ASSERT_TRUE(t.lost());
  TEST_ASSERT_EQUAL(SignalState::kFault, t.accel().state);
  TEST_ASSERT_EQUAL(SignalState::kFault, t.gyro().state);
  for (int i = 0; i < 300; ++i) t.onMissedReading();
  TEST_ASSERT_TRUE(t.lost());
  t.onReading(kGood);
  TEST_ASSERT_FALSE(t.lost());
  TEST_ASSERT_EQUAL(SignalState::kOk, t.accel().state);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_setup_values);
  RUN_TEST(test_conversions);
  RUN_TEST(test_new_data_needs_both_sensors);
  RUN_TEST(test_starts_not_ready);
  RUN_TEST(test_good_reading);
  RUN_TEST(test_end_of_range_faults_only_that_sensor_and_keeps_the_value);
  RUN_TEST(test_missed_readings_never_hold_an_old_value);
  return UNITY_END();
}
