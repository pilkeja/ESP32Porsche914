// Native unit tests for the dash's knock display (lib/p914_dash): the store's
// 0x110 handling and event counting, the KNOCK / HEAVY KNOCK alerts with
// their side, knock sensor faults and Node E lost, the Engine tuning bars
// and the knock part of the Peaks screen. Monitor only: nothing here sends
// anything. No hardware calls.
//
// Run with: pio test -e native
#include <unity.h>

#include <cmath>

#include "../node_b_dash_bench.h"

using bench::Bench;
using dash::AlertId;
using dash::KnockBarColour;
using dash::KnockSide;
using dash::Ring;
using dash::Sig;
using p914::KnockLevel;

void setUp() {}
void tearDown() {}

namespace {

// Engine and Node E fitted and running for 5 s, quiet engine.
Bench makeCar() {
  Bench b(bench::kEngineAndKnock);
  b.car.knock_node_on = true;
  b.run(5000);
  return b;
}

}  // namespace

// ---------------------------------------------------------------------------
// Store
// ---------------------------------------------------------------------------
void test_store_reads_knock_ratio_and_threshold() {
  Bench b = makeCar();
  b.car.ratio1_x10 = 14;
  b.car.ratio2_x10 = 31;
  b.run(100);
  const dash::Reading r1 = b.store.read(Sig::kKnock1, b.now_us);
  const dash::Reading r2 = b.store.read(Sig::kKnock2, b.now_us);
  TEST_ASSERT_EQUAL(p914::SignalState::kOk, r1.state);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.4f, r1.value);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 3.1f, r2.value);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 2.0f, b.store.knockThreshold(b.now_us));
  TEST_ASSERT_EQUAL(KnockLevel::kNone, b.store.knockLevel(b.now_us));
  TEST_ASSERT_EQUAL_UINT8(p914::kNodeKnock, dash::sigNode(Sig::kKnock1));
  TEST_ASSERT_EQUAL_STRING("KNOCK 1-2", dash::sigName(Sig::kKnock1));
  TEST_ASSERT_EQUAL_STRING("KNOCK 3-4", dash::sigName(Sig::kKnock2));
}

void test_store_no_spark_keeps_ok_without_value() {
  Bench b = makeCar();
  b.car.ratio1_x10 = p914::kNaU8;  // listening, no spark this 50 ms (idle)
  b.run(100);
  const dash::Reading r = b.store.read(Sig::kKnock1, b.now_us);
  TEST_ASSERT_EQUAL(p914::SignalState::kOk, r.state);
  TEST_ASSERT_TRUE(std::isnan(r.value));
}

void test_store_counts_events_across_wrap() {
  Bench b = makeCar();
  b.car.events1 = 250;
  b.run(50);  // first jump from 0 to 250 counts (frames were continuous)
  const uint32_t start = b.store.knockEvents(0);
  b.car.events1 = 3;  // wrapped: 250 -> 255 -> 0 -> 3 = 9 events
  b.run(50);
  TEST_ASSERT_EQUAL_UINT32(start + 9, b.store.knockEvents(0));
  TEST_ASSERT_EQUAL_UINT32(0, b.store.knockEvents(1));
  TEST_ASSERT_EQUAL_INT64(b.now_us, b.store.knockLastEventUs(0));
  TEST_ASSERT_EQUAL_INT64(-1, b.store.knockLastEventUs(1));
}

void test_store_restart_gap_does_not_count() {
  Bench b = makeCar();
  b.car.events1 = 100;
  b.run(50);
  const uint32_t before = b.store.knockEvents(0);
  // Node E restarts: 0x110 silent for 1 s, then its counter starts again.
  b.car.knock_frame_on = false;
  b.run(1000);
  b.car.knock_frame_on = true;
  b.car.events1 = 2;
  b.run(50);
  TEST_ASSERT_EQUAL_UINT32(before, b.store.knockEvents(0));
  b.car.events1 = 4;
  b.run(50);
  TEST_ASSERT_EQUAL_UINT32(before + 2, b.store.knockEvents(0));
}

void test_store_level_unknown_when_frame_stops() {
  Bench b = makeCar();
  b.car.knock_level = KnockLevel::kKnock;
  b.run(100);
  TEST_ASSERT_EQUAL(KnockLevel::kKnock, b.store.knockLevel(b.now_us));
  b.car.knock_frame_on = false;
  b.run(200);
  TEST_ASSERT_EQUAL(KnockLevel::kUnknown, b.store.knockLevel(b.now_us));
  TEST_ASSERT_TRUE(std::isnan(b.store.knockThreshold(b.now_us)));
}

// ---------------------------------------------------------------------------
// Alerts
// ---------------------------------------------------------------------------
void test_quiet_engine_has_no_alerts() {
  Bench b = makeCar();
  TEST_ASSERT_EQUAL_UINT8(0, b.view().active);
}

void test_knock_warning_names_side() {
  Bench b = makeCar();
  b.car.knock_level = KnockLevel::kKnock;
  b.car.events2 = 1;
  b.car.ratio2_x10 = 26;
  b.run(50);  // no hold: Node E already debounces
  TEST_ASSERT_TRUE(b.active(AlertId::kKnock));
  const dash::AlertView v = b.view();
  TEST_ASSERT_TRUE(v.has_warning);
  TEST_ASSERT_FALSE(v.has_critical);
  TEST_ASSERT_EQUAL(AlertId::kKnock, v.warning);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 2.6f, v.warning_value);
  TEST_ASSERT_EQUAL(KnockSide::kCyl34, b.alerts.knockSide());
  TEST_ASSERT_EQUAL_STRING("KNOCK CYL 3-4",
                           dash::knockAlertText(AlertId::kKnock, b.alerts.knockSide()));
  TEST_ASSERT_EQUAL(dash::Level::kWarning, dash::alertLevel(AlertId::kKnock));
}

void test_knock_both_sides_says_knock() {
  Bench b = makeCar();
  b.car.knock_level = KnockLevel::kKnock;
  b.car.events1 = 1;
  b.car.events2 = 1;
  b.run(50);
  TEST_ASSERT_EQUAL(KnockSide::kUnknown, b.alerts.knockSide());
  TEST_ASSERT_EQUAL_STRING("KNOCK", dash::knockAlertText(AlertId::kKnock, b.alerts.knockSide()));
}

void test_knock_side_forgets_old_events() {
  Bench b = makeCar();
  b.car.knock_level = KnockLevel::kKnock;
  b.car.events1 = 1;
  b.run(50);
  TEST_ASSERT_EQUAL(KnockSide::kCyl12, b.alerts.knockSide());
  b.run(2100);  // no new events on bank 1 for over 2 s
  b.car.events2 = 1;
  b.run(50);
  TEST_ASSERT_EQUAL(KnockSide::kCyl34, b.alerts.knockSide());
}

void test_knock_clears_when_level_returns_to_zero() {
  Bench b = makeCar();
  b.car.knock_level = KnockLevel::kKnock;
  b.run(100);
  TEST_ASSERT_TRUE(b.active(AlertId::kKnock));
  b.car.knock_level = KnockLevel::kNone;
  b.run(50);
  TEST_ASSERT_FALSE(b.active(AlertId::kKnock));
}

void test_heavy_knock_is_critical_ring_and_supersedes_knock() {
  Bench b = makeCar();
  b.car.knock_level = KnockLevel::kHeavy;
  b.car.events1 = 5;
  b.car.ratio1_x10 = 40;
  b.run(50);
  TEST_ASSERT_TRUE(b.active(AlertId::kHeavyKnock));
  TEST_ASSERT_TRUE(b.active(AlertId::kKnock));
  const dash::AlertView v = b.view();
  TEST_ASSERT_TRUE(v.has_critical);
  TEST_ASSERT_EQUAL(AlertId::kHeavyKnock, v.critical);
  TEST_ASSERT_EQUAL(Ring::kFlashing, v.ring);
  TEST_ASSERT_TRUE(v.leds_override);
  TEST_ASSERT_FALSE(v.has_warning);  // plain KNOCK is not shown as well
  TEST_ASSERT_EQUAL_UINT8(1, v.active);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 4.0f, v.critical_value);
  TEST_ASSERT_EQUAL_STRING("HEAVY KNOCK CYL 1-2",
                           dash::knockAlertText(AlertId::kHeavyKnock, b.alerts.knockSide()));
}

void test_heavy_knock_drops_back_to_knock_then_clears() {
  Bench b = makeCar();
  b.car.knock_level = KnockLevel::kHeavy;
  b.run(100);
  b.alerts.acknowledge();
  TEST_ASSERT_EQUAL(Ring::kSteady, b.view().ring);
  b.car.knock_level = KnockLevel::kKnock;
  b.run(50);
  TEST_ASSERT_FALSE(b.active(AlertId::kHeavyKnock));
  const dash::AlertView v = b.view();
  TEST_ASSERT_EQUAL(Ring::kNone, v.ring);
  TEST_ASSERT_EQUAL(AlertId::kKnock, v.warning);
  b.car.knock_level = KnockLevel::kNone;
  b.run(50);
  TEST_ASSERT_EQUAL_UINT8(0, b.view().active);
}

void test_returning_heavy_knock_flashes_again() {
  Bench b = makeCar();
  b.car.knock_level = KnockLevel::kHeavy;
  b.run(100);
  b.alerts.acknowledge();
  b.car.knock_level = KnockLevel::kNone;
  b.run(100);
  b.car.knock_level = KnockLevel::kHeavy;
  b.run(50);
  TEST_ASSERT_EQUAL(Ring::kFlashing, b.view().ring);
}

void test_unknown_level_raises_nothing() {
  Bench b = makeCar();
  b.car.knock_level = KnockLevel::kUnknown;
  b.run(500);
  TEST_ASSERT_FALSE(b.active(AlertId::kKnock));
  TEST_ASSERT_FALSE(b.active(AlertId::kHeavyKnock));
}

void test_not_ready_bank_is_not_a_sensor_fault() {
  Bench b = makeCar();
  // Engine stopped: Node E reports both banks stale (not listening).
  b.car.bank1_state = bench::kStale;
  b.car.bank2_state = bench::kStale;
  b.car.ratio1_x10 = p914::kNaU8;
  b.car.ratio2_x10 = p914::kNaU8;
  b.run(3000);
  TEST_ASSERT_FALSE(b.active(dash::sensorFaultAlert(Sig::kKnock1)));
  TEST_ASSERT_FALSE(b.active(dash::sensorFaultAlert(Sig::kKnock2)));
  TEST_ASSERT_EQUAL_UINT8(0, b.view().active);
}

void test_faulted_bank_is_a_sensor_fault() {
  Bench b = makeCar();
  b.car.bank1_state = bench::kFault;
  b.run(1100);
  TEST_ASSERT_TRUE(b.active(dash::sensorFaultAlert(Sig::kKnock1)));
  TEST_ASSERT_EQUAL(Sig::kKnock1, dash::alertSensor(b.view().warning));
  TEST_ASSERT_EQUAL_STRING("SENSOR FAULT", dash::alertName(b.view().warning));
}

void test_knock_frame_silent_is_a_sensor_fault() {
  Bench b = makeCar();
  b.car.knock_frame_on = false;  // heartbeat still arrives
  b.run(1500);
  TEST_ASSERT_TRUE(b.active(dash::sensorFaultAlert(Sig::kKnock1)));
  TEST_ASSERT_FALSE(b.active(AlertId::kNodeLostKnock));
}

void test_knock_node_lost_warning() {
  Bench b = makeCar();
  b.car.knock_node_on = false;
  b.run(3100);
  TEST_ASSERT_TRUE(b.active(AlertId::kNodeLostKnock));
  TEST_ASSERT_EQUAL_STRING("KNOCK NODE LOST", dash::alertName(AlertId::kNodeLostKnock));
  // The node-lost banner covers its sensors.
  TEST_ASSERT_FALSE(b.active(dash::sensorFaultAlert(Sig::kKnock1)));
  TEST_ASSERT_FALSE(b.active(AlertId::kKnock));
  b.car.knock_node_on = true;
  b.run(100);
  TEST_ASSERT_FALSE(b.active(AlertId::kNodeLostKnock));
}

void test_knock_node_not_fitted_stays_quiet() {
  Bench b;  // engine only: Node E not fitted, never heard
  b.run(5000);
  TEST_ASSERT_EQUAL_UINT8(0, b.view().active);
  TEST_ASSERT_FALSE(b.store.fitted(Sig::kKnock1));
}

void test_bank_not_fitted_is_hidden_and_quiet() {
  Bench b = makeCar();
  b.car.bank2_state = bench::kNf;
  b.car.ratio2_x10 = p914::kNaU8;
  b.run(2000);
  TEST_ASSERT_FALSE(b.store.fitted(Sig::kKnock2));
  TEST_ASSERT_FALSE(b.active(dash::sensorFaultAlert(Sig::kKnock2)));
  dash::KnockBars bars;
  bars.update(b.store, b.now_us);
  TEST_ASSERT_TRUE(bars.bar(0).visible);
  TEST_ASSERT_FALSE(bars.bar(1).visible);
}

// ---------------------------------------------------------------------------
// Engine tuning bars
// ---------------------------------------------------------------------------
void test_bar_scale_and_colours() {
  Bench b = makeCar();
  dash::KnockBars bars;
  b.car.ratio1_x10 = 8;   // 0.4 of a 2.0 threshold: green
  b.car.ratio2_x10 = 30;  // 1.5x threshold: red
  b.run(50);
  bars.update(b.store, b.now_us);
  TEST_ASSERT_FALSE(bars.bar(0).dashes);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.2f, bars.bar(0).fill);  // 0.8 of 4.0
  TEST_ASSERT_EQUAL(KnockBarColour::kGreen, bars.bar(0).colour);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.75f, bars.bar(1).fill);
  TEST_ASSERT_EQUAL(KnockBarColour::kRed, bars.bar(1).colour);
  b.car.ratio1_x10 = 16;  // 0.8x threshold (1.6x): amber
  b.car.ratio2_x10 = 100; // past the end: bar full
  b.run(50);
  bars.update(b.store, b.now_us);
  TEST_ASSERT_EQUAL(KnockBarColour::kAmber, bars.bar(0).colour);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, bars.bar(1).fill);
}

void test_amber_starts_at_one_and_a_half() {
  Bench b = makeCar();
  dash::KnockBars bars;
  b.car.ratio1_x10 = 14;
  b.car.ratio2_x10 = 15;
  b.run(50);
  bars.update(b.store, b.now_us);
  TEST_ASSERT_EQUAL(KnockBarColour::kGreen, bars.bar(0).colour);
  TEST_ASSERT_EQUAL(KnockBarColour::kAmber, bars.bar(1).colour);
}

void test_bar_uses_threshold_from_frame() {
  Bench b = makeCar();
  b.car.threshold_x10 = 30;  // 3.0x
  b.car.ratio1_x10 = 30;
  b.run(50);
  dash::KnockBars bars;
  bars.update(b.store, b.now_us);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.5f, bars.bar(0).fill);
  TEST_ASSERT_EQUAL(KnockBarColour::kAmber, bars.bar(0).colour);  // at, not above
}

void test_bar_holds_peak_for_one_second() {
  Bench b = makeCar();
  dash::KnockBars bars;
  b.car.ratio1_x10 = 30;
  b.run(50);
  bars.update(b.store, b.now_us);
  b.car.ratio1_x10 = 10;
  for (int i = 0; i < 19; ++i) {  // 950 ms
    b.run(50);
    bars.update(b.store, b.now_us);
  }
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 3.0f, bars.bar(0).peak_ratio);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.75f, bars.bar(0).peak);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.25f, bars.bar(0).fill);
  TEST_ASSERT_EQUAL(KnockBarColour::kRed, bars.bar(0).colour);
  b.run(50);
  bars.update(b.store, b.now_us);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, bars.bar(0).peak_ratio);
  // 1.0x (a healthy engine) is under 1.5x: green.
  TEST_ASSERT_EQUAL(KnockBarColour::kGreen, bars.bar(0).colour);
}

void test_bar_no_spark_counts_as_zero() {
  Bench b = makeCar();
  dash::KnockBars bars;
  b.car.ratio1_x10 = p914::kNaU8;
  b.run(50);
  bars.update(b.store, b.now_us);
  TEST_ASSERT_FALSE(bars.bar(0).dashes);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, bars.bar(0).fill);
}

void test_bar_dashes_when_not_listening_or_lost() {
  Bench b = makeCar();
  dash::KnockBars bars;
  b.car.bank1_state = bench::kStale;
  b.car.ratio1_x10 = p914::kNaU8;
  b.run(50);
  bars.update(b.store, b.now_us);
  TEST_ASSERT_TRUE(bars.bar(0).visible);
  TEST_ASSERT_TRUE(bars.bar(0).dashes);
  TEST_ASSERT_FALSE(bars.bar(1).dashes);
  b.car.knock_node_on = false;
  b.run(3100);
  bars.update(b.store, b.now_us);
  TEST_ASSERT_TRUE(bars.bar(1).dashes);
}

void test_segment_colours_and_lit_count() {
  // 16 segments over 0-2x threshold: 6 green (to 0.75x threshold), 2 amber,
  // 8 red.
  constexpr size_t n = 16;
  size_t green = 0, amber = 0, red = 0;
  for (size_t i = 0; i < n; ++i) {
    switch (dash::knockSegmentColour(i, n)) {
      case KnockBarColour::kGreen: ++green; break;
      case KnockBarColour::kAmber: ++amber; break;
      case KnockBarColour::kRed: ++red; break;
    }
  }
  TEST_ASSERT_EQUAL_UINT32(6, green);
  TEST_ASSERT_EQUAL_UINT32(2, amber);
  TEST_ASSERT_EQUAL_UINT32(8, red);
  TEST_ASSERT_EQUAL_UINT32(0, dash::knockSegmentsLit(0.0f, n));
  TEST_ASSERT_EQUAL_UINT32(8, dash::knockSegmentsLit(0.5f, n));
  TEST_ASSERT_EQUAL_UINT32(16, dash::knockSegmentsLit(1.5f, n));
  TEST_ASSERT_EQUAL_UINT32(0, dash::knockSegmentsLit(NAN, n));
}

// ---------------------------------------------------------------------------
// Peaks screen
// ---------------------------------------------------------------------------
void test_peaks_track_max_and_events_until_reset() {
  Bench b = makeCar();
  dash::KnockPeaks peaks;
  peaks.update(b.store, b.now_us);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, peaks.maxRatio(0));
  b.car.ratio1_x10 = 35;
  b.car.events1 = 3;
  b.run(50);
  peaks.update(b.store, b.now_us);
  b.car.ratio1_x10 = 12;
  b.car.events1 = 5;
  b.run(50);
  peaks.update(b.store, b.now_us);
  TEST_ASSERT_TRUE(peaks.hasMax(0));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 3.5f, peaks.maxRatio(0));
  TEST_ASSERT_EQUAL_UINT32(5, peaks.events(0));
  TEST_ASSERT_EQUAL_UINT32(0, peaks.events(1));

  peaks.reset(b.store);
  TEST_ASSERT_FALSE(peaks.hasMax(0));
  TEST_ASSERT_EQUAL_UINT32(0, peaks.events(0));
  b.car.events1 = 6;
  b.run(50);
  peaks.update(b.store, b.now_us);
  TEST_ASSERT_EQUAL_UINT32(1, peaks.events(0));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.2f, peaks.maxRatio(0));
}

void test_peaks_ignore_stale_and_fault_readings() {
  Bench b = makeCar();
  dash::KnockPeaks peaks;
  b.car.bank1_state = bench::kFault;
  b.car.ratio1_x10 = 200;  // a faulted bank's number is not a peak
  b.run(50);
  peaks.update(b.store, b.now_us);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, peaks.maxRatio(1));
  TEST_ASSERT_TRUE(peaks.maxRatio(0) < 2.0f);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_store_reads_knock_ratio_and_threshold);
  RUN_TEST(test_store_no_spark_keeps_ok_without_value);
  RUN_TEST(test_store_counts_events_across_wrap);
  RUN_TEST(test_store_restart_gap_does_not_count);
  RUN_TEST(test_store_level_unknown_when_frame_stops);
  RUN_TEST(test_quiet_engine_has_no_alerts);
  RUN_TEST(test_knock_warning_names_side);
  RUN_TEST(test_knock_both_sides_says_knock);
  RUN_TEST(test_knock_side_forgets_old_events);
  RUN_TEST(test_knock_clears_when_level_returns_to_zero);
  RUN_TEST(test_heavy_knock_is_critical_ring_and_supersedes_knock);
  RUN_TEST(test_heavy_knock_drops_back_to_knock_then_clears);
  RUN_TEST(test_returning_heavy_knock_flashes_again);
  RUN_TEST(test_unknown_level_raises_nothing);
  RUN_TEST(test_not_ready_bank_is_not_a_sensor_fault);
  RUN_TEST(test_faulted_bank_is_a_sensor_fault);
  RUN_TEST(test_knock_frame_silent_is_a_sensor_fault);
  RUN_TEST(test_knock_node_lost_warning);
  RUN_TEST(test_knock_node_not_fitted_stays_quiet);
  RUN_TEST(test_bank_not_fitted_is_hidden_and_quiet);
  RUN_TEST(test_bar_scale_and_colours);
  RUN_TEST(test_amber_starts_at_one_and_a_half);
  RUN_TEST(test_bar_uses_threshold_from_frame);
  RUN_TEST(test_bar_holds_peak_for_one_second);
  RUN_TEST(test_bar_no_spark_counts_as_zero);
  RUN_TEST(test_bar_dashes_when_not_listening_or_lost);
  RUN_TEST(test_segment_colours_and_lit_count);
  RUN_TEST(test_peaks_track_max_and_events_until_reset);
  RUN_TEST(test_peaks_ignore_stale_and_fault_readings);
  return UNITY_END();
}
