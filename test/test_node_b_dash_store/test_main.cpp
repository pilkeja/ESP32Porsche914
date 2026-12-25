// Native unit tests for lib/p914_dash DashStore: decoding into metric values,
// staleness after 3 missed periods, not-fitted handling, node loss and the
// engine-running flag. No hardware calls.
//
// Run with: pio test -e native
#include <math.h>
#include <unity.h>

#include "../node_b_dash_bench.h"

using bench::Bench;
using dash::Sig;
using p914::SignalState;

void setUp() {}
void tearDown() {}

void test_values_arrive_in_metric_units() {
  Bench b;
  b.car.oil_psi = 45.5f;
  b.car.batt_v = 13.85f;
  b.car.oil_temp_c = -4.5f;
  b.run(100);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 900.0f, b.store.read(Sig::kRpm, b.now_us).value);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 45.5f, b.store.read(Sig::kOil, b.now_us).value);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 13.85f, b.store.read(Sig::kBatt, b.now_us).value);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, -4.5f, b.store.read(Sig::kOilTemp, b.now_us).value);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 13.5f, b.store.read(Sig::kAfr, b.now_us).value);
  TEST_ASSERT_EQUAL(SignalState::kOk, b.store.read(Sig::kCht1, b.now_us).state);
}

void test_temps2_frame_gives_egt2_and_trans_temp() {
  Bench b;
  b.car.egt2 = 640;
  b.car.trans_temp_c = -4.5f;
  b.run(100);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 640.0f, b.store.read(Sig::kEgt2, b.now_us).value);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, -4.5f, b.store.read(Sig::kTransTemp, b.now_us).value);
  TEST_ASSERT_EQUAL(SignalState::kOk, b.store.read(Sig::kEgt2, b.now_us).state);
  TEST_ASSERT_EQUAL(SignalState::kOk, b.store.read(Sig::kTransTemp, b.now_us).state);
  TEST_ASSERT_EQUAL_STRING("TRANS TEMP", dash::sigName(Sig::kTransTemp));
  TEST_ASSERT_EQUAL_STRING("EGT CYL 3-4", dash::sigName(Sig::kEgt2));
  TEST_ASSERT_EQUAL_UINT8(p914::kNodeEngine, dash::sigNode(Sig::kEgt2));

  // Not fitted on Node A: both signals read as not fitted.
  b.car.egt2_state = bench::kNf;
  b.car.trans_temp_state = bench::kNf;
  b.run(100);
  TEST_ASSERT_FALSE(b.store.fitted(Sig::kEgt2));
  TEST_ASSERT_FALSE(b.store.fitted(Sig::kTransTemp));
}

void test_never_received_is_not_fitted_and_hidden() {
  Bench b;
  const dash::Reading r = b.store.read(Sig::kOil, 0);
  TEST_ASSERT_EQUAL(SignalState::kNotFitted, r.state);
  TEST_ASSERT_TRUE(isnan(r.value));
  TEST_ASSERT_FALSE(b.store.fitted(Sig::kOil));
}

void test_sender_not_fitted_is_not_fitted() {
  Bench b;
  b.car.afr_state = bench::kNf;
  b.run(100);
  TEST_ASSERT_EQUAL(SignalState::kNotFitted, b.store.read(Sig::kAfr, b.now_us).state);
  TEST_ASSERT_FALSE(b.store.fitted(Sig::kAfr));
  TEST_ASSERT_TRUE(b.store.fitted(Sig::kOil));
}

void test_stale_after_three_missed_periods() {
  Bench b;
  b.run(100);
  b.car.fluids_on = false;  // 0x102 (50 ms period) stops, the rest keeps coming
  b.run(150);               // exactly 3 periods: still fresh
  TEST_ASSERT_EQUAL(SignalState::kOk, b.store.read(Sig::kOil, b.now_us).state);
  b.run(50);  // 200 ms: stale
  const dash::Reading r = b.store.read(Sig::kOil, b.now_us);
  TEST_ASSERT_EQUAL(SignalState::kStale, r.state);
  TEST_ASSERT_TRUE(isnan(r.value));
  TEST_ASSERT_EQUAL(SignalState::kOk, b.store.read(Sig::kRpm, b.now_us).state);
  TEST_ASSERT_TRUE(b.store.fitted(Sig::kOil));  // still fitted: silence is a fault
}

void test_slow_frames_use_their_own_period() {
  Bench b;
  b.run(100);
  b.silence(1400);  // 0x104 is 2 Hz: 3 periods = 1.5 s
  TEST_ASSERT_EQUAL(SignalState::kOk, b.store.read(Sig::kBatt, b.now_us).state);
  TEST_ASSERT_EQUAL(SignalState::kStale, b.store.read(Sig::kRpm, b.now_us).state);
  b.silence(200);
  TEST_ASSERT_EQUAL(SignalState::kStale, b.store.read(Sig::kBatt, b.now_us).state);
}

void test_fault_keeps_last_value() {
  Bench b;
  b.car.oil_psi = 99.0f;
  b.car.oil_state = bench::kFault;
  b.run(100);
  const dash::Reading r = b.store.read(Sig::kOil, b.now_us);
  TEST_ASSERT_EQUAL(SignalState::kFault, r.state);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 99.0f, r.value);
}

void test_ok_with_sentinel_is_stale() {
  Bench b;
  p914::EngineFast ef;
  ef.rpm = p914::kNaU16;
  ef.rpm_state = SignalState::kOk;
  p914::CanFrame f;
  p914::packEngineFast(ef, f);
  b.now_us = 1000;
  b.send(f);
  TEST_ASSERT_EQUAL(SignalState::kStale, b.store.read(Sig::kRpm, b.now_us).state);
}

void test_node_lost_after_timeout_and_values_go_stale() {
  Bench b;
  b.run(1000);
  TEST_ASSERT_TRUE(b.store.nodeOnline(p914::kNodeEngine, b.now_us));
  b.car.engine_node_on = false;
  b.run(3000);
  TEST_ASSERT_FALSE(b.store.nodeLost(p914::kNodeEngine, b.now_us));
  b.run(100);
  TEST_ASSERT_TRUE(b.store.nodeLost(p914::kNodeEngine, b.now_us));
  TEST_ASSERT_EQUAL(SignalState::kStale, b.store.read(Sig::kBatt, b.now_us).state);
}

void test_never_heard_node_lost_only_after_grace() {
  Bench b;
  TEST_ASSERT_FALSE(b.store.nodeLost(p914::kNodeEngine, 2000000));
  TEST_ASSERT_TRUE(b.store.nodeLost(p914::kNodeEngine, 3100000));
}

void test_unfitted_node_never_lost() {
  Bench b;  // Node C not fitted
  TEST_ASSERT_FALSE(b.store.nodeLost(p914::kNodeGps, 60000000));
  b.store.setFittedNodes(bench::kEngineAndGps);
  TEST_ASSERT_TRUE(b.store.nodeLost(p914::kNodeGps, 60000000));
}

void test_protocol_mismatch() {
  Bench b(bench::kEngineAndGps);
  b.car.gps_node_on = true;
  b.car.gps_protocol = static_cast<uint8_t>(p914::kProtocolVersion + 1);
  b.run(100);
  TEST_ASSERT_TRUE(b.store.protocolMismatch(p914::kNodeGps));
  TEST_ASSERT_FALSE(b.store.protocolMismatch(p914::kNodeEngine));
}

void test_engine_running() {
  Bench b;
  b.run(100);
  TEST_ASSERT_TRUE(b.store.engineRunning(b.now_us));
  b.car.rpm = 0;
  b.car.stopped_bit = true;
  b.run(100);
  TEST_ASSERT_FALSE(b.store.engineRunning(b.now_us));
  // Stopped bit set but rpm still above 0 (filter lag): stopped wins.
  b.car.rpm = 300;
  b.run(100);
  TEST_ASSERT_FALSE(b.store.engineRunning(b.now_us));
  b.car.stopped_bit = false;
  // Fault = over Node A's plausible limit, value kept: the engine is turning.
  b.car.rpm = 9000;
  b.car.rpm_state = bench::kFault;
  b.run(100);
  TEST_ASSERT_TRUE(b.store.engineRunning(b.now_us));
  // Stale: the number is not to be trusted.
  b.car.rpm_state = bench::kStale;
  b.run(100);
  TEST_ASSERT_FALSE(b.store.engineRunning(b.now_us));
}

void test_unrelated_frame_ignored() {
  Bench b;
  p914::CanFrame f;
  p914::Diag d;
  p914::packDiag(d, f);
  TEST_ASSERT_FALSE(b.store.onFrame(f, 0));
}

void test_units() {
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 212.0f, dash::units::cToF(100.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 20.0f, dash::units::cDeltaToF(11.11f));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 62.14f, dash::units::kphToMph(100.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 14.50f, dash::units::kpaToPsi(100.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, dash::units::psiToKpa(dash::units::kpaToPsi(100.0f)));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_values_arrive_in_metric_units);
  RUN_TEST(test_temps2_frame_gives_egt2_and_trans_temp);
  RUN_TEST(test_never_received_is_not_fitted_and_hidden);
  RUN_TEST(test_sender_not_fitted_is_not_fitted);
  RUN_TEST(test_stale_after_three_missed_periods);
  RUN_TEST(test_slow_frames_use_their_own_period);
  RUN_TEST(test_fault_keeps_last_value);
  RUN_TEST(test_ok_with_sentinel_is_stale);
  RUN_TEST(test_node_lost_after_timeout_and_values_go_stale);
  RUN_TEST(test_never_heard_node_lost_only_after_grace);
  RUN_TEST(test_unfitted_node_never_lost);
  RUN_TEST(test_protocol_mismatch);
  RUN_TEST(test_engine_running);
  RUN_TEST(test_unrelated_frame_ignored);
  RUN_TEST(test_units);
  return UNITY_END();
}
