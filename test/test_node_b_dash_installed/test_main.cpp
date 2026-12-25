// Native unit tests for lib/p914_dash InstalledSetter: the dash side of the
// "set installed" command (0x602 to Node A, answer on 0x681), with retries.
//
// Run with: pio test -e native
#include <unity.h>

#include <installed_setter.h>
#include <p914_can.h>

using dash::InstalledSetter;
using p914::CmdResult;

void setUp() {}
void tearDown() {}

namespace {

constexpr int64_t kMs = 1000;

// Node A's answer to `cmd_frame` with `result` and `mask`.
p914::CanFrame answer(const p914::CanFrame& cmd_frame, CmdResult result, uint16_t mask) {
  p914::Command c;
  p914::SetInstalled req;
  TEST_ASSERT_TRUE(p914::decodeCommand(cmd_frame, c));
  TEST_ASSERT_TRUE(p914::decodeSetInstalled(c, req));
  p914::SetInstalledReply r;
  r.result = result;
  r.installed_mask = mask;
  r.token = req.token;
  p914::CanFrame f;
  p914::packReply(p914::makeSetInstalledReply(c.sender, r), f);
  return f;
}

}  // namespace

void test_sends_command_to_node_a() {
  InstalledSetter s;
  p914::CanFrame f;
  TEST_ASSERT_FALSE(s.poll(0, f));  // idle: nothing to send
  TEST_ASSERT_TRUE(s.start(0x0018, 0x0008, 0));
  TEST_ASSERT_TRUE(s.busy());
  TEST_ASSERT_TRUE(s.poll(0, f));
  TEST_ASSERT_EQUAL_HEX32(0x602, f.id);
  p914::Command c;
  p914::SetInstalled req;
  TEST_ASSERT_TRUE(p914::decodeCommand(f, c));
  TEST_ASSERT_TRUE(p914::decodeSetInstalled(c, req));
  TEST_ASSERT_EQUAL_HEX16(0x0018, req.change_mask);
  TEST_ASSERT_EQUAL_HEX16(0x0008, req.installed_bits);
}

void test_done_on_ok_answer() {
  InstalledSetter s;
  p914::CanFrame f;
  s.start(0x0008, 0x0008, 0);
  s.poll(0, f);
  TEST_ASSERT_TRUE(s.onFrame(answer(f, CmdResult::kOk, 0x0009)));
  TEST_ASSERT_EQUAL(InstalledSetter::State::kDone, s.state());
  TEST_ASSERT_EQUAL_HEX16(0x0009, s.installedMask());
  TEST_ASSERT_FALSE(s.poll(10 * kMs, f));  // nothing more to send
}

void test_refused_while_engine_running() {
  InstalledSetter s;
  p914::CanFrame f;
  s.start(0x0008, 0, 0);
  s.poll(0, f);
  TEST_ASSERT_TRUE(s.onFrame(answer(f, CmdResult::kEngineRunning, 0x0009)));
  TEST_ASSERT_EQUAL(InstalledSetter::State::kRefused, s.state());
  TEST_ASSERT_EQUAL(CmdResult::kEngineRunning, s.result());
  TEST_ASSERT_EQUAL_HEX16(0x0009, s.installedMask());  // unchanged list, still shown
}

void test_resends_until_answer_then_gives_up() {
  InstalledSetter s;
  p914::CanFrame f;
  s.start(0x0008, 0x0008, 0);
  TEST_ASSERT_TRUE(s.poll(0, f));
  TEST_ASSERT_FALSE(s.poll(499 * kMs, f));  // too soon
  TEST_ASSERT_TRUE(s.poll(500 * kMs, f));   // 2nd
  TEST_ASSERT_TRUE(s.poll(1000 * kMs, f));  // 3rd
  TEST_ASSERT_TRUE(s.poll(1500 * kMs, f));  // 4th
  TEST_ASSERT_FALSE(s.poll(2000 * kMs, f));
  TEST_ASSERT_EQUAL(InstalledSetter::State::kNoAnswer, s.state());
  TEST_ASSERT_FALSE(s.busy());
}

void test_busy_answer_is_retried() {
  InstalledSetter s;
  p914::CanFrame f;
  s.start(0x0008, 0x0008, 0);
  s.poll(0, f);
  TEST_ASSERT_FALSE(s.onFrame(answer(f, CmdResult::kBusy, 0x0001)));
  TEST_ASSERT_TRUE(s.busy());
  TEST_ASSERT_TRUE(s.poll(500 * kMs, f));
  TEST_ASSERT_TRUE(s.onFrame(answer(f, CmdResult::kOk, 0x0009)));
  TEST_ASSERT_EQUAL(InstalledSetter::State::kDone, s.state());
}

void test_ignores_other_replies() {
  InstalledSetter s;
  p914::CanFrame f;
  s.start(0x0008, 0x0008, 0);
  s.poll(0, f);
  // Wrong token (an answer to an older request).
  p914::SetInstalledReply r;
  r.token = 0x77;
  p914::CanFrame other;
  p914::packReply(p914::makeSetInstalledReply(p914::kNodeDash, r), other);
  TEST_ASSERT_FALSE(s.onFrame(other));
  // Addressed to another node.
  other = answer(f, CmdResult::kOk, 0x0009);
  other.data[0] = p914::kNodeGps;
  TEST_ASSERT_FALSE(s.onFrame(other));
  // Node A's boot echo (command 0, to itself).
  p914::Reply echo;
  echo.sender = p914::kNodeEngine;
  echo.to_node = p914::kNodeEngine;
  echo.cmd_id = p914::cmd::kSelfTestEcho;
  p914::packReply(echo, other);
  TEST_ASSERT_FALSE(s.onFrame(other));
  // Our own command looped back.
  TEST_ASSERT_FALSE(s.onFrame(f));
  TEST_ASSERT_TRUE(s.busy());
}

void test_one_request_at_a_time_and_new_token() {
  InstalledSetter s;
  p914::CanFrame first;
  p914::CanFrame second;
  s.start(0x0008, 0x0008, 0);
  TEST_ASSERT_FALSE(s.start(0x0010, 0x0010, 0));  // still sending
  s.poll(0, first);
  s.onFrame(answer(first, CmdResult::kOk, 0x0009));
  TEST_ASSERT_TRUE(s.start(0x0010, 0x0010, 10 * kMs));
  s.poll(10 * kMs, second);
  TEST_ASSERT_NOT_EQUAL(first.data[6], second.data[6]);  // token
  // A late answer to the first request does not end the second.
  TEST_ASSERT_FALSE(s.onFrame(answer(first, CmdResult::kOk, 0x0009)));
  TEST_ASSERT_TRUE(s.busy());
}

void test_installed_bits_outside_change_are_dropped() {
  InstalledSetter s;
  p914::CanFrame f;
  s.start(0x0008, 0xFFFF, 0);
  s.poll(0, f);
  p914::Command c;
  p914::SetInstalled req;
  p914::decodeCommand(f, c);
  p914::decodeSetInstalled(c, req);
  TEST_ASSERT_EQUAL_HEX16(0x0008, req.installed_bits);
  TEST_ASSERT_EQUAL(CmdResult::kOk, p914::checkSetInstalled(c.sender, req, false));
}

namespace {

p914::CanFrame setupRecord(uint16_t mask) {
  p914::SensorSetup ss;
  ss.installed_mask = mask;
  p914::CanFrame f;
  p914::packSensorSetup(ss, f);
  return f;
}

}  // namespace

void test_save_sends_only_what_differs_from_node_a() {
  InstalledSetter s;
  p914::CanFrame f;
  TEST_ASSERT_FALSE(s.onFrame(setupRecord(0x1009)));  // RPM, oil pressure, 5 V monitor
  TEST_ASSERT_TRUE(s.known());
  // Oil pressure off, EGT 3-4 on. The 5 V monitor is not on the screen: left alone.
  TEST_ASSERT_TRUE(s.save(0x4001, 0));
  TEST_ASSERT_TRUE(s.poll(0, f));
  p914::Command c;
  p914::SetInstalled req;
  TEST_ASSERT_TRUE(p914::decodeCommand(f, c));
  TEST_ASSERT_TRUE(p914::decodeSetInstalled(c, req));
  TEST_ASSERT_EQUAL_HEX16(0x4008, req.change_mask);
  TEST_ASSERT_EQUAL_HEX16(0x4000, req.installed_bits);
  // Every channel on the screen is one Node A accepts.
  req.change_mask = InstalledSetter::kScreenChannels;
  req.installed_bits = InstalledSetter::kScreenChannels;
  TEST_ASSERT_EQUAL(CmdResult::kOk, p914::checkSetInstalled(p914::kNodeDash, req, false));
}

void test_save_without_changes_is_done_at_once() {
  InstalledSetter s;
  p914::CanFrame f;
  s.onFrame(setupRecord(0x1009));
  TEST_ASSERT_TRUE(s.save(0x0009, 0));
  TEST_ASSERT_EQUAL(InstalledSetter::State::kDone, s.state());
  TEST_ASSERT_FALSE(s.poll(0, f));
}

void test_save_before_the_list_is_known_sends_nothing() {
  InstalledSetter s;
  p914::CanFrame f;
  TEST_ASSERT_FALSE(s.known());
  TEST_ASSERT_TRUE(s.save(0x0009, 0));
  TEST_ASSERT_EQUAL(InstalledSetter::State::kNoAnswer, s.state());
  TEST_ASSERT_FALSE(s.poll(0, f));
}

void test_state_names() {
  TEST_ASSERT_EQUAL_STRING("saved", dash::installedSetterStateName(InstalledSetter::State::kDone));
  TEST_ASSERT_EQUAL_STRING("no answer",
                           dash::installedSetterStateName(InstalledSetter::State::kNoAnswer));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_sends_command_to_node_a);
  RUN_TEST(test_done_on_ok_answer);
  RUN_TEST(test_refused_while_engine_running);
  RUN_TEST(test_resends_until_answer_then_gives_up);
  RUN_TEST(test_busy_answer_is_retried);
  RUN_TEST(test_ignores_other_replies);
  RUN_TEST(test_one_request_at_a_time_and_new_token);
  RUN_TEST(test_installed_bits_outside_change_are_dropped);
  RUN_TEST(test_save_sends_only_what_differs_from_node_a);
  RUN_TEST(test_save_without_changes_is_done_at_once);
  RUN_TEST(test_save_before_the_list_is_known_sends_nothing);
  RUN_TEST(test_state_names);
  return UNITY_END();
}
