// Native unit tests for the fixed-rate work in the UI loop (lib/p914_dash periodic).
//
// Run with: pio test -e native
#include <unity.h>

#include <periodic.h>

void setUp() {}
void tearDown() {}

constexpr int64_t kMs = 1000;
constexpr int64_t kVsyncUs = 15466;  // Node B's panel, about 65 Hz

void test_due_at_once_then_every_period() {
  dash::Periodic p(50);
  TEST_ASSERT_TRUE(p.due(1000 * kMs));
  TEST_ASSERT_FALSE(p.due(1049 * kMs));
  TEST_ASSERT_TRUE(p.due(1050 * kMs));
  TEST_ASSERT_FALSE(p.due(1099 * kMs));
  TEST_ASSERT_TRUE(p.due(1100 * kMs));
}

// Counting from "now" would run on every fourth vsync: 16 a second, not 20.
void test_keeps_the_rate_when_polled_by_vsync() {
  dash::Periodic p(50);
  int runs = 0;
  for (int64_t t = 0; t < 10000 * kMs; t += kVsyncUs) runs += p.due(t) ? 1 : 0;
  TEST_ASSERT_INT_WITHIN(1, 200, runs);
}

void test_long_pass_skips_missed_slots() {
  dash::Periodic p(50);
  TEST_ASSERT_TRUE(p.due(0));
  TEST_ASSERT_TRUE(p.due(270 * kMs));  // slots at 50-250 ms: one run, not five
  TEST_ASSERT_FALSE(p.due(299 * kMs));
  TEST_ASSERT_TRUE(p.due(300 * kMs));  // back on the original grid
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_due_at_once_then_every_period);
  RUN_TEST(test_keeps_the_rate_when_polled_by_vsync);
  RUN_TEST(test_long_pass_skips_missed_slots);
  return UNITY_END();
}
