// Native tests for lib/p914_power: ignition debounce and the key-off hold
// rules for the latched telemetry supply.
#include <power_rules.h>
#include <unity.h>

void setUp() {}
void tearDown() {}

namespace {

power::Inputs keyOn(uint32_t t) {
  power::Inputs in;
  in.now_ms = t;
  in.key_on = true;
  return in;
}

power::Inputs keyOff(uint32_t t, bool log_closed = true, bool ota = false, bool session = false) {
  power::Inputs in;
  in.now_ms = t;
  in.key_on = false;
  in.log_closed = log_closed;
  in.ota_pending = ota;
  in.session_wanted = session;
  return in;
}

}  // namespace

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

void test_key_on_holds_and_records() {
  power::Hold h;
  TEST_ASSERT_FALSE(h.holdOn());
  TEST_ASSERT_TRUE(h.update(keyOn(0)));
  TEST_ASSERT_EQUAL(power::State::kKeyOn, h.state());
  TEST_ASSERT_TRUE(h.holdOn());
  TEST_ASSERT_TRUE(h.recording());
}

void test_key_off_closes_log_then_releases() {
  power::Hold h;
  h.update(keyOn(0));
  h.update(keyOff(1000, false));
  TEST_ASSERT_EQUAL(power::State::kClosingLog, h.state());
  TEST_ASSERT_TRUE(h.holdOn());  // still powered while the file closes
  TEST_ASSERT_FALSE(h.recording());
  h.update(keyOff(1500, false));
  TEST_ASSERT_EQUAL(power::State::kClosingLog, h.state());
  h.update(keyOff(1600, true));
  TEST_ASSERT_EQUAL(power::State::kReleased, h.state());
  TEST_ASSERT_FALSE(h.holdOn());
  TEST_ASSERT_EQUAL(power::Release::kLogClosed, h.lastRelease());
  TEST_ASSERT_EQUAL_UINT32(1, h.keyOffs());
}

void test_log_close_timeout_releases_anyway() {
  power::Hold h;
  h.update(keyOn(0));
  h.update(keyOff(1000, false));
  h.update(keyOff(5999, false));
  TEST_ASSERT_EQUAL(power::State::kClosingLog, h.state());
  h.update(keyOff(6000, false));
  TEST_ASSERT_EQUAL(power::State::kReleased, h.state());
  TEST_ASSERT_EQUAL(power::Release::kLogCloseTimeout, h.lastRelease());
}

void test_garage_session_keeps_the_hold_until_it_ends() {
  power::Hold h;
  h.update(keyOn(0));
  h.update(keyOff(1000, false, false, true));
  h.update(keyOff(1100, true, false, true));
  TEST_ASSERT_EQUAL(power::State::kGarage, h.state());
  TEST_ASSERT_TRUE(h.holdOn());
  h.update(keyOff(30u * 60u * 1000u, true, false, true));
  TEST_ASSERT_EQUAL(power::State::kGarage, h.state());
  h.update(keyOff(30u * 60u * 1000u + 100u, true, false, false));
  TEST_ASSERT_EQUAL(power::State::kReleased, h.state());
  TEST_ASSERT_EQUAL(power::Release::kGarageEnded, h.lastRelease());
}

void test_garage_hold_has_its_own_cap_once_per_key_off() {
  power::Limits lim;
  power::Hold h(lim);
  h.update(keyOn(0));
  h.update(keyOff(1000, true, false, true));
  h.update(keyOff(1100, true, false, true));
  TEST_ASSERT_EQUAL(power::State::kGarage, h.state());
  const uint32_t t_end = 1100 + lim.garage_max_ms;
  h.update(keyOff(t_end, true, false, true));
  TEST_ASSERT_EQUAL(power::State::kReleased, h.state());
  TEST_ASSERT_EQUAL(power::Release::kGarageMaxTime, h.lastRelease());
  // Still wanted (a stuck request): no second hold until the key has been on.
  h.update(keyOff(t_end + 100, true, false, true));
  TEST_ASSERT_EQUAL(power::State::kReleased, h.state());
  h.update(keyOn(t_end + 200));
  h.update(keyOff(t_end + 300, true, false, true));
  h.update(keyOff(t_end + 400, true, false, true));
  TEST_ASSERT_EQUAL(power::State::kGarage, h.state());
}

void test_pending_update_holds_until_confirmed() {
  power::Hold h;
  // Restart into a new firmware during a garage session: boots with the key off.
  h.update(keyOff(0, true, true, false));
  TEST_ASSERT_EQUAL(power::State::kClosingLog, h.state());
  h.update(keyOff(50, true, true, false));
  TEST_ASSERT_EQUAL(power::State::kOtaConfirm, h.state());
  TEST_ASSERT_TRUE(h.holdOn());
  h.update(keyOff(60000, true, true, false));
  TEST_ASSERT_EQUAL(power::State::kOtaConfirm, h.state());
  h.update(keyOff(60050, true, false, false));
  TEST_ASSERT_EQUAL(power::State::kReleased, h.state());
  TEST_ASSERT_EQUAL(power::Release::kOtaDone, h.lastRelease());
}

void test_pending_update_then_garage() {
  power::Hold h;
  h.update(keyOff(0, true, true, true));
  h.update(keyOff(50, true, true, true));
  TEST_ASSERT_EQUAL(power::State::kOtaConfirm, h.state());
  h.update(keyOff(60050, true, false, true));
  TEST_ASSERT_EQUAL(power::State::kGarage, h.state());
}

void test_pending_update_times_out() {
  power::Limits lim;
  power::Hold h(lim);
  h.update(keyOff(0, true, true));
  h.update(keyOff(50, true, true));
  h.update(keyOff(50 + lim.ota_hold_ms, true, true));
  TEST_ASSERT_EQUAL(power::State::kReleased, h.state());
  TEST_ASSERT_EQUAL(power::Release::kOtaTimeout, h.lastRelease());
}

void test_key_on_wins_from_any_state() {
  power::Hold h;
  h.update(keyOn(0));
  h.update(keyOff(100, true, false, true));
  h.update(keyOff(200, true, false, true));
  TEST_ASSERT_EQUAL(power::State::kGarage, h.state());
  TEST_ASSERT_TRUE(h.update(keyOn(300)));
  TEST_ASSERT_EQUAL(power::State::kKeyOn, h.state());
  TEST_ASSERT_TRUE(h.recording());
  TEST_ASSERT_FALSE(h.update(keyOn(400)));
}

void test_bench_session_after_release_takes_the_hold() {
  power::Hold h;
  h.update(keyOff(0));
  h.update(keyOff(50));
  TEST_ASSERT_EQUAL(power::State::kReleased, h.state());
  h.update(keyOff(5000, true, false, true));  // `wifi on` on a bench board
  TEST_ASSERT_EQUAL(power::State::kGarage, h.state());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_debounce_needs_samples_in_a_row);
  RUN_TEST(test_key_on_holds_and_records);
  RUN_TEST(test_key_off_closes_log_then_releases);
  RUN_TEST(test_log_close_timeout_releases_anyway);
  RUN_TEST(test_garage_session_keeps_the_hold_until_it_ends);
  RUN_TEST(test_garage_hold_has_its_own_cap_once_per_key_off);
  RUN_TEST(test_pending_update_holds_until_confirmed);
  RUN_TEST(test_pending_update_then_garage);
  RUN_TEST(test_pending_update_times_out);
  RUN_TEST(test_key_on_wins_from_any_state);
  RUN_TEST(test_bench_session_after_release_takes_the_hold);
  return UNITY_END();
}
