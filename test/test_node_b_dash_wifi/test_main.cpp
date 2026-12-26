// The dash's garage Wi-Fi switch: command 3, its reply, the Wi-Fi byte in
// 0x1F0, dash::WifiLink and what the screen says.
#include <unity.h>

#include <p914_can.h>
#include <p914_dash.h>

namespace {

using p914::CmdResult;
using p914::WifiAction;
using p914::WifiReason;
using p914::WifiState;

p914::GarageWifi commandOf(const p914::CanFrame& f) {
  p914::Command c;
  p914::GarageWifi w;
  TEST_ASSERT_TRUE(p914::decodeCommand(f, c));
  TEST_ASSERT_TRUE(p914::decodeGarageWifi(c, w));
  return w;
}

p914::CanFrame replyFrame(CmdResult result, WifiState state, WifiReason reason, uint8_t token) {
  p914::GarageWifiReply r;
  r.result = result;
  r.wifi = p914::wifiByte(state, reason);
  r.ssid_suffix = 0xA1B2;
  r.token = token;
  p914::CanFrame f;
  p914::packReply(p914::makeGarageWifiReply(p914::kNodeDash, r), f);
  return f;
}

void test_rule() {
  p914::GarageWifi on{WifiAction::kOn, 1};
  p914::GarageWifi off{WifiAction::kOff, 1};
  p914::GarageWifi bad{static_cast<WifiAction>(3), 1};
  TEST_ASSERT_EQUAL(CmdResult::kOk, p914::checkGarageWifi(p914::kNodeDash, on, false));
  TEST_ASSERT_EQUAL(CmdResult::kEngineRunning, p914::checkGarageWifi(p914::kNodeDash, on, true));
  TEST_ASSERT_EQUAL(CmdResult::kOk, p914::checkGarageWifi(p914::kNodeDash, off, true));
  TEST_ASSERT_EQUAL(CmdResult::kNotAllowed, p914::checkGarageWifi(p914::kNodeGps, on, false));
  TEST_ASSERT_EQUAL(CmdResult::kBadParam, p914::checkGarageWifi(p914::kNodeDash, bad, false));
}

void test_health_carries_wifi() {
  p914::NodeHealth h;
  h.wifi = p914::wifiByte(WifiState::kWaiting, WifiReason::kKeyOn);
  p914::CanFrame f;
  p914::packNodeHealth(h, f);
  dash::WifiLink link;
  TEST_ASSERT_FALSE(link.known(0));
  link.onFrame(f, 1000);
  TEST_ASSERT_TRUE(link.known(1000));
  TEST_ASSERT_EQUAL(WifiState::kWaiting, link.state());
  TEST_ASSERT_EQUAL(WifiReason::kKeyOn, link.reason());
  TEST_ASSERT_FALSE(link.hasSuffix());
  TEST_ASSERT_FALSE(link.known(1000 + dash::WifiLink::kStaleUs));
}

void test_switch_is_repeated_then_given_up() {
  dash::WifiLink link;
  p914::CanFrame f;
  link.set(true, 0);
  int sent = 0;
  for (int64_t t = 0; t < 5000000; t += 100000) {
    if (link.poll(t, false, f)) {
      ++sent;
      TEST_ASSERT_EQUAL(WifiAction::kOn, commandOf(f).action);
    }
  }
  TEST_ASSERT_EQUAL(dash::WifiLink::kMaxSends, sent);
  TEST_ASSERT_TRUE(link.noAnswer());
  TEST_ASSERT_FALSE(link.sending());
}

void test_answer_ends_the_switch() {
  dash::WifiLink link;
  p914::CanFrame f;
  link.set(true, 0);
  TEST_ASSERT_TRUE(link.poll(0, true, f));
  const uint8_t token = commandOf(f).token;
  link.onFrame(replyFrame(CmdResult::kOk, WifiState::kWaiting, WifiReason::kSettling, token), 10);
  TEST_ASSERT_FALSE(link.sending());
  TEST_ASSERT_FALSE(link.refused());
  TEST_ASSERT_EQUAL_HEX16(0xA1B2, link.ssidSuffix());
  TEST_ASSERT_TRUE(link.poll(20, true, f));  // now it just asks
  TEST_ASSERT_EQUAL(WifiAction::kQuery, commandOf(f).action);
  TEST_ASSERT_FALSE(link.poll(30, true, f));
  TEST_ASSERT_FALSE(link.poll(2000000, false, f));  // screen closed: quiet
}

void test_refusal_is_shown_and_a_query_answer_does_not_clear_it() {
  dash::WifiLink link;
  p914::CanFrame f;
  link.set(true, 0);
  link.poll(0, true, f);
  link.onFrame(replyFrame(CmdResult::kEngineRunning, WifiState::kOff, WifiReason::kNone,
                          commandOf(f).token),
               10);
  TEST_ASSERT_TRUE(link.refused());
  link.poll(20, true, f);
  link.onFrame(replyFrame(CmdResult::kOk, WifiState::kOff, WifiReason::kNone, commandOf(f).token),
               30);
  TEST_ASSERT_TRUE(link.refused());
}

void test_screen_text() {
  dash::WifiLink link;
  TEST_ASSERT_EQUAL_STRING("NO ANSWER", dash::wifiView(link, 0).headline);
  link.onFrame(replyFrame(CmdResult::kOk, WifiState::kWaiting, WifiReason::kKeyOn, 0), 0);
  dash::WifiView v = dash::wifiView(link, 0);
  TEST_ASSERT_TRUE(v.on);
  TEST_ASSERT_EQUAL_STRING("TURN THE IGNITION OFF", v.detail);
  TEST_ASSERT_EQUAL_STRING("", v.network);  // nothing to join yet
  link.onFrame(replyFrame(CmdResult::kOk, WifiState::kOn, WifiReason::kNone, 0), 0);
  v = dash::wifiView(link, 0);
  TEST_ASSERT_EQUAL_STRING("WI-FI ON", v.headline);
  TEST_ASSERT_EQUAL_STRING("P914-A1B2", v.network);
  link.onFrame(replyFrame(CmdResult::kOk, WifiState::kOff, WifiReason::kNoPasswords, 0), 0);
  v = dash::wifiView(link, 0);
  TEST_ASSERT_FALSE(v.on);
  TEST_ASSERT_EQUAL_STRING("SET THE PASSWORDS OVER USB", v.detail);
}

void test_icon_follows_node_a() {
  const auto health = [](WifiState state) {
    p914::NodeHealth h;
    h.wifi = p914::wifiByte(state, WifiReason::kNone);
    p914::CanFrame f;
    p914::packNodeHealth(h, f);
    return f;
  };
  dash::WifiLink link;
  TEST_ASSERT_EQUAL(dash::WifiIcon::kHidden, link.icon(0));
  link.onFrame(health(WifiState::kWaiting), 0);
  TEST_ASSERT_EQUAL(dash::WifiIcon::kWaiting, link.icon(0));
  link.onFrame(health(WifiState::kOn), 0);
  TEST_ASSERT_EQUAL(dash::WifiIcon::kOn, link.icon(0));
  link.onFrame(health(WifiState::kUpdating), 0);
  TEST_ASSERT_EQUAL(dash::WifiIcon::kConnected, link.icon(0));
  link.onFrame(health(WifiState::kConnected), 0);
  TEST_ASSERT_EQUAL(dash::WifiIcon::kConnected, link.icon(0));
  // One report lost (they come every 4 s): the icon must not blink.
  TEST_ASSERT_EQUAL(dash::WifiIcon::kConnected, link.icon(8500000));
  TEST_ASSERT_EQUAL(dash::WifiIcon::kHidden, link.icon(dash::WifiLink::kIconStaleUs));
  link.onFrame(health(WifiState::kOff), 0);
  TEST_ASSERT_EQUAL(dash::WifiIcon::kHidden, link.icon(0));
}

}  // namespace

void setUp() {}
void tearDown() {}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_rule);
  RUN_TEST(test_health_carries_wifi);
  RUN_TEST(test_switch_is_repeated_then_given_up);
  RUN_TEST(test_answer_ends_the_switch);
  RUN_TEST(test_refusal_is_shown_and_a_query_answer_does_not_clear_it);
  RUN_TEST(test_screen_text);
  RUN_TEST(test_icon_follows_node_a);
  return UNITY_END();
}
