// Native tests for lib/p914_modem: the SIM7080G's answers, the map link, the
// low-battery rule and the cap on outgoing texts. Positions are made up.
#include <string.h>

#include <modem.h>
#include <unity.h>

void setUp() {}
void tearDown() {}

void test_signal_and_registration() {
  TEST_ASSERT_EQUAL(18, modem::parseCsq("+CSQ: 18,99"));
  TEST_ASSERT_EQUAL(-1, modem::parseCsq("+CSQ: 99,99"));
  TEST_ASSERT_EQUAL(-1, modem::parseCsq("OK"));
  TEST_ASSERT_TRUE(modem::parseCeregRegistered("+CEREG: 0,1"));
  TEST_ASSERT_TRUE(modem::parseCeregRegistered("+CEREG: 0,5"));
  TEST_ASSERT_FALSE(modem::parseCeregRegistered("+CEREG: 0,2"));
  TEST_ASSERT_FALSE(modem::parseCeregRegistered("+CEREG: 1"));
  TEST_ASSERT_TRUE(modem::parseSimReady("+CPIN: READY"));
  TEST_ASSERT_FALSE(modem::parseSimReady("+CPIN: SIM PIN"));
}

void test_sms_headers() {
  TEST_ASSERT_EQUAL(3, modem::parseCmglIndex("+CMGL: 3,\"REC UNREAD\",\"+447700900001\""));
  TEST_ASSERT_EQUAL(-1, modem::parseCmglIndex("hello +CMGL: 3,"));
  char from[20];
  TEST_ASSERT_TRUE(modem::parseCmgrSender(
      "+CMGR: \"REC UNREAD\",\"+447700900001\",\"\",\"26/01/02,03:04:05+00\"", from,
      sizeof(from)));
  TEST_ASSERT_EQUAL_STRING("+447700900001", from);
  TEST_ASSERT_FALSE(modem::parseCmgrSender("+CMGR: \"REC UNREAD\"", from, sizeof(from)));
  TEST_ASSERT_FALSE(modem::parseCmgrSender("+CMGR: \"R\",\"+447700900001\"", from, 5));
}

void test_position_and_map_link() {
  modem::Position p;
  TEST_ASSERT_TRUE(modem::parseCgnsinf(
      "+CGNSINF: 1,1,20260102030405.000,12.500000,-0.000700,10.0,0.0,0.0,1,,1.0", p));
  TEST_ASSERT_EQUAL_INT32(12500000, p.lat_udeg);
  TEST_ASSERT_EQUAL_INT32(-700, p.lon_udeg);
  TEST_ASSERT_EQUAL_STRING("2026-01-02 03:04", p.utc);
  char link[80];
  modem::formatMapLink(p, link, sizeof(link));
  TEST_ASSERT_EQUAL_STRING("https://maps.google.com/?q=12.500000,-0.000700", link);
}

void test_no_fix_is_refused() {
  modem::Position p;
  TEST_ASSERT_FALSE(modem::parseCgnsinf("+CGNSINF: 1,0,,,,,,,0", p));
  TEST_ASSERT_FALSE(modem::parseCgnsinf("+CGNSINF: 1,1,20260102030405.000,,", p));
  TEST_ASSERT_FALSE(modem::parseCgnsinf("+CGNSINF: 1,1,20260102030405.000,95.0,1.0", p));
  TEST_ASSERT_FALSE(modem::parseCgnsinf("+CGNSINF: 1,1,20260102030405.000,0.000000,0.000000", p));
  TEST_ASSERT_FALSE(p.valid);
}

void test_low_battery_needs_five_minutes_with_key_off() {
  modem::LowBattery b;
  TEST_ASSERT_FALSE(b.update(11500, false, 0));
  TEST_ASSERT_FALSE(b.update(11500, false, 299999));
  TEST_ASSERT_TRUE(b.update(11500, false, 300000));
  TEST_ASSERT_TRUE(b.update(12200, false, 400000));  // not yet above 12.6 V
  TEST_ASSERT_FALSE(b.update(12700, false, 500000));
}

void test_low_battery_ignores_cranking_and_a_missing_monitor() {
  modem::LowBattery b;
  b.update(11500, false, 0);
  TEST_ASSERT_FALSE(b.update(11500, true, 400000));  // key on restarts the count
  TEST_ASSERT_FALSE(b.update(11500, false, 500000));
  TEST_ASSERT_FALSE(b.update(1500, false, 2000000));  // floating input
}

void test_send_cap() {
  modem::SendCap c(2, 1, 1000);
  TEST_ASSERT_TRUE(c.take(0, false));
  TEST_ASSERT_TRUE(c.take(1, false));
  TEST_ASSERT_FALSE(c.ready(2));
  TEST_ASSERT_FALSE(c.take(2, false));
  TEST_ASSERT_TRUE(c.ready(1000));
  TEST_ASSERT_TRUE(c.take(1000, false));
}

void test_routine_texts_leave_room_for_the_others() {
  modem::SendCap c(5, 2, 1000);
  TEST_ASSERT_TRUE(c.take(0, true));
  TEST_ASSERT_TRUE(c.take(1, true));
  for (uint32_t t = 2; t < 20; ++t) TEST_ASSERT_FALSE(c.take(t, true));
  TEST_ASSERT_TRUE(c.ready(20));
  for (uint32_t t = 20; t < 23; ++t) TEST_ASSERT_TRUE(c.take(t, false));
  TEST_ASSERT_FALSE(c.take(23, false));
  TEST_ASSERT_TRUE(c.take(1000, true));  // a new hour
}

void test_speed_and_heading() {
  modem::Position p;
  TEST_ASSERT_TRUE(modem::parseCgnsinf(
      "+CGNSINF: 1,1,20260102030405.000,12.500000,-0.000700,10.0,54.37,271.90,1,,1.0", p));
  TEST_ASSERT_EQUAL_UINT16(543, p.speed_kmh_x10);
  TEST_ASSERT_EQUAL_UINT16(271, p.heading_deg);
  TEST_ASSERT_TRUE(modem::parseCgnsinf(
      "+CGNSINF: 1,1,20260102030405.000,12.500000,-0.000700,10.0,3.05,360.00,1", p));
  TEST_ASSERT_EQUAL_UINT16(30, p.speed_kmh_x10);
  TEST_ASSERT_EQUAL_UINT16(0, p.heading_deg);
  TEST_ASSERT_TRUE(modem::parseCgnsinf(  // empty fields, and a short line
      "+CGNSINF: 1,1,20260102030405.000,12.500000,-0.000700,10.0,,,1", p));
  TEST_ASSERT_EQUAL_UINT16(0, p.speed_kmh_x10);
  TEST_ASSERT_TRUE(modem::parseCgnsinf("+CGNSINF: 1,1,20260102030405.000,12.5,-0.0007", p));
  TEST_ASSERT_EQUAL_UINT16(0, p.speed_kmh_x10);
}

void test_reports_fit_one_text() {
  modem::Position p;
  char out[161];
  modem::formatReport(p, modem::ReportKind::kLast, out, sizeof(out));
  TEST_ASSERT_EQUAL_STRING("P914 last position before switching off: none yet.", out);
  TEST_ASSERT_TRUE(modem::parseCgnsinf(
      "+CGNSINF: 1,1,20260102030405.000,-12.500000,-170.000700,10.0,154.37,271.90,1", p));
  modem::formatReport(p, modem::ReportKind::kMoving, out, sizeof(out));
  TEST_ASSERT_EQUAL_STRING("P914 position: https://maps.google.com/?q=-12.500000,-170.000700 "
                           "154 km/h, heading 271 (2026-01-02 03:04 UTC)", out);
  modem::formatReport(p, modem::ReportKind::kLast, out, sizeof(out));
  TEST_ASSERT_EQUAL_STRING("P914 last position before switching off: "
                           "https://maps.google.com/?q=-12.500000,-170.000700 stopped "
                           "(2026-01-02 03:04 UTC)", out);
  TEST_ASSERT_LESS_THAN(160, strlen(out));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_signal_and_registration);
  RUN_TEST(test_sms_headers);
  RUN_TEST(test_position_and_map_link);
  RUN_TEST(test_no_fix_is_refused);
  RUN_TEST(test_low_battery_needs_five_minutes_with_key_off);
  RUN_TEST(test_low_battery_ignores_cranking_and_a_missing_monitor);
  RUN_TEST(test_send_cap);
  RUN_TEST(test_speed_and_heading);
  RUN_TEST(test_reports_fit_one_text);
  RUN_TEST(test_routine_texts_leave_room_for_the_others);
  return UNITY_END();
}
