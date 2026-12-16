// Native tests for lib/p914_garage: garage Wi-Fi session rules
// (docs/wifi_service.md "When Wi-Fi may be on"), passwords, network name,
// cookies, tokens and log file requests.
#include <string.h>

#include <garage.h>
#include <unity.h>

void setUp() {}
void tearDown() {}

namespace {

using garage::Reason;
using garage::Session;
using garage::State;

// Bench inputs that allow a session: board OK, passwords set, RPM installed
// and stopped, nothing moving.
garage::Inputs bench(uint32_t now_ms) {
  garage::Inputs in;
  in.now_ms = now_ms;
  in.key_rule = false;
  in.board_ok = true;
  in.credentials_set = true;
  in.rpm_installed = true;
  return in;
}

// Inputs with the key rule on, the ignition sense fitted and the key off.
garage::Inputs live(uint32_t now_ms) {
  garage::Inputs in = bench(now_ms);
  in.key_rule = true;
  in.ignition_fitted = true;
  in.key_on = false;
  return in;
}

// Run update() every 100 ms from `from` to `to` (inclusive) with `make`.
template <typename F>
void run(Session& s, uint32_t from, uint32_t to, F make) {
  for (uint32_t t = from; t <= to; t += 100) s.update(make(t));
}

}  // namespace

void test_off_until_requested() {
  Session s;
  run(s, 0, 20000, bench);
  TEST_ASSERT_EQUAL(State::kOff, s.state());
  TEST_ASSERT_FALSE(s.radioOn());
}

void test_bench_starts_after_engine_stopped_5s() {
  Session s;
  s.update(bench(0));  // engine stopped since t=0
  s.request(1000);
  s.update(bench(1000));
  TEST_ASSERT_EQUAL(State::kWaiting, s.state());
  TEST_ASSERT_EQUAL(Reason::kSettling, s.reason());
  run(s, 1100, 4900, bench);
  TEST_ASSERT_EQUAL(State::kWaiting, s.state());
  s.update(bench(5000));
  TEST_ASSERT_EQUAL(State::kOn, s.state());
  TEST_ASSERT_TRUE(s.radioOn());
  TEST_ASSERT_EQUAL_UINT32(1, s.sessions());
}

void test_engine_stopped_long_ago_starts_at_once() {
  Session s;
  run(s, 0, 60000, bench);
  s.request(60000);
  s.update(bench(60100));
  TEST_ASSERT_EQUAL(State::kOn, s.state());
}

void test_engine_turning_waits_then_starts_after_stop() {
  Session s;
  auto turning = [](uint32_t t) {
    garage::Inputs in = bench(t);
    in.engine_turning = true;
    return in;
  };
  s.request(0);
  run(s, 0, 30000, turning);
  TEST_ASSERT_EQUAL(State::kWaiting, s.state());
  TEST_ASSERT_EQUAL(Reason::kEngineTurning, s.reason());
  run(s, 30100, 35000, bench);  // stopped at 30.1 s
  TEST_ASSERT_EQUAL(State::kWaiting, s.state());
  s.update(bench(35100));
  TEST_ASSERT_EQUAL(State::kOn, s.state());
}

void test_engine_turn_ends_session_at_once() {
  Session s;
  run(s, 0, 6000, bench);
  s.request(6000);
  s.update(bench(6000));
  TEST_ASSERT_EQUAL(State::kOn, s.state());
  garage::Inputs in = bench(6100);
  in.engine_turning = true;
  TEST_ASSERT_TRUE(s.update(in));
  TEST_ASSERT_EQUAL(State::kOff, s.state());
  TEST_ASSERT_EQUAL(Reason::kEngineTurning, s.reason());
  // A later stop does not restart it: a new request is needed.
  run(s, 6200, 30000, bench);
  TEST_ASSERT_EQUAL(State::kOff, s.state());
}

void test_moving_blocks_and_ends() {
  Session s;
  auto moving = [](uint32_t t) {
    garage::Inputs in = bench(t);
    in.moving = true;
    return in;
  };
  run(s, 0, 6000, moving);
  s.request(6000);
  run(s, 6000, 12000, moving);
  TEST_ASSERT_EQUAL(State::kWaiting, s.state());
  TEST_ASSERT_EQUAL(Reason::kMoving, s.reason());
  s.update(bench(12100));
  TEST_ASSERT_EQUAL(State::kOn, s.state());
  s.update(moving(12200));
  TEST_ASSERT_EQUAL(State::kOff, s.state());
  TEST_ASSERT_EQUAL(Reason::kMoving, s.reason());
}

void test_request_expires_after_10_min() {
  Session s;
  auto turning = [](uint32_t t) {
    garage::Inputs in = bench(t);
    in.engine_turning = true;
    return in;
  };
  s.request(0);
  run(s, 0, 599900, turning);
  TEST_ASSERT_EQUAL(State::kWaiting, s.state());
  s.update(turning(600000));
  TEST_ASSERT_EQUAL(State::kOff, s.state());
  TEST_ASSERT_EQUAL(Reason::kRequestExpired, s.reason());
}

void test_permanent_blockers_end_a_request() {
  {
    Session s;
    s.request(0);
    garage::Inputs in = bench(0);
    in.board_ok = false;
    s.update(in);
    TEST_ASSERT_EQUAL(State::kOff, s.state());
    TEST_ASSERT_EQUAL(Reason::kBoardFailed, s.reason());
  }
  {
    Session s;
    s.request(0);
    garage::Inputs in = bench(0);
    in.credentials_set = false;
    s.update(in);
    TEST_ASSERT_EQUAL(Reason::kNoPasswords, s.reason());
  }
  {
    Session s;
    s.request(0);
    garage::Inputs in = bench(0);
    in.rpm_installed = false;
    s.update(in);
    TEST_ASSERT_EQUAL(Reason::kRpmNotInstalled, s.reason());
  }
  {
    // The key rule without the ignition sense input never starts.
    Session s;
    s.request(0);
    garage::Inputs in = live(0);
    in.ignition_fitted = false;
    s.update(in);
    TEST_ASSERT_EQUAL(State::kOff, s.state());
    TEST_ASSERT_EQUAL(Reason::kIgnitionNotFitted, s.reason());
  }
}

void test_board_failure_ends_open_session() {
  Session s;
  run(s, 0, 6000, bench);
  s.request(6000);
  s.update(bench(6000));
  TEST_ASSERT_TRUE(s.radioOn());
  garage::Inputs in = bench(6100);
  in.board_ok = false;
  s.update(in);
  TEST_ASSERT_FALSE(s.radioOn());
}

void test_live_needs_key_off_5s() {
  Session s;
  auto key_on = [](uint32_t t) {
    garage::Inputs in = live(t);
    in.key_on = true;
    return in;
  };
  // Requested with the key on (engine stopped): waits for key off.
  run(s, 0, 10000, key_on);
  s.request(10000);
  run(s, 10000, 20000, key_on);
  TEST_ASSERT_EQUAL(State::kWaiting, s.state());
  TEST_ASSERT_EQUAL(Reason::kKeyOn, s.reason());
  run(s, 20100, 25000, live);  // key off at 20.1 s
  TEST_ASSERT_EQUAL(State::kWaiting, s.state());
  TEST_ASSERT_EQUAL(Reason::kSettling, s.reason());
  s.update(live(25100));
  TEST_ASSERT_EQUAL(State::kOn, s.state());
  // Key on ends it at once.
  s.update(key_on(25200));
  TEST_ASSERT_EQUAL(State::kOff, s.state());
  TEST_ASSERT_EQUAL(Reason::kKeyOn, s.reason());
}

void test_bench_ignores_key() {
  Session s;
  auto key_on_bench = [](uint32_t t) {
    garage::Inputs in = bench(t);
    in.key_on = true;  // not read without the key rule
    return in;
  };
  run(s, 0, 6000, key_on_bench);
  s.request(6000);
  s.update(key_on_bench(6000));
  TEST_ASSERT_EQUAL(State::kOn, s.state());
}

void test_idle_timeout_and_device_activity() {
  Session s;
  run(s, 0, 6000, bench);
  s.request(6000);
  s.update(bench(6000));
  TEST_ASSERT_EQUAL(State::kOn, s.state());
  // A device connected for 10 minutes keeps it open.
  auto with_device = [](uint32_t t) {
    garage::Inputs in = bench(t);
    in.devices = 1;
    return in;
  };
  run(s, 6100, 606000, with_device);
  TEST_ASSERT_EQUAL(State::kOn, s.state());
  // Then 15 minutes without one ends it.
  run(s, 606100, 606000 + 15u * 60u * 1000u - 100u, bench);
  TEST_ASSERT_EQUAL(State::kOn, s.state());
  s.update(bench(606000 + 15u * 60u * 1000u));
  TEST_ASSERT_EQUAL(State::kOff, s.state());
  TEST_ASSERT_EQUAL(Reason::kIdleTimeout, s.reason());
}

void test_max_time_60_min() {
  Session s;
  run(s, 0, 6000, bench);
  s.request(6000);
  s.update(bench(6000));
  auto with_device = [](uint32_t t) {
    garage::Inputs in = bench(t);
    in.devices = 1;
    return in;
  };
  const uint32_t end = 6000 + 60u * 60u * 1000u;
  run(s, 6100, end - 100, with_device);
  TEST_ASSERT_EQUAL(State::kOn, s.state());
  TEST_ASSERT_EQUAL_UINT32(100, s.remainingMs(end - 100));
  s.update(with_device(end));
  TEST_ASSERT_EQUAL(State::kOff, s.state());
  TEST_ASSERT_EQUAL(Reason::kMaxTime, s.reason());
  TEST_ASSERT_EQUAL_UINT32(0, s.remainingMs(end));
}

void test_cancel_and_rerequest() {
  Session s;
  run(s, 0, 6000, bench);
  s.request(6000);
  s.update(bench(6000));
  s.cancel();
  TEST_ASSERT_EQUAL(State::kOff, s.state());
  TEST_ASSERT_EQUAL(Reason::kStoppedByUser, s.reason());
  s.update(bench(6100));
  TEST_ASSERT_EQUAL(State::kOff, s.state());
  s.request(6200);
  s.update(bench(6200));
  TEST_ASSERT_EQUAL(State::kOn, s.state());
  TEST_ASSERT_EQUAL_UINT32(2, s.sessions());
}

void test_clock_wrap() {
  Session s;
  const uint32_t t0 = 0xFFFFF000u;
  for (uint32_t i = 0; i <= 60; ++i) s.update(bench(t0 + i * 100u));
  s.request(t0 + 6000u);  // wraps past zero
  s.update(bench(t0 + 6000u));
  TEST_ASSERT_EQUAL(State::kOn, s.state());
}

void test_passwords() {
  TEST_ASSERT_FALSE(garage::validWifiPassword(nullptr));
  TEST_ASSERT_FALSE(garage::validWifiPassword("short-11chr"));
  TEST_ASSERT_TRUE(garage::validWifiPassword("twelve chars"));
  char long64[65];
  memset(long64, 'a', 64);
  long64[64] = '\0';
  TEST_ASSERT_FALSE(garage::validWifiPassword(long64));
  long64[63] = '\0';
  TEST_ASSERT_TRUE(garage::validWifiPassword(long64));
  TEST_ASSERT_FALSE(garage::validWifiPassword("tab\tinside password"));
  TEST_ASSERT_FALSE(garage::validWebPassword("7 chars"));
  TEST_ASSERT_TRUE(garage::validWebPassword("8 chars!"));
}

void test_ssid() {
  const uint8_t mac[6] = {0x24, 0x0A, 0xC4, 0x12, 0xA1, 0x0B};
  char ssid[garage::kSsidLen + 1];
  TEST_ASSERT_TRUE(garage::formatSsid(mac, ssid, sizeof(ssid)));
  TEST_ASSERT_EQUAL_STRING("P914-A10B", ssid);
  char small[garage::kSsidLen];
  TEST_ASSERT_FALSE(garage::formatSsid(mac, small, sizeof(small)));
}

void test_hex_and_tokens() {
  const uint8_t bytes[garage::kTokenBytes] = {0x00, 0x01, 0xAB, 0xFF, 0x10, 0x20, 0x30, 0x40,
                                              0x50, 0x60, 0x70, 0x80, 0x90, 0xA0, 0xB0, 0xC0};
  char token[garage::kTokenHexLen + 1];
  TEST_ASSERT_TRUE(garage::toHex(bytes, sizeof(bytes), token, sizeof(token)));
  TEST_ASSERT_EQUAL_STRING("0001abff102030405060708090a0b0c0", token);
  TEST_ASSERT_TRUE(garage::tokenMatches("0001abff102030405060708090a0b0c0", token));
  TEST_ASSERT_FALSE(garage::tokenMatches("0001abff102030405060708090a0b0c1", token));
  TEST_ASSERT_FALSE(garage::tokenMatches("0001abff102030405060708090a0b0c", token));
  TEST_ASSERT_FALSE(garage::tokenMatches("", token));
  TEST_ASSERT_FALSE(garage::tokenMatches(nullptr, token));
  // An empty (never issued) token matches nothing, not even itself.
  TEST_ASSERT_FALSE(garage::tokenMatches("", ""));
  char tiny[4];
  TEST_ASSERT_FALSE(garage::toHex(bytes, sizeof(bytes), tiny, sizeof(tiny)));
}

void test_form_values() {
  char v[64];
  TEST_ASSERT_TRUE(garage::formValue("pw=secret", "pw", v, sizeof(v)));
  TEST_ASSERT_EQUAL_STRING("secret", v);
  TEST_ASSERT_TRUE(garage::formValue("x=1&pw=a+b%21%7e&y=2", "pw", v, sizeof(v)));
  TEST_ASSERT_EQUAL_STRING("a b!~", v);
  TEST_ASSERT_TRUE(garage::formValue("f=LOG00042.LOG", "f", v, sizeof(v)));
  TEST_ASSERT_EQUAL_STRING("LOG00042.LOG", v);
  TEST_ASSERT_TRUE(garage::formValue("pw=", "pw", v, sizeof(v)));
  TEST_ASSERT_EQUAL_STRING("", v);
  TEST_ASSERT_FALSE(garage::formValue("xpw=1&pwd=2", "pw", v, sizeof(v)));
  TEST_ASSERT_FALSE(garage::formValue("pw=%4", "pw", v, sizeof(v)));
  TEST_ASSERT_FALSE(garage::formValue("pw=%zz", "pw", v, sizeof(v)));
  TEST_ASSERT_FALSE(garage::formValue("pw=a%0Ab", "pw", v, sizeof(v)));  // control character
  TEST_ASSERT_FALSE(garage::formValue("pw=a%00b", "pw", v, sizeof(v)));
  TEST_ASSERT_FALSE(garage::formValue(nullptr, "pw", v, sizeof(v)));
  char small[4];
  TEST_ASSERT_FALSE(garage::formValue("pw=abcd", "pw", small, sizeof(small)));
  TEST_ASSERT_TRUE(garage::formValue("pw=abc", "pw", small, sizeof(small)));
}

void test_file_requests() {
  uint32_t n = 0;
  bool info = true;
  TEST_ASSERT_TRUE(garage::parseFileRequest("LOG00042.LOG", n, info));
  TEST_ASSERT_EQUAL_UINT32(42, n);
  TEST_ASSERT_FALSE(info);
  TEST_ASSERT_TRUE(garage::parseFileRequest("log00042.txt", n, info));
  TEST_ASSERT_TRUE(info);
  TEST_ASSERT_TRUE(garage::parseFileRequest("LOG99999.LOG", n, info));
  TEST_ASSERT_EQUAL_UINT32(99999, n);
  TEST_ASSERT_FALSE(garage::parseFileRequest("LOG00000.LOG", n, info));
  TEST_ASSERT_FALSE(garage::parseFileRequest("../LOG00042.LOG", n, info));
  TEST_ASSERT_FALSE(garage::parseFileRequest("/P914/LOG00042.LOG", n, info));
  TEST_ASSERT_FALSE(garage::parseFileRequest("LOG0004.LOG", n, info));
  TEST_ASSERT_FALSE(garage::parseFileRequest("LOG000042.LOG", n, info));
  TEST_ASSERT_FALSE(garage::parseFileRequest("LOG00042.BIN", n, info));
  TEST_ASSERT_FALSE(garage::parseFileRequest("LOG0004A.LOG", n, info));
  TEST_ASSERT_FALSE(garage::parseFileRequest("CHECK.TMP", n, info));
  TEST_ASSERT_FALSE(garage::parseFileRequest("", n, info));
  TEST_ASSERT_FALSE(garage::parseFileRequest(nullptr, n, info));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_off_until_requested);
  RUN_TEST(test_bench_starts_after_engine_stopped_5s);
  RUN_TEST(test_engine_stopped_long_ago_starts_at_once);
  RUN_TEST(test_engine_turning_waits_then_starts_after_stop);
  RUN_TEST(test_engine_turn_ends_session_at_once);
  RUN_TEST(test_moving_blocks_and_ends);
  RUN_TEST(test_request_expires_after_10_min);
  RUN_TEST(test_permanent_blockers_end_a_request);
  RUN_TEST(test_board_failure_ends_open_session);
  RUN_TEST(test_live_needs_key_off_5s);
  RUN_TEST(test_bench_ignores_key);
  RUN_TEST(test_idle_timeout_and_device_activity);
  RUN_TEST(test_max_time_60_min);
  RUN_TEST(test_cancel_and_rerequest);
  RUN_TEST(test_clock_wrap);
  RUN_TEST(test_passwords);
  RUN_TEST(test_ssid);
  RUN_TEST(test_hex_and_tokens);
  RUN_TEST(test_form_values);
  RUN_TEST(test_file_requests);
  return UNITY_END();
}
