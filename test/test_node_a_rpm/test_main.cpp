// Native unit tests for lib/p914_rpm: period to rpm, glitch rejection,
// engine-stopped timeout, over-rev and filtering. No hardware calls.
//
// Run with: pio test -e native
#include <unity.h>

#include <rpm_math.h>

namespace {

// Same values as src/node_a/config.h (the test cannot include it: it pulls in the
// board-side headers).
constexpr float kPulsesPerRev = 2.0f;
constexpr uint32_t kTimeoutUs = 250000;
constexpr float kMaxValid = 8500.0f;
constexpr float kAlpha = 0.3f;
constexpr size_t kGlitchWindow = 5;
constexpr uint32_t kMinGapUs = 1500;

constexpr rpm::Config kCfg = {kPulsesPerRev, kTimeoutUs, kMaxValid, kAlpha, kGlitchWindow};

// Feed edges every `period_us` starting at `t0`, `n` edges. Returns the time
// of the last edge.
int64_t feed(rpm::EdgeWindow& w, int64_t t0, uint32_t period_us, int n) {
  int64_t t = t0;
  for (int i = 0; i < n; ++i) {
    t = t0 + static_cast<int64_t>(i) * period_us;
    rpm::onEdge(w, t, kMinGapUs, kTimeoutUs);
  }
  return t;
}

}  // namespace

void setUp() {}
void tearDown() {}

// ---------------------------------------------------------------------------
// Period to rpm
// ---------------------------------------------------------------------------
void test_period_to_rpm() {
  // 100 Hz at 2 pulses/rev (the Wokwi clock) = 3000 rpm.
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 3000.0f, rpm::rpmFromPeriodUs(10000.0f, 2.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 900.0f, rpm::rpmFromPeriodUs(33333.33f, 2.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 8500.0f, rpm::rpmFromPeriodUs(3529.41f, 2.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 6000.0f, rpm::rpmFromPeriodUs(10000.0f, 1.0f));
}

void test_period_to_rpm_invalid_inputs_are_zero() {
  TEST_ASSERT_EQUAL_FLOAT(0.0f, rpm::rpmFromPeriodUs(0.0f, 2.0f));
  TEST_ASSERT_EQUAL_FLOAT(0.0f, rpm::rpmFromPeriodUs(-5.0f, 2.0f));
  TEST_ASSERT_EQUAL_FLOAT(0.0f, rpm::rpmFromPeriodUs(10000.0f, 0.0f));
}

// ---------------------------------------------------------------------------
// Edge capture
// ---------------------------------------------------------------------------
void test_first_edge_gives_no_period() {
  rpm::EdgeWindow w;
  rpm::onEdge(w, 1000, kMinGapUs, kTimeoutUs);
  TEST_ASSERT_TRUE(w.have_edge);
  TEST_ASSERT_EQUAL_UINT32(0, w.last_period_us);
  TEST_ASSERT_EQUAL_UINT32(0, w.count);
}

void test_edges_accumulate_periods() {
  rpm::EdgeWindow w;
  feed(w, 0, 10000, 4);  // 3 periods
  TEST_ASSERT_EQUAL_UINT32(3, w.count);
  TEST_ASSERT_EQUAL_UINT32(30000, static_cast<uint32_t>(w.sum_us));
  TEST_ASSERT_EQUAL_UINT32(10000, w.last_period_us);
}

void test_glitch_is_counted_and_ignored() {
  rpm::EdgeWindow w;
  rpm::onEdge(w, 0, kMinGapUs, kTimeoutUs);
  rpm::onEdge(w, 500, kMinGapUs, kTimeoutUs);    // 500 us after: glitch
  rpm::onEdge(w, 1499, kMinGapUs, kTimeoutUs);   // still inside the gap: glitch
  rpm::onEdge(w, 10000, kMinGapUs, kTimeoutUs);  // real edge, period from t=0
  TEST_ASSERT_EQUAL_UINT32(2, w.glitches);
  TEST_ASSERT_EQUAL_UINT32(1, w.count);
  TEST_ASSERT_EQUAL_UINT32(10000, w.last_period_us);
}

void test_edge_at_min_gap_is_accepted() {
  rpm::EdgeWindow w;
  rpm::onEdge(w, 0, kMinGapUs, kTimeoutUs);
  rpm::onEdge(w, kMinGapUs, kMinGapUs, kTimeoutUs);
  TEST_ASSERT_EQUAL_UINT32(0, w.glitches);
  TEST_ASSERT_EQUAL_UINT32(kMinGapUs, w.last_period_us);
}

void test_edge_after_long_gap_restarts() {
  rpm::EdgeWindow w;
  feed(w, 0, 10000, 3);
  rpm::onEdge(w, 5000000, kMinGapUs, kTimeoutUs);  // 5 s later: engine restarted
  TEST_ASSERT_EQUAL_UINT32(0, w.last_period_us);
  TEST_ASSERT_TRUE(w.last_edge_us == 5000000);
}

void test_drain_resets_window_keeps_reference() {
  rpm::EdgeWindow w;
  feed(w, 0, 10000, 3);
  w.glitches = 4;
  const rpm::EdgeWindow s = rpm::drain(w);
  TEST_ASSERT_EQUAL_UINT32(2, s.count);
  TEST_ASSERT_EQUAL_UINT32(4, s.glitches);
  TEST_ASSERT_EQUAL_UINT32(0, w.count);
  TEST_ASSERT_EQUAL_UINT32(0, static_cast<uint32_t>(w.sum_us));
  TEST_ASSERT_EQUAL_UINT32(0, w.glitches);
  TEST_ASSERT_TRUE(w.have_edge);
  TEST_ASSERT_EQUAL_UINT32(10000, w.last_period_us);
}

// ---------------------------------------------------------------------------
// Processor
// ---------------------------------------------------------------------------
void test_no_edges_is_stopped_not_fault() {
  rpm::Processor p(kCfg);
  rpm::EdgeWindow w;
  const rpm::Output o = p.update(w, 1000000);
  TEST_ASSERT_TRUE(o.stopped);
  TEST_ASSERT_FALSE(o.over_rev);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, o.rpm);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, o.rpm_raw);
}

void test_steady_3000_rpm() {
  rpm::Processor p(kCfg);
  rpm::EdgeWindow w;
  const int64_t last = feed(w, 0, 10000, 3);
  const rpm::Output o = p.update(rpm::drain(w), last + 5000);
  TEST_ASSERT_FALSE(o.stopped);
  TEST_ASSERT_FALSE(o.over_rev);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 3000.0f, o.rpm_raw);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 3000.0f, o.rpm);  // first reading seeds the filter
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 10000.0f, o.period_us);
}

void test_empty_window_uses_last_period() {
  // Idle at 900 rpm: 33.3 ms between edges, so most 20 ms samples see none.
  rpm::Processor p(kCfg);
  rpm::EdgeWindow w;
  const int64_t last = feed(w, 0, 33333, 2);
  p.update(rpm::drain(w), last + 1000);
  const rpm::Output o = p.update(rpm::drain(w), last + 21000);  // no new edge
  TEST_ASSERT_FALSE(o.stopped);
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 900.0f, o.rpm_raw);
}

void test_timeout_means_stopped_and_resets_filter() {
  rpm::Processor p(kCfg);
  rpm::EdgeWindow w;
  const int64_t last = feed(w, 0, 10000, 5);
  p.update(rpm::drain(w), last + 1000);

  // Just inside the timeout: still running.
  rpm::Output o = p.update(rpm::drain(w), last + kTimeoutUs);
  TEST_ASSERT_FALSE(o.stopped);

  // Past the timeout: stopped, rpm 0, no fault.
  o = p.update(rpm::drain(w), last + kTimeoutUs + 1);
  TEST_ASSERT_TRUE(o.stopped);
  TEST_ASSERT_FALSE(o.over_rev);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, o.rpm);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, o.period_us);

  // Restart at 1500 rpm: the filter starts fresh instead of ramping from 3000.
  const int64_t t0 = last + 2000000;
  const int64_t last2 = feed(w, t0, 20000, 3);
  o = p.update(rpm::drain(w), last2 + 1000);
  TEST_ASSERT_FALSE(o.stopped);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 1500.0f, o.rpm);
}

void test_single_edge_after_stop_is_still_stopped() {
  rpm::Processor p(kCfg);
  rpm::EdgeWindow w;
  feed(w, 0, 10000, 3);
  p.update(rpm::drain(w), 25000);
  rpm::onEdge(w, 3000000, kMinGapUs, kTimeoutUs);  // first edge of a new run
  const rpm::Output o = p.update(rpm::drain(w), 3001000);
  TEST_ASSERT_TRUE(o.stopped);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, o.rpm);
}

void test_over_rev_is_flagged_and_value_kept() {
  rpm::Processor p(kCfg);
  rpm::EdgeWindow w;
  const int64_t last = feed(w, 0, 3000, 6);  // 10000 rpm
  const rpm::Output o = p.update(rpm::drain(w), last + 500);
  TEST_ASSERT_TRUE(o.over_rev);
  TEST_ASSERT_FALSE(o.stopped);
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 10000.0f, o.rpm_raw);
}

void test_max_valid_rpm_is_not_over_rev() {
  rpm::Processor p(kCfg);
  rpm::EdgeWindow w;
  const int64_t last = feed(w, 0, 3600, 4);  // 8333 rpm
  const rpm::Output o = p.update(rpm::drain(w), last + 500);
  TEST_ASSERT_FALSE(o.over_rev);
}

void test_ema_filters_a_step() {
  rpm::Processor p(kCfg);
  rpm::EdgeWindow w;
  int64_t last = feed(w, 0, 20000, 3);  // 1500 rpm
  p.update(rpm::drain(w), last + 1000);
  last = feed(w, last + 10000, 10000, 2);  // jump to 3000 rpm
  const rpm::Output o = p.update(rpm::drain(w), last + 1000);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 3000.0f, o.rpm_raw);
  // 1500 + 0.3 * (3000 - 1500) = 1950
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 1950.0f, o.rpm);
}

void test_glitches_summed_over_window_then_expire() {
  rpm::Processor p(kCfg);
  rpm::EdgeWindow w;
  w.glitches = 3;
  rpm::Output o = p.update(rpm::drain(w), 0);
  TEST_ASSERT_EQUAL_UINT32(3, o.glitches_in_window);
  w.glitches = 2;
  o = p.update(rpm::drain(w), 20000);
  TEST_ASSERT_EQUAL_UINT32(5, o.glitches_in_window);
  // Window of 5 samples: after 5 more clean samples the count is back to 0.
  for (int i = 0; i < 5; ++i) o = p.update(rpm::drain(w), 40000 + i * 20000);
  TEST_ASSERT_EQUAL_UINT32(0, o.glitches_in_window);
}

void test_glitch_window_is_clamped() {
  rpm::Config c = kCfg;
  c.glitch_window_samples = 0;  // treated as 1
  rpm::Processor p(c);
  rpm::EdgeWindow w;
  w.glitches = 7;
  TEST_ASSERT_EQUAL_UINT32(7, p.update(rpm::drain(w), 0).glitches_in_window);
  TEST_ASSERT_EQUAL_UINT32(0, p.update(rpm::drain(w), 20000).glitches_in_window);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_period_to_rpm);
  RUN_TEST(test_period_to_rpm_invalid_inputs_are_zero);
  RUN_TEST(test_first_edge_gives_no_period);
  RUN_TEST(test_edges_accumulate_periods);
  RUN_TEST(test_glitch_is_counted_and_ignored);
  RUN_TEST(test_edge_at_min_gap_is_accepted);
  RUN_TEST(test_edge_after_long_gap_restarts);
  RUN_TEST(test_drain_resets_window_keeps_reference);
  RUN_TEST(test_no_edges_is_stopped_not_fault);
  RUN_TEST(test_steady_3000_rpm);
  RUN_TEST(test_empty_window_uses_last_period);
  RUN_TEST(test_timeout_means_stopped_and_resets_filter);
  RUN_TEST(test_single_edge_after_stop_is_still_stopped);
  RUN_TEST(test_over_rev_is_flagged_and_value_kept);
  RUN_TEST(test_max_valid_rpm_is_not_over_rev);
  RUN_TEST(test_ema_filters_a_step);
  RUN_TEST(test_glitches_summed_over_window_then_expire);
  RUN_TEST(test_glitch_window_is_clamped);
  return UNITY_END();
}
