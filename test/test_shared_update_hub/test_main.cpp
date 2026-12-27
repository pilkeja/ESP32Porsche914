// Updates of Node B and Node E through Node A: the CAN offer and status, and
// Node A's ota::UpdateHub.
#include <string.h>

#include <unity.h>

#include <p914_can.h>
#include <update_hub.h>

namespace {

using p914::UpdateFail;
using p914::UpdateStage;
using State = ota::UpdateHub::State;

p914::CanFrame statusFrame(uint8_t node, UpdateStage stage, UpdateFail fail = UpdateFail::kNone,
                           uint8_t percent = 0) {
  p914::UpdateStatus s;
  s.stage = stage;
  s.fail = fail;
  s.percent = percent;
  p914::CanFrame f;
  p914::packReply(p914::makeUpdateStatus(node, s), f);
  return f;
}

void test_offer_round_trip() {
  p914::UpdateOffer in;
  in.target = p914::kNodeKnock;
  in.image_bytes = 1234567;
  in.ssid_suffix = 0xA1B2;
  p914::CanFrame f;
  p914::packCommand(p914::makeUpdateOffer(in), f);
  TEST_ASSERT_EQUAL_HEX32(0x601, f.id);
  p914::Command c;
  p914::UpdateOffer out;
  TEST_ASSERT_TRUE(p914::decodeCommand(f, c));
  TEST_ASSERT_TRUE(p914::decodeUpdateOffer(c, out));
  TEST_ASSERT_EQUAL_UINT8(p914::kNodeKnock, out.target);
  TEST_ASSERT_EQUAL_UINT32(1234567, out.image_bytes);
  TEST_ASSERT_EQUAL_HEX16(0xA1B2, out.ssid_suffix);
}

void test_only_node_a_offers_and_never_to_the_security_node() {
  p914::UpdateOffer in;
  in.target = p914::kNodeDash;
  p914::UpdateOffer out;
  p914::Command c = p914::makeUpdateOffer(in);
  c.sender = p914::kNodeGps;
  TEST_ASSERT_FALSE(p914::decodeUpdateOffer(c, out));
  in.target = p914::kNodeSecurity;
  TEST_ASSERT_FALSE(p914::decodeUpdateOffer(p914::makeUpdateOffer(in), out));
  TEST_ASSERT_NULL(ota::imageNameOf(p914::kNodeSecurity));
}

void test_offer_is_repeated_then_given_up() {
  ota::UpdateHub hub;
  p914::CanFrame f;
  TEST_ASSERT_FALSE(hub.poll(0, f));
  hub.offer(p914::kNodeDash, 1000, 1, 0xFFFFFF00u);  // the counter wraps meanwhile
  int sent = 0;
  for (uint32_t t = 0; t < 12000; t += 100) sent += hub.poll(0xFFFFFF00u + t, f) ? 1 : 0;
  TEST_ASSERT_EQUAL(10, sent);
  TEST_ASSERT_EQUAL(State::kNoAnswer, hub.state());
  TEST_ASSERT_FALSE(hub.active());
}

void test_good_update() {
  ota::UpdateHub hub;
  p914::CanFrame f;
  char text[120];
  hub.offer(p914::kNodeDash, 1000, 1, 0);
  hub.onFrame(statusFrame(p914::kNodeKnock, UpdateStage::kJoining), 10);  // another node
  TEST_ASSERT_EQUAL(State::kOffering, hub.state());
  hub.onFrame(statusFrame(p914::kNodeDash, UpdateStage::kJoining), 10);
  TEST_ASSERT_FALSE(hub.poll(2000, f));  // answered: no more offers
  hub.onFrame(statusFrame(p914::kNodeDash, UpdateStage::kDownloading, UpdateFail::kNone, 42), 2000);
  hub.describe(text, sizeof(text));
  TEST_ASSERT_EQUAL_STRING("The dash is copying the update: 42%.", text);
  TEST_ASSERT_TRUE(hub.active());
  hub.onFrame(statusFrame(p914::kNodeDash, UpdateStage::kRestarting), 3000);
  TEST_ASSERT_FALSE(hub.active());  // it left the hotspot
  hub.stop();                       // the session may end now
  TEST_ASSERT_EQUAL(State::kRestarting, hub.state());
  hub.onFrame(statusFrame(p914::kNodeDash, UpdateStage::kKept), 70000);
  TEST_ASSERT_EQUAL(State::kDone, hub.state());
}

void test_failures() {
  ota::UpdateHub hub;
  p914::CanFrame f;
  char text[120];
  hub.offer(p914::kNodeKnock, 1000, 1, 0);
  // An old rollback, told at every start, is not about this update.
  hub.onFrame(statusFrame(p914::kNodeKnock, UpdateStage::kRolledBack), 5);
  TEST_ASSERT_EQUAL(State::kOffering, hub.state());
  hub.onFrame(statusFrame(p914::kNodeKnock, UpdateStage::kFailed, UpdateFail::kBadSignature), 10);
  TEST_ASSERT_EQUAL(State::kFailed, hub.state());
  hub.describe(text, sizeof(text));
  TEST_ASSERT_NOT_NULL(strstr(text, "not signed with your key"));

  hub.offer(p914::kNodeKnock, 1000, 1, 100);
  hub.onFrame(statusFrame(p914::kNodeKnock, UpdateStage::kRestarting), 200);
  hub.onFrame(statusFrame(p914::kNodeKnock, UpdateStage::kRolledBack), 5000);
  TEST_ASSERT_EQUAL(State::kFailed, hub.state());

  hub.offer(p914::kNodeKnock, 1000, 1, 0);
  hub.onFrame(statusFrame(p914::kNodeKnock, UpdateStage::kDownloading), 0);
  hub.poll(ota::UpdateHub::kQuietMs, f);
  TEST_ASSERT_EQUAL(State::kWentQuiet, hub.state());

  hub.offer(p914::kNodeKnock, 1000, 1, 0);
  hub.stop();
  TEST_ASSERT_EQUAL(State::kStopped, hub.state());
}

}  // namespace

void setUp() {}
void tearDown() {}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_offer_round_trip);
  RUN_TEST(test_only_node_a_offers_and_never_to_the_security_node);
  RUN_TEST(test_offer_is_repeated_then_given_up);
  RUN_TEST(test_good_update);
  RUN_TEST(test_failures);
  return UNITY_END();
}
