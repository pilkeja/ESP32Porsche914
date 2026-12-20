// Native unit tests for lib/p914_dash FuelSetter: the dash side of the "set
// fuel" command (0x602 to Node A, command 2, answer on 0x681), with retries,
// and what it learns from Node A's 0x107 frames.
//
// Run with: pio test -e native
#include <unity.h>

#include <fuel_setter.h>
#include <p914_can.h>

using dash::FuelSetter;
using p914::CmdResult;

void setUp() {}
void tearDown() {}

namespace {

constexpr int64_t kMs = 1000;

fuel::Blend blend(uint8_t pct, uint8_t o1, uint8_t o2) {
  fuel::Blend b;
  b.fuel1_pct = pct;
  b.fuel1_octane = o1;
  b.fuel2_octane = o2;
  return b;
}

// Node A's answer to `cmd_frame` with `result` and the blend it holds now.
p914::CanFrame answer(const p914::CanFrame& cmd_frame, CmdResult result, uint8_t pct = 0xFF,
                      uint8_t o1 = 0xFF, uint8_t o2 = 0xFF) {
  p914::Command c;
  p914::SetFuel req;
  TEST_ASSERT_TRUE(p914::decodeCommand(cmd_frame, c));
  TEST_ASSERT_TRUE(p914::decodeSetFuel(c, req));
  p914::SetFuelReply r;
  r.result = result;
  r.fuel1_pct = pct;
  r.fuel1_octane = o1;
  r.fuel2_octane = o2;
  r.token = req.token;
  p914::CanFrame f;
  p914::packReply(p914::makeSetFuelReply(c.sender, r), f);
  return f;
}

}  // namespace

void test_sends_command_to_node_a() {
  FuelSetter s;
  p914::CanFrame f;
  TEST_ASSERT_FALSE(s.poll(0, f));
  TEST_ASSERT_TRUE(s.start(blend(25, 110, 93), 0));
  TEST_ASSERT_TRUE(s.busy());
  TEST_ASSERT_TRUE(s.poll(0, f));
  TEST_ASSERT_EQUAL_HEX32(0x602, f.id);
  p914::Command c;
  p914::SetFuel req;
  TEST_ASSERT_TRUE(p914::decodeCommand(f, c));
  TEST_ASSERT_TRUE(p914::decodeSetFuel(c, req));
  TEST_ASSERT_EQUAL_UINT8(25, req.fuel1_pct);
  TEST_ASSERT_EQUAL_UINT8(110, req.fuel1_octane);
  TEST_ASSERT_EQUAL_UINT8(93, req.fuel2_octane);
}

void test_invalid_blend_is_not_sent() {
  FuelSetter s;
  TEST_ASSERT_FALSE(s.start(blend(101, 110, 93), 0));
  TEST_ASSERT_FALSE(s.start(blend(50, 79, 93), 0));
  TEST_ASSERT_FALSE(s.busy());
}

void test_done_on_ok_answer_and_learns_the_blend() {
  FuelSetter s;
  p914::CanFrame f;
  s.start(blend(25, 110, 93), 0);
  s.poll(0, f);
  TEST_ASSERT_FALSE(s.known());
  TEST_ASSERT_TRUE(s.onFrame(answer(f, CmdResult::kOk, 25, 110, 93)));
  TEST_ASSERT_EQUAL(FuelSetter::State::kDone, s.state());
  TEST_ASSERT_TRUE(s.known());
  TEST_ASSERT_EQUAL_UINT8(25, s.saved().fuel1_pct);
  TEST_ASSERT_FALSE(s.busy());
  TEST_ASSERT_FALSE(s.poll(10 * kMs, f));  // finished: nothing more to send
}

void test_refusal_ends_the_request() {
  FuelSetter s;
  p914::CanFrame f;
  s.start(blend(25, 110, 93), 0);
  s.poll(0, f);
  TEST_ASSERT_TRUE(s.onFrame(answer(f, CmdResult::kEngineRunning, 100, 110, 93)));
  TEST_ASSERT_EQUAL(FuelSetter::State::kRefused, s.state());
  TEST_ASSERT_EQUAL(CmdResult::kEngineRunning, s.result());
  TEST_ASSERT_EQUAL_UINT8(100, s.saved().fuel1_pct);  // what Node A still holds
}

void test_busy_is_retried_and_lost_command_is_resent() {
  FuelSetter s;
  p914::CanFrame f;
  s.start(blend(50, 110, 93), 0);
  TEST_ASSERT_TRUE(s.poll(0, f));
  TEST_ASSERT_FALSE(s.onFrame(answer(f, CmdResult::kBusy)));
  TEST_ASSERT_TRUE(s.busy());
  TEST_ASSERT_FALSE(s.poll(100 * kMs, f));  // not yet
  TEST_ASSERT_TRUE(s.poll(500 * kMs, f));   // resent after 0.5 s
  TEST_ASSERT_TRUE(s.onFrame(answer(f, CmdResult::kOk, 50, 110, 93)));
  TEST_ASSERT_EQUAL(FuelSetter::State::kDone, s.state());
}

void test_gives_up_after_four_sends() {
  FuelSetter s;
  p914::CanFrame f;
  s.start(blend(50, 110, 93), 0);
  int sends = 0;
  for (int64_t t = 0; t < 5000 * kMs; t += 100 * kMs) {
    if (s.poll(t, f)) ++sends;
  }
  TEST_ASSERT_EQUAL_INT(FuelSetter::kMaxSends, sends);
  TEST_ASSERT_EQUAL(FuelSetter::State::kNoAnswer, s.state());
  TEST_ASSERT_TRUE(s.start(blend(50, 110, 93), 6000 * kMs));  // can try again
}

void test_answer_for_another_request_is_ignored() {
  FuelSetter s;
  p914::CanFrame f;
  s.start(blend(50, 110, 93), 0);
  s.poll(0, f);
  p914::CanFrame other = answer(f, CmdResult::kOk, 50, 110, 93);
  other.data[6] = static_cast<uint8_t>(other.data[6] + 1);  // another token
  TEST_ASSERT_FALSE(s.onFrame(other));
  TEST_ASSERT_TRUE(s.busy());
}

void test_learns_from_0x107_frames() {
  FuelSetter s;
  p914::Fuel x = fuel::toFrame(blend(25, 110, 93), true, 1);
  p914::CanFrame f;
  p914::packFuel(x, f);
  TEST_ASSERT_FALSE(s.onFrame(f));
  TEST_ASSERT_TRUE(s.known());
  TEST_ASSERT_EQUAL_UINT8(93, s.saved().fuel2_octane);
  // Node A says it was never set (or a corrupt frame): not known any more.
  p914::packFuel(fuel::toFrame(blend(25, 110, 93), false, 2), f);
  s.onFrame(f);
  TEST_ASSERT_FALSE(s.known());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_sends_command_to_node_a);
  RUN_TEST(test_invalid_blend_is_not_sent);
  RUN_TEST(test_done_on_ok_answer_and_learns_the_blend);
  RUN_TEST(test_refusal_ends_the_request);
  RUN_TEST(test_busy_is_retried_and_lost_command_is_resent);
  RUN_TEST(test_gives_up_after_four_sends);
  RUN_TEST(test_answer_for_another_request_is_ignored);
  RUN_TEST(test_learns_from_0x107_frames);
  return UNITY_END();
}
