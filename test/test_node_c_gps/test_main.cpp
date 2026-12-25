// Native tests for lib/p914_gps: UBX framing, parser, NAV-PVT decoding,
// CAN unit conversions and the link (baud probe + setup) state machine.
#include <string.h>

#include <gps.h>
#include <unity.h>

using gps::Event;
using gps::LinkState;
using gps::SetupStep;

void setUp() {}
void tearDown() {}

namespace {

void put32(uint8_t* p, uint32_t v) {
  for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i));
}

struct PvtFields {
  uint16_t year = 2026;
  uint8_t month = 12, day = 15, hour = 12, minute = 0, second = 0;
  uint8_t valid = 0x07;
  int32_t nano = 0;
  uint8_t fix = 3, flags = 0x01, sats = 9;
  int32_t lon = 85000000, lat = 489000000;
  int32_t speed = 27778;     // mm/s = 100.0 km/h
  int32_t head = 12345678;   // 123.45678 deg
  uint32_t s_acc = 300;
};

size_t navPvtFrame(const PvtFields& f, uint8_t* out, size_t cap) {
  uint8_t p[gps::kNavPvtLen] = {};
  put32(&p[0], 123456);
  p[4] = static_cast<uint8_t>(f.year);
  p[5] = static_cast<uint8_t>(f.year >> 8);
  p[6] = f.month;
  p[7] = f.day;
  p[8] = f.hour;
  p[9] = f.minute;
  p[10] = f.second;
  p[11] = f.valid;
  put32(&p[16], static_cast<uint32_t>(f.nano));
  p[20] = f.fix;
  p[21] = f.flags;
  p[23] = f.sats;
  put32(&p[24], static_cast<uint32_t>(f.lon));
  put32(&p[28], static_cast<uint32_t>(f.lat));
  put32(&p[36], 120000);
  put32(&p[40], 2500);
  put32(&p[60], static_cast<uint32_t>(f.speed));
  put32(&p[64], static_cast<uint32_t>(f.head));
  put32(&p[68], f.s_acc);
  return gps::buildFrame(gps::kClassNav, gps::kIdNavPvt, p, sizeof(p), out, cap);
}

Event feedAll(gps::Parser& parser, const uint8_t* data, size_t n) {
  Event last = Event::kNone;
  for (size_t i = 0; i < n; ++i) {
    const Event e = parser.feed(data[i]);
    if (e != Event::kNone) last = e;
  }
  return last;
}

Event feedStr(gps::Parser& parser, const char* s) {
  return feedAll(parser, reinterpret_cast<const uint8_t*>(s), strlen(s));
}

size_t ackFrame(uint8_t cls, uint8_t id, bool ack, uint8_t* out, size_t cap) {
  const uint8_t p[2] = {cls, id};
  return gps::buildFrame(gps::kClassAck, ack ? gps::kIdAckAck : gps::kIdAckNak, p, 2, out, cap);
}

gps::NavPvt pvt(const PvtFields& f) {
  uint8_t buf[120];
  const size_t n = navPvtFrame(f, buf, sizeof(buf));
  gps::NavPvt out;
  gps::decodeNavPvt(&buf[6], static_cast<uint16_t>(n - gps::kFrameOverhead), out);
  return out;
}

}  // namespace

// ---------------------------------------------------------------------------
// Framing
// ---------------------------------------------------------------------------
void test_cfg_msg_nav_pvt_known_bytes() {
  // Widely published: B5 62 06 01 03 00 01 07 01 13 51
  uint8_t out[16];
  const size_t n = gps::buildCfgMsg(gps::kClassNav, gps::kIdNavPvt, 1, out, sizeof(out));
  const uint8_t expected[] = {0xB5, 0x62, 0x06, 0x01, 0x03, 0x00, 0x01, 0x07, 0x01, 0x13, 0x51};
  TEST_ASSERT_EQUAL(sizeof(expected), n);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, out, n);
}

void test_cfg_rate_10hz_bytes() {
  uint8_t out[16];
  const size_t n = gps::buildCfgRate(100, out, sizeof(out));
  const uint8_t expected[] = {0xB5, 0x62, 0x06, 0x08, 0x06, 0x00, 0x64, 0x00,
                              0x01, 0x00, 0x00, 0x00, 0x79, 0x10};
  TEST_ASSERT_EQUAL(sizeof(expected), n);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, out, n);
}

void test_cfg_prt_fields() {
  uint8_t out[gps::kMaxSetupFrame];
  const size_t n = gps::buildCfgPrtUart(115200, out, sizeof(out));
  TEST_ASSERT_EQUAL(28, n);
  TEST_ASSERT_EQUAL_HEX8(gps::kIdCfgPrt, out[3]);
  TEST_ASSERT_EQUAL_HEX8(1, out[6]);                         // UART1
  TEST_ASSERT_EQUAL_HEX8(0xD0, out[10]);                     // 8N1
  TEST_ASSERT_EQUAL_HEX8(0x08, out[11]);
  TEST_ASSERT_EQUAL_HEX8(0x00, out[14]);                     // 115200 = 0x0001C200
  TEST_ASSERT_EQUAL_HEX8(0xC2, out[15]);
  TEST_ASSERT_EQUAL_HEX8(0x01, out[16]);
  TEST_ASSERT_EQUAL_HEX8(0x03, out[18]);                     // in UBX + NMEA
  TEST_ASSERT_EQUAL_HEX8(0x01, out[20]);                     // out UBX only
  gps::Parser parser;  // and it parses back as a valid frame
  TEST_ASSERT_EQUAL(Event::kOtherUbx, feedAll(parser, out, n));
}

void test_build_frame_too_small() {
  uint8_t out[10];
  TEST_ASSERT_EQUAL(0, gps::buildCfgPrtUart(9600, out, sizeof(out)));
}

// ---------------------------------------------------------------------------
// Parser
// ---------------------------------------------------------------------------
void test_parser_nav_pvt_after_noise() {
  uint8_t buf[140];
  const uint8_t noise[] = {0x00, 0xB5, 0x13, 0xB5, 0xFF, '$', 'x'};
  memcpy(buf, noise, sizeof(noise));
  const size_t n = navPvtFrame(PvtFields(), buf + sizeof(noise), sizeof(buf) - sizeof(noise));
  gps::Parser parser;
  TEST_ASSERT_EQUAL(Event::kNavPvt, feedAll(parser, buf, sizeof(noise) + n));
  const gps::NavPvt& p = parser.navPvt();
  TEST_ASSERT_EQUAL(2026, p.year);
  TEST_ASSERT_EQUAL(9, p.num_sv);
  TEST_ASSERT_EQUAL(3, p.fix_type);
  TEST_ASSERT_EQUAL_INT32(489000000, p.lat_e7);
  TEST_ASSERT_EQUAL_INT32(85000000, p.lon_e7);
  TEST_ASSERT_EQUAL_INT32(27778, p.g_speed_mms);
  TEST_ASSERT_EQUAL_UINT32(300, p.s_acc_mms);
}

void test_parser_bad_checksum_is_counted() {
  uint8_t buf[120];
  const size_t n = navPvtFrame(PvtFields(), buf, sizeof(buf));
  buf[20] ^= 0x01;
  gps::Parser parser;
  TEST_ASSERT_EQUAL(Event::kNone, feedAll(parser, buf, n));
  TEST_ASSERT_EQUAL_UINT32(1, parser.checksumErrors());
  // The next good frame still parses.
  const size_t m = navPvtFrame(PvtFields(), buf, sizeof(buf));
  TEST_ASSERT_EQUAL(Event::kNavPvt, feedAll(parser, buf, m));
}

void test_parser_ack_and_nak() {
  uint8_t buf[16];
  gps::Parser parser;
  size_t n = ackFrame(gps::kClassCfg, gps::kIdCfgRate, true, buf, sizeof(buf));
  TEST_ASSERT_EQUAL(Event::kAck, feedAll(parser, buf, n));
  TEST_ASSERT_EQUAL_HEX8(gps::kClassCfg, parser.ackClass());
  TEST_ASSERT_EQUAL_HEX8(gps::kIdCfgRate, parser.ackId());
  n = ackFrame(gps::kClassCfg, gps::kIdCfgMsg, false, buf, sizeof(buf));
  TEST_ASSERT_EQUAL(Event::kNak, feedAll(parser, buf, n));
  TEST_ASSERT_EQUAL_HEX8(gps::kIdCfgMsg, parser.ackId());
}

void test_parser_skips_long_message() {
  uint8_t payload[200];
  for (size_t i = 0; i < sizeof(payload); ++i) payload[i] = static_cast<uint8_t>(i);
  uint8_t buf[220];
  const size_t n = gps::buildFrame(0x0A, 0x04, payload, sizeof(payload), buf, sizeof(buf));
  gps::Parser parser;
  TEST_ASSERT_EQUAL(Event::kOtherUbx, feedAll(parser, buf, n));
  TEST_ASSERT_EQUAL_UINT32(0, parser.checksumErrors());
}

// Line noise that looks like a header with a huge length must not swallow the
// frames that follow it (65535 bytes is over a minute at 9600 baud).
void test_parser_drops_impossible_length() {
  const uint8_t noise[] = {gps::kSync1, gps::kSync2, 0x01, 0x07, 0xFF, 0xFF};
  uint8_t ack[16];
  const uint8_t payload[2] = {gps::kClassCfg, gps::kIdCfgMsg};
  const size_t n = gps::buildFrame(gps::kClassAck, gps::kIdAckAck, payload, 2, ack, sizeof(ack));
  gps::Parser parser;
  feedAll(parser, noise, sizeof(noise));
  TEST_ASSERT_EQUAL(Event::kAck, feedAll(parser, ack, n));
}

void test_parser_nmea() {
  gps::Parser parser;
  TEST_ASSERT_EQUAL(Event::kNmea,
                    feedStr(parser, "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47\r\n"));
  TEST_ASSERT_EQUAL(Event::kNone,
                    feedStr(parser, "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*48\r\n"));
  TEST_ASSERT_EQUAL(Event::kNone, feedStr(parser, "$GPGGA,no-star\r\n"));
  TEST_ASSERT_EQUAL(Event::kNone, feedStr(parser, "$GP*4\r\n"));
}

// ---------------------------------------------------------------------------
// Conversions
// ---------------------------------------------------------------------------
void test_fix_type_mapping() {
  PvtFields f;
  TEST_ASSERT_EQUAL(3, gps::canFixType(pvt(f)));
  f.fix = 2;
  TEST_ASSERT_EQUAL(2, gps::canFixType(pvt(f)));
  f.fix = 4;
  TEST_ASSERT_EQUAL(3, gps::canFixType(pvt(f)));
  f.fix = 5;  // time only
  TEST_ASSERT_EQUAL(0, gps::canFixType(pvt(f)));
  f.fix = 3;
  f.flags = 0;  // not gnssFixOK
  TEST_ASSERT_EQUAL(0, gps::canFixType(pvt(f)));
}

void test_speed_and_heading() {
  PvtFields f;
  TEST_ASSERT_EQUAL_UINT16(1000, gps::speedKphX10(pvt(f)));
  TEST_ASSERT_EQUAL_UINT16(1235, gps::headingX10(pvt(f)));
  f.speed = 0;
  f.head = -1000000;  // -10 deg -> 350.0
  TEST_ASSERT_EQUAL_UINT16(0, gps::speedKphX10(pvt(f)));
  TEST_ASSERT_EQUAL_UINT16(3500, gps::headingX10(pvt(f)));
  f.head = 35999990;  // 359.9999 -> rounds to 360.0 -> 0
  TEST_ASSERT_EQUAL_UINT16(0, gps::headingX10(pvt(f)));
  f.fix = 0;
  TEST_ASSERT_EQUAL_HEX16(0xFFFF, gps::speedKphX10(pvt(f)));
  TEST_ASSERT_EQUAL_HEX16(0xFFFF, gps::headingX10(pvt(f)));
}

void test_unix_time() {
  PvtFields f;
  TEST_ASSERT_TRUE(gps::timeValid(pvt(f)));
  TEST_ASSERT_EQUAL_UINT32(1797336000u, gps::unixSeconds(pvt(f)));
  TEST_ASSERT_EQUAL_UINT16(0, gps::milliseconds(pvt(f)));
  f.nano = 250000000;
  TEST_ASSERT_EQUAL_UINT16(250, gps::milliseconds(pvt(f)));
  f.nano = -2000000;  // 11:59:59.998
  TEST_ASSERT_EQUAL_UINT32(1797335999u, gps::unixSeconds(pvt(f)));
  TEST_ASSERT_EQUAL_UINT16(998, gps::milliseconds(pvt(f)));
  TEST_ASSERT_EQUAL_INT32(11017, static_cast<int32_t>(gps::daysFromCivil(2000, 3, 1)));  // 951868800 / 86400
  f.valid = 0x03;  // not fully resolved
  TEST_ASSERT_FALSE(gps::timeValid(pvt(f)));
}

void test_speed_trusted() {
  PvtFields f;
  TEST_ASSERT_TRUE(gps::speedTrusted(pvt(f), 100, 500, 1000));
  TEST_ASSERT_FALSE(gps::speedTrusted(pvt(f), 600, 500, 1000));  // too old
  f.s_acc = 1500;
  TEST_ASSERT_FALSE(gps::speedTrusted(pvt(f), 100, 500, 1000));  // too inaccurate
  f.s_acc = 300;
  f.fix = 0;
  TEST_ASSERT_FALSE(gps::speedTrusted(pvt(f), 100, 500, 1000));  // no fix
}

// ---------------------------------------------------------------------------
// Link
// ---------------------------------------------------------------------------
void ack(gps::Link& link, SetupStep step, uint32_t now) {
  const uint8_t id = step == SetupStep::kCfgPrt    ? gps::kIdCfgPrt
                     : step == SetupStep::kCfgRate ? gps::kIdCfgRate
                                                   : gps::kIdCfgMsg;
  link.onEvent(Event::kAck, gps::kClassCfg, id, now);
}

void test_link_found_at_115200() {
  gps::Link link;
  gps::Action a = link.start(0);
  TEST_ASSERT_EQUAL_UINT32(115200, a.baud);
  TEST_ASSERT_EQUAL(LinkState::kProbeFast, link.state());
  a = link.onEvent(Event::kNavPvt, 0, 0, 100);
  TEST_ASSERT_EQUAL(SetupStep::kCfgPrt, a.send);
  TEST_ASSERT_EQUAL_UINT32(0, a.baud);
  a = link.onEvent(Event::kAck, gps::kClassCfg, gps::kIdCfgPrt, 150);
  TEST_ASSERT_EQUAL(SetupStep::kCfgRate, a.send);
  a = link.onEvent(Event::kAck, gps::kClassCfg, gps::kIdCfgRate, 200);
  TEST_ASSERT_EQUAL(SetupStep::kCfgMsgPvt, a.send);
  a = link.onEvent(Event::kAck, gps::kClassCfg, gps::kIdCfgMsg, 250);
  TEST_ASSERT_EQUAL(SetupStep::kNone, a.send);
  TEST_ASSERT_TRUE(link.running());
  TEST_ASSERT_EQUAL_UINT32(1, link.setups());
}

void test_link_found_at_9600_switches_baud() {
  gps::Link link;
  link.start(0);
  gps::Action a = link.tick(1500);  // nothing at 115200
  TEST_ASSERT_EQUAL_UINT32(9600, a.baud);
  TEST_ASSERT_EQUAL(LinkState::kProbeSlow, link.state());
  a = link.onEvent(Event::kNmea, 0, 0, 2000);  // NMEA at 9600
  TEST_ASSERT_EQUAL(SetupStep::kCfgPrt, a.send);
  TEST_ASSERT_EQUAL_UINT32(0, a.baud);  // sent at 9600 first
  TEST_ASSERT_EQUAL(LinkState::kSwitchBaud, link.state());
  a = link.tick(2050);
  TEST_ASSERT_EQUAL(SetupStep::kNone, a.send);  // not yet
  a = link.tick(2100);
  TEST_ASSERT_EQUAL_UINT32(115200, a.baud);
  TEST_ASSERT_EQUAL(SetupStep::kCfgPrt, a.send);  // again, at 115200
  ack(link, SetupStep::kCfgPrt, 2150);
  ack(link, SetupStep::kCfgRate, 2200);
  ack(link, SetupStep::kCfgMsgPvt, 2250);
  TEST_ASSERT_TRUE(link.running());
  TEST_ASSERT_EQUAL_UINT32(115200, link.baud());
}

void test_link_no_gps_after_rounds_then_retries() {
  gps::Link link;
  link.start(0);
  uint32_t t = 0;
  for (int round = 0; round < 3; ++round) {
    t += 1500;
    link.tick(t);  // -> 9600
    t += 2500;
    link.tick(t);  // -> 115200 again, or no GPS
  }
  TEST_ASSERT_EQUAL(LinkState::kNoGps, link.state());
  TEST_ASSERT_TRUE(link.faulty());
  TEST_ASSERT_EQUAL(SetupStep::kNone, link.tick(t + 5000).send);
  const gps::Action a = link.tick(t + 10000);
  TEST_ASSERT_EQUAL(LinkState::kProbeFast, link.state());
  TEST_ASSERT_EQUAL_UINT32(115200, a.baud);
  TEST_ASSERT_FALSE(link.faulty());
}

void test_link_retries_then_setup_failed() {
  gps::Link link;
  link.start(0);
  link.onEvent(Event::kNmea, 0, 0, 10);  // CFG-PRT try 1
  gps::Action a = link.tick(310);       // timeout -> try 2
  TEST_ASSERT_EQUAL(SetupStep::kCfgPrt, a.send);
  a = link.tick(610);  // try 3
  TEST_ASSERT_EQUAL(SetupStep::kCfgPrt, a.send);
  a = link.tick(910);  // give up
  TEST_ASSERT_EQUAL(SetupStep::kNone, a.send);
  TEST_ASSERT_EQUAL(LinkState::kSetupFailed, link.state());
  TEST_ASSERT_TRUE(link.faulty());
}

void test_link_nak_retries_same_step() {
  gps::Link link;
  link.start(0);
  link.onEvent(Event::kNavPvt, 0, 0, 10);
  ack(link, SetupStep::kCfgPrt, 20);
  gps::Action a = link.onEvent(Event::kNak, gps::kClassCfg, gps::kIdCfgRate, 30);
  TEST_ASSERT_EQUAL(SetupStep::kCfgRate, a.send);
  // An ACK for a different message is ignored.
  a = link.onEvent(Event::kAck, gps::kClassCfg, gps::kIdCfgPrt, 40);
  TEST_ASSERT_EQUAL(SetupStep::kNone, a.send);
  TEST_ASSERT_EQUAL(LinkState::kConfigure, link.state());
}

void test_link_lost_and_found_again() {
  gps::Link link;
  link.start(0);
  link.onEvent(Event::kNavPvt, 0, 0, 10);
  ack(link, SetupStep::kCfgPrt, 20);
  ack(link, SetupStep::kCfgRate, 30);
  ack(link, SetupStep::kCfgMsgPvt, 40);
  link.onEvent(Event::kNavPvt, 0, 0, 1000);
  link.tick(2900);
  TEST_ASSERT_TRUE(link.running());
  link.tick(3100);  // 2.1 s without NAV-PVT
  TEST_ASSERT_EQUAL(LinkState::kProbeFast, link.state());
  TEST_ASSERT_EQUAL_UINT32(1, link.losses());
}

void test_link_build_step() {
  gps::Link link;
  uint8_t out[gps::kMaxSetupFrame];
  TEST_ASSERT_EQUAL(28, link.buildStep(SetupStep::kCfgPrt, out, sizeof(out)));
  TEST_ASSERT_EQUAL(14, link.buildStep(SetupStep::kCfgRate, out, sizeof(out)));
  TEST_ASSERT_EQUAL(11, link.buildStep(SetupStep::kCfgMsgPvt, out, sizeof(out)));
  TEST_ASSERT_EQUAL(0, link.buildStep(SetupStep::kNone, out, sizeof(out)));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_cfg_msg_nav_pvt_known_bytes);
  RUN_TEST(test_cfg_rate_10hz_bytes);
  RUN_TEST(test_cfg_prt_fields);
  RUN_TEST(test_build_frame_too_small);
  RUN_TEST(test_parser_nav_pvt_after_noise);
  RUN_TEST(test_parser_bad_checksum_is_counted);
  RUN_TEST(test_parser_ack_and_nak);
  RUN_TEST(test_parser_skips_long_message);
  RUN_TEST(test_parser_drops_impossible_length);
  RUN_TEST(test_parser_nmea);
  RUN_TEST(test_fix_type_mapping);
  RUN_TEST(test_speed_and_heading);
  RUN_TEST(test_unix_time);
  RUN_TEST(test_speed_trusted);
  RUN_TEST(test_link_found_at_115200);
  RUN_TEST(test_link_found_at_9600_switches_baud);
  RUN_TEST(test_link_no_gps_after_rounds_then_retries);
  RUN_TEST(test_link_retries_then_setup_failed);
  RUN_TEST(test_link_nak_retries_same_step);
  RUN_TEST(test_link_lost_and_found_again);
  RUN_TEST(test_link_build_step);
  return UNITY_END();
}
