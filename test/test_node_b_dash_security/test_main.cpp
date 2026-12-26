// Native unit tests for lib/p914_dash security indicator: icon state from
// Node C's heartbeat and 0x301 immobilizer state. No hardware calls.
//
// Run with: pio test -e native
#include <unity.h>

#include "../node_b_dash_bench.h"

using bench::Bench;
using dash::SecurityIcon;
using dash::SecurityIssue;
using p914::ImmobilizerMode;

void setUp() {}
void tearDown() {}

namespace {

dash::SecurityStatus status(const Bench& b) { return dash::securityStatus(b.store, b.now_us); }

Bench withSecurity() {
  Bench b(bench::kEngineAndSecurity);
  b.car.sec_node_on = true;
  return b;
}

}  // namespace

void test_hidden_when_node_c_not_fitted() {
  Bench b;  // engine node only
  b.car.sec_node_on = true;  // even if something answers as Node C
  b.run(500);
  TEST_ASSERT_EQUAL(SecurityIcon::kHidden, status(b).icon);
  TEST_ASSERT_EQUAL_STRING("NOT FITTED", dash::securityLabel(status(b)));
}

void test_waiting_at_start_then_lost() {
  Bench b(bench::kEngineAndSecurity);
  b.run(1000);
  TEST_ASSERT_EQUAL(SecurityIcon::kWaiting, status(b).icon);
  b.run(2500);
  TEST_ASSERT_EQUAL(SecurityIcon::kAttention, status(b).icon);
  TEST_ASSERT_EQUAL(SecurityIssue::kNodeLost, status(b).issue);
}

void test_waiting_while_node_c_boots() {
  Bench b = withSecurity();
  b.car.sec_node_state = p914::NodeState::kBooting;
  b.run(500);
  TEST_ASSERT_EQUAL(SecurityIcon::kWaiting, status(b).icon);
}

void test_armed_and_working_is_green() {
  Bench b = withSecurity();
  b.run(500);
  TEST_ASSERT_EQUAL(SecurityIcon::kArmed, status(b).icon);
  TEST_ASSERT_EQUAL(SecurityIssue::kNone, status(b).issue);
  TEST_ASSERT_EQUAL_STRING("ARMED", dash::securityLabel(status(b)));
}

void test_disarmed() {
  Bench b = withSecurity();
  b.car.immobilizer = p914::immobilizerState(ImmobilizerMode::kDisarmed, true);
  b.run(500);
  TEST_ASSERT_EQUAL(SecurityIcon::kDisarmed, status(b).icon);
}

void test_block_pending_is_red_lock_with_mark() {
  Bench b = withSecurity();
  b.car.immobilizer = p914::immobilizerState(ImmobilizerMode::kBlockPending, false);
  b.run(500);
  TEST_ASSERT_EQUAL(SecurityIcon::kBlockPending, status(b).icon);
  TEST_ASSERT_EQUAL(SecurityIssue::kNone, status(b).issue);
  TEST_ASSERT_EQUAL_STRING("BLOCK PENDING", dash::securityLabel(status(b)));
}

void test_immobilized_is_red_even_without_link() {
  Bench b = withSecurity();
  b.car.immobilizer = p914::immobilizerState(ImmobilizerMode::kImmobilized, false);
  b.run(500);
  TEST_ASSERT_EQUAL(SecurityIcon::kImmobilized, status(b).icon);
  TEST_ASSERT_EQUAL_STRING("RESTART BLOCKED", dash::securityLabel(status(b)));
}

void test_armed_without_link_needs_attention() {
  Bench b = withSecurity();
  b.car.immobilizer = p914::immobilizerState(ImmobilizerMode::kArmed, false);
  b.run(500);
  TEST_ASSERT_EQUAL(SecurityIcon::kAttention, status(b).icon);
  TEST_ASSERT_EQUAL(SecurityIssue::kNoLink, status(b).issue);
}

void test_armed_but_degraded_needs_attention() {
  Bench b = withSecurity();
  b.car.sec_node_state = p914::NodeState::kDegraded;
  b.run(500);
  TEST_ASSERT_EQUAL(SecurityIssue::kNodeFault, status(b).issue);
}

void test_immobilizer_fault_or_unknown() {
  Bench b = withSecurity();
  b.car.immobilizer = p914::immobilizerState(ImmobilizerMode::kFault, true);
  b.run(500);
  TEST_ASSERT_EQUAL(SecurityIssue::kImmobilizerFault, status(b).issue);
  b.car.immobilizer = p914::kNaU8;
  b.run(500);
  TEST_ASSERT_EQUAL(SecurityIssue::kImmobilizerFault, status(b).issue);
}

void test_node_fault_and_protocol_mismatch() {
  Bench b = withSecurity();
  b.car.sec_node_state = p914::NodeState::kFault;
  b.run(500);
  TEST_ASSERT_EQUAL(SecurityIssue::kNodeFault, status(b).issue);

  Bench m = withSecurity();
  m.car.sec_protocol = static_cast<uint8_t>(p914::kProtocolVersion + 1);
  m.run(500);
  TEST_ASSERT_EQUAL(SecurityIssue::kProtocolMismatch, status(m).issue);
}

void test_status_frame_silent_or_node_lost() {
  Bench b = withSecurity();
  b.run(500);
  b.car.sec_status_on = false;  // heartbeat continues, 0x310 stops
  b.run(700);
  TEST_ASSERT_EQUAL(SecurityIssue::kNoStatus, status(b).issue);

  b.car.sec_node_on = false;
  b.run(3100);
  TEST_ASSERT_EQUAL(SecurityIssue::kNodeLost, status(b).issue);
  TEST_ASSERT_TRUE(b.active(dash::AlertId::kNodeLostSecurity));
  // Back again: green
  b.car.sec_node_on = true;
  b.car.sec_status_on = true;
  b.run(100);
  TEST_ASSERT_EQUAL(SecurityIcon::kArmed, status(b).icon);
}

// The GPS node and the security board are separate: losing one says nothing
// about the other.
void test_gps_node_lost_leaves_security_alone() {
  Bench b(bench::kEngineAndSecurity | bench::kEngineAndGps);
  b.car.sec_node_on = true;
  b.car.gps_node_on = true;
  b.run(500);
  TEST_ASSERT_TRUE(b.store.gpsStatusFresh(b.now_us));
  b.car.gps_node_on = false;
  b.run(3500);
  TEST_ASSERT_TRUE(b.active(dash::AlertId::kNodeLostGps));
  TEST_ASSERT_FALSE(b.active(dash::AlertId::kNodeLostSecurity));
  TEST_ASSERT_EQUAL(SecurityIcon::kArmed, status(b).icon);
}

void test_cell_signal_bars() {
  Bench b = withSecurity();
  const auto bars = [&b](uint8_t csq) {
    b.car.cell_signal = csq;
    b.run(1000);
    return dash::cellBars(b.store, b.now_us);
  };
  TEST_ASSERT_EQUAL_UINT8(1, bars(0));
  TEST_ASSERT_EQUAL_UINT8(1, bars(9));
  TEST_ASSERT_EQUAL_UINT8(2, bars(10));
  TEST_ASSERT_EQUAL_UINT8(3, bars(15));
  TEST_ASSERT_EQUAL_UINT8(4, bars(20));
  TEST_ASSERT_EQUAL_UINT8(4, bars(31));
  TEST_ASSERT_EQUAL_UINT8(dash::kCellUnknown, bars(0xFF));  // older firmware, or not read yet
}

void test_cell_signal_without_network_or_node() {
  Bench b = withSecurity();
  b.car.cell_signal = 18;
  b.car.immobilizer = p914::immobilizerState(ImmobilizerMode::kArmed, false);
  b.run(1000);
  TEST_ASSERT_EQUAL_UINT8(0, dash::cellBars(b.store, b.now_us));  // heard, not registered
  b.car.immobilizer = p914::immobilizerState(ImmobilizerMode::kArmed, true);
  b.run(1000);
  TEST_ASSERT_EQUAL_UINT8(3, dash::cellBars(b.store, b.now_us));
  b.car.sec_node_on = false;
  b.run(3500);
  TEST_ASSERT_EQUAL_UINT8(dash::kCellUnknown, dash::cellBars(b.store, b.now_us));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_hidden_when_node_c_not_fitted);
  RUN_TEST(test_waiting_at_start_then_lost);
  RUN_TEST(test_waiting_while_node_c_boots);
  RUN_TEST(test_armed_and_working_is_green);
  RUN_TEST(test_disarmed);
  RUN_TEST(test_block_pending_is_red_lock_with_mark);
  RUN_TEST(test_immobilized_is_red_even_without_link);
  RUN_TEST(test_armed_without_link_needs_attention);
  RUN_TEST(test_armed_but_degraded_needs_attention);
  RUN_TEST(test_immobilizer_fault_or_unknown);
  RUN_TEST(test_node_fault_and_protocol_mismatch);
  RUN_TEST(test_status_frame_silent_or_node_lost);
  RUN_TEST(test_gps_node_lost_leaves_security_alone);
  RUN_TEST(test_cell_signal_bars);
  RUN_TEST(test_cell_signal_without_network_or_node);
  return UNITY_END();
}
