// Native unit tests for the RPM needle smoothing (lib/p914_dash needle_glide).
//
// Run with: pio test -e native
#include <unity.h>

#include <cmath>

#include <needle_glide.h>

void setUp() {}
void tearDown() {}

constexpr int64_t kMs = 1000;

void test_first_reading_is_taken_at_once() {
  dash::NeedleGlide g(60.0f);
  TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.4f, g.update(true, 0.4f, 5 * kMs));
}

void test_time_constant() {
  dash::NeedleGlide g(60.0f);
  g.update(true, 0.0f, 0);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.632f, g.update(true, 1.0f, 60 * kMs));
}

void test_same_motion_at_any_frame_rate() {
  dash::NeedleGlide fast(60.0f);
  dash::NeedleGlide slow(60.0f);
  fast.update(true, 0.0f, 0);
  slow.update(true, 0.0f, 0);
  for (int t = 10; t <= 120; t += 10) fast.update(true, 1.0f, t * kMs);
  for (int t = 40; t <= 120; t += 40) slow.update(true, 1.0f, t * kMs);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, fast.position(), slow.position());
}

void test_never_overshoots_and_settles() {
  dash::NeedleGlide g(60.0f);
  g.update(true, 0.2f, 0);
  float last = 0.2f;
  for (int t = 20; t <= 1000; t += 20) {
    const float p = g.update(true, 0.8f, t * kMs);
    TEST_ASSERT_TRUE(p >= last && p <= 0.8f);
    last = p;
  }
  TEST_ASSERT_EQUAL_FLOAT(0.8f, last);
}

// The bench sweep (690 rpm/s) sampled at Node A's 50 Hz: every 20 ms frame
// must move forward, by a nearly even step.
void test_ramp_moves_evenly() {
  dash::NeedleGlide g(60.0f);
  g.update(true, 0.0f, 0);
  float last = 0.0f;
  for (int t = 20; t <= 2000; t += 20) {
    const int held = t / 40 * 40;  // readings arrive at half the frame rate
    const float p = g.update(true, static_cast<float>(held) / 10000.0f, t * kMs);
    if (t > 400) {
      const float step = p - last;
      TEST_ASSERT_TRUE(step > 0.0010f && step < 0.0030f);  // raw steps: 0 or 0.0040
    }
    last = p;
  }
}

void test_lost_reading_parks_the_needle() {
  dash::NeedleGlide g(60.0f);
  g.update(true, 0.7f, 0);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, g.update(false, 0.7f, 20 * kMs));
  TEST_ASSERT_EQUAL_FLOAT(0.5f, g.update(true, 0.5f, 40 * kMs));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_first_reading_is_taken_at_once);
  RUN_TEST(test_time_constant);
  RUN_TEST(test_same_motion_at_any_frame_rate);
  RUN_TEST(test_never_overshoots_and_settles);
  RUN_TEST(test_ramp_moves_evenly);
  RUN_TEST(test_lost_reading_parks_the_needle);
  return UNITY_END();
}
