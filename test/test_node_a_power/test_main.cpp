// Native tests for lib/p914_power: ignition debounce and the key-off
// rules (when the SD logger records).
#include <power_rules.h>
#include <unity.h>

void setUp() {}
void tearDown() {}

void test_debounce_needs_samples_in_a_row() {
  power::Debounce d(4);
  TEST_ASSERT_TRUE(d.update(true));  // first reading taken as is
  TEST_ASSERT_TRUE(d.update(false));
  TEST_ASSERT_TRUE(d.update(false));
  TEST_ASSERT_TRUE(d.update(true));  // a glitch back resets the count
  TEST_ASSERT_TRUE(d.update(false));
  TEST_ASSERT_TRUE(d.update(false));
  TEST_ASSERT_TRUE(d.update(false));
  TEST_ASSERT_FALSE(d.update(false));  // fourth in a row
  TEST_ASSERT_FALSE(d.value());
}

constexpr uint32_t kCloseMs = 5000;

void test_key_on_records() {
  power::KeyOff k(kCloseMs);
  TEST_ASSERT_FALSE(k.recording());
  TEST_ASSERT_TRUE(k.update(0, true, true));
  TEST_ASSERT_EQUAL(power::State::kKeyOn, k.state());
  TEST_ASSERT_TRUE(k.recording());
  TEST_ASSERT_FALSE(k.update(50, true, false));
}

void test_key_off_waits_for_the_log_to_close() {
  power::KeyOff k(kCloseMs);
  k.update(0, true, false);
  TEST_ASSERT_TRUE(k.update(1000, false, false));
  TEST_ASSERT_EQUAL(power::State::kClosingLog, k.state());
  TEST_ASSERT_FALSE(k.recording());
  k.update(1500, false, false);
  TEST_ASSERT_EQUAL(power::State::kClosingLog, k.state());
  TEST_ASSERT_TRUE(k.update(1600, false, true));
  TEST_ASSERT_EQUAL(power::State::kKeyOff, k.state());
  TEST_ASSERT_FALSE(k.logCloseTimedOut());
  TEST_ASSERT_EQUAL_UINT32(1, k.keyOffs());
  TEST_ASSERT_EQUAL_UINT32(400, k.inStateMs(2000));
  TEST_ASSERT_FALSE(k.update(2000, false, true));
}

void test_log_close_gives_up_and_the_next_key_off_starts_clean() {
  power::KeyOff k(kCloseMs);
  k.update(0, true, false);
  k.update(1000, false, false);
  k.update(5999, false, false);
  TEST_ASSERT_EQUAL(power::State::kClosingLog, k.state());
  k.update(6000, false, false);
  TEST_ASSERT_EQUAL(power::State::kKeyOff, k.state());
  TEST_ASSERT_TRUE(k.logCloseTimedOut());
  k.update(7000, true, false);
  k.update(8000, false, false);
  TEST_ASSERT_FALSE(k.logCloseTimedOut());
  TEST_ASSERT_EQUAL_UINT32(2, k.keyOffs());
}

void test_key_on_while_closing_records_again() {
  power::KeyOff k(kCloseMs);
  k.update(0, true, false);
  k.update(1000, false, false);
  TEST_ASSERT_TRUE(k.update(1100, true, false));
  TEST_ASSERT_TRUE(k.recording());
}

void test_boot_with_the_key_off_never_records() {
  power::KeyOff k(kCloseMs);
  k.update(0, false, true);
  TEST_ASSERT_FALSE(k.recording());
  k.update(50, false, true);
  TEST_ASSERT_EQUAL(power::State::kKeyOff, k.state());
  TEST_ASSERT_FALSE(k.recording());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_debounce_needs_samples_in_a_row);
  RUN_TEST(test_key_on_records);
  RUN_TEST(test_key_off_waits_for_the_log_to_close);
  RUN_TEST(test_log_close_gives_up_and_the_next_key_off_starts_clean);
  RUN_TEST(test_key_on_while_closing_records_again);
  RUN_TEST(test_boot_with_the_key_off_never_records);
  return UNITY_END();
}
