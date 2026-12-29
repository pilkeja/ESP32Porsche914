// Native unit tests for lib/p914_can: pack/decode round trips, byte order,
// status packing and not-available values.
//
// Run with: pio test -e native
#include <math.h>
#include <string.h>
#include <unity.h>

#include <p914_can.h>

using p914::CanFrame;
using p914::SignalState;

void setUp() {}
void tearDown() {}

// ---------------------------------------------------------------------------
// Byte helpers
// ---------------------------------------------------------------------------
void test_little_endian_u16_u32() {
  uint8_t b[4] = {};
  p914::putU16(b, 0x1234);
  TEST_ASSERT_EQUAL_HEX8(0x34, b[0]);
  TEST_ASSERT_EQUAL_HEX8(0x12, b[1]);
  TEST_ASSERT_EQUAL_HEX16(0x1234, p914::getU16(b));

  p914::putU32(b, 0xA1B2C3D4u);
  TEST_ASSERT_EQUAL_HEX8(0xD4, b[0]);
  TEST_ASSERT_EQUAL_HEX8(0xC3, b[1]);
  TEST_ASSERT_EQUAL_HEX8(0xB2, b[2]);
  TEST_ASSERT_EQUAL_HEX8(0xA1, b[3]);
  TEST_ASSERT_EQUAL_HEX32(0xA1B2C3D4u, p914::getU32(b));
}

void test_signed_round_trip() {
  uint8_t b[4] = {};
  p914::putI16(b, -1234);
  TEST_ASSERT_EQUAL_INT16(-1234, p914::getI16(b));
  p914::putI32(b, -123456789);
  TEST_ASSERT_EQUAL_INT32(-123456789, p914::getI32(b));
  p914::putI16(b, p914::kNaI16);
  TEST_ASSERT_EQUAL_HEX8(0xFF, b[0]);
  TEST_ASSERT_EQUAL_HEX8(0x7F, b[1]);
}

// ---------------------------------------------------------------------------
// Status byte
// ---------------------------------------------------------------------------
void test_status_byte_layout() {
  // rpm OK, tps stale, map fault, 4th unused -> not fitted
  const uint8_t s = p914::statusByte(SignalState::kOk, SignalState::kStale, SignalState::kFault);
  TEST_ASSERT_EQUAL_HEX8(0b11100100, s);
  TEST_ASSERT_EQUAL(SignalState::kOk, p914::statusAt(s, 0));
  TEST_ASSERT_EQUAL(SignalState::kStale, p914::statusAt(s, 1));
  TEST_ASSERT_EQUAL(SignalState::kFault, p914::statusAt(s, 2));
  TEST_ASSERT_EQUAL(SignalState::kNotFitted, p914::statusAt(s, 3));
}

void test_status_byte_all_ok_is_zero() {
  TEST_ASSERT_EQUAL_HEX8(0x00, p914::statusByte(SignalState::kOk, SignalState::kOk,
                                                SignalState::kOk, SignalState::kOk));
  TEST_ASSERT_EQUAL_HEX8(0xFF, p914::statusByte(SignalState::kNotFitted));
}

// ---------------------------------------------------------------------------
// Scaling and not-available values
// ---------------------------------------------------------------------------
void test_encode_u16_scaling_and_saturation() {
  TEST_ASSERT_EQUAL_UINT16(3000, p914::encodeU16(3000.0f, 1.0f));
  TEST_ASSERT_EQUAL_UINT16(456, p914::encodeU16(45.64f, 10.0f));  // rounds
  TEST_ASSERT_EQUAL_UINT16(0, p914::encodeU16(-5.0f, 1.0f));      // clamps at 0
  // A real value never encodes as the sentinel.
  TEST_ASSERT_EQUAL_UINT16(0xFFFE, p914::encodeU16(1.0e9f, 1.0f));
  TEST_ASSERT_EQUAL_UINT16(0xFFFE, p914::encodeU16(65535.0f, 1.0f));
}

void test_encode_non_finite_is_not_available() {
  TEST_ASSERT_EQUAL_UINT16(p914::kNaU16, p914::encodeU16(NAN, 1.0f));
  TEST_ASSERT_EQUAL_UINT16(p914::kNaU16, p914::encodeU16(INFINITY, 1.0f));
  TEST_ASSERT_EQUAL_INT16(p914::kNaI16, p914::encodeI16(NAN, 1.0f));
}

void test_encode_i16() {
  TEST_ASSERT_EQUAL_INT16(-405, p914::encodeI16(-40.5f, 10.0f));
  TEST_ASSERT_EQUAL_INT16(8500, p914::encodeI16(850.0f, 10.0f));
  TEST_ASSERT_EQUAL_INT16(0x7FFE, p914::encodeI16(1.0e9f, 1.0f));
  TEST_ASSERT_EQUAL_INT16(-32768, p914::encodeI16(-1.0e9f, 1.0f));
}

void test_sentinels() {
  TEST_ASSERT_EQUAL_HEX16(0xFFFF, p914::kNaU16);
  TEST_ASSERT_EQUAL_HEX16(0x7FFF, static_cast<uint16_t>(p914::kNaI16));
  TEST_ASSERT_EQUAL_HEX32(0x7FFFFFFF, static_cast<uint32_t>(p914::kNaI32));
}

// ---------------------------------------------------------------------------
// 0x100 engine fast
// ---------------------------------------------------------------------------
void test_engine_fast_round_trip() {
  p914::EngineFast in;
  in.rpm = 3000;
  in.tps_x10 = 455;
  in.map_kpa_x10 = 1013;
  in.rpm_state = SignalState::kOk;
  in.tps_state = SignalState::kStale;
  in.map_state = SignalState::kFault;
  in.seq = 200;

  CanFrame f;
  p914::packEngineFast(in, f);
  TEST_ASSERT_EQUAL_HEX32(0x100, f.id);
  TEST_ASSERT_EQUAL_UINT8(8, f.dlc);
  TEST_ASSERT_FALSE(f.extended);
  TEST_ASSERT_FALSE(f.rtr);
  // rpm 3000 = 0x0BB8, little-endian
  TEST_ASSERT_EQUAL_HEX8(0xB8, f.data[0]);
  TEST_ASSERT_EQUAL_HEX8(0x0B, f.data[1]);
  TEST_ASSERT_EQUAL_HEX8(200, f.data[7]);

  p914::EngineFast out;
  TEST_ASSERT_TRUE(p914::decodeEngineFast(f, out));
  TEST_ASSERT_EQUAL_UINT16(3000, out.rpm);
  TEST_ASSERT_EQUAL_UINT16(455, out.tps_x10);
  TEST_ASSERT_EQUAL_UINT16(1013, out.map_kpa_x10);
  TEST_ASSERT_EQUAL(SignalState::kOk, out.rpm_state);
  TEST_ASSERT_EQUAL(SignalState::kStale, out.tps_state);
  TEST_ASSERT_EQUAL(SignalState::kFault, out.map_state);
  TEST_ASSERT_EQUAL_UINT8(200, out.seq);
}

void test_engine_fast_defaults_are_not_fitted() {
  CanFrame f;
  p914::packEngineFast(p914::EngineFast{}, f);
  for (int i = 0; i < 6; ++i) TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[i]);
  // status: rpm, tps, map not fitted; unused 4th slot not fitted too
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[6]);
}

void test_decode_rejects_wrong_frames() {
  CanFrame f;
  p914::packEngineFast(p914::EngineFast{}, f);
  p914::EngineFast ef;
  p914::RpmDetail rd;

  TEST_ASSERT_FALSE(p914::decodeRpmDetail(f, rd));  // wrong ID

  CanFrame bad = f;
  bad.dlc = 7;
  TEST_ASSERT_FALSE(p914::decodeEngineFast(bad, ef));
  bad = f;
  bad.extended = true;
  TEST_ASSERT_FALSE(p914::decodeEngineFast(bad, ef));
  bad = f;
  bad.rtr = true;
  TEST_ASSERT_FALSE(p914::decodeEngineFast(bad, ef));
}

// ---------------------------------------------------------------------------
// 0x101 RPM detail
// ---------------------------------------------------------------------------
void test_rpm_detail_round_trip() {
  p914::RpmDetail in;
  in.rpm_raw = 3012;
  in.period_us_div10 = 1000;  // 10 ms
  in.bits = p914::rpm_bits::kGlitchSeen;
  in.glitches = 3;
  in.seq = 7;

  CanFrame f;
  p914::packRpmDetail(in, f);
  TEST_ASSERT_EQUAL_HEX32(0x101, f.id);
  TEST_ASSERT_EQUAL_HEX8(0x00, f.data[6]);  // reserved

  p914::RpmDetail out;
  TEST_ASSERT_TRUE(p914::decodeRpmDetail(f, out));
  TEST_ASSERT_EQUAL_UINT16(3012, out.rpm_raw);
  TEST_ASSERT_EQUAL_UINT16(1000, out.period_us_div10);
  TEST_ASSERT_EQUAL_HEX8(p914::rpm_bits::kGlitchSeen, out.bits);
  TEST_ASSERT_EQUAL_UINT8(3, out.glitches);
  TEST_ASSERT_EQUAL_UINT8(7, out.seq);
}

// ---------------------------------------------------------------------------
// 0x1F0 diagnostics / node health
// ---------------------------------------------------------------------------
void test_node_health_round_trip() {
  p914::NodeHealth in;
  in.fault_flags = p914::fault::kNotInitialized;
  in.free_heap_kib = 250;
  in.free_psram_kib = 8000;
  in.logger_state = p914::LoggerState::kNotFitted;

  CanFrame f;
  p914::packNodeHealth(in, f);
  TEST_ASSERT_EQUAL_HEX32(0x1F0, f.id);
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[0]);  // index
  TEST_ASSERT_EQUAL_HEX8(p914::fault::kNotInitialized, f.data[1]);
  TEST_ASSERT_EQUAL_HEX8(250, f.data[2]);
  TEST_ASSERT_EQUAL_HEX8(0, f.data[3]);
  TEST_ASSERT_EQUAL_HEX8(0x40, f.data[4]);  // 8000 = 0x1F40
  TEST_ASSERT_EQUAL_HEX8(0x1F, f.data[5]);
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[6]);  // logger not fitted
  TEST_ASSERT_EQUAL_HEX8(0x00, f.data[7]);  // reserved

  p914::NodeHealth out;
  TEST_ASSERT_TRUE(p914::decodeNodeHealth(f, out));
  TEST_ASSERT_EQUAL_HEX8(p914::fault::kNotInitialized, out.fault_flags);
  TEST_ASSERT_EQUAL_UINT16(250, out.free_heap_kib);
  TEST_ASSERT_EQUAL_UINT16(8000, out.free_psram_kib);
  TEST_ASSERT_EQUAL(p914::LoggerState::kNotFitted, out.logger_state);
}

void test_diag_other_index_is_not_node_health() {
  p914::Diag d;
  d.index = 3;
  d.fault_flags = p914::fault::kOpenCircuit;
  d.raw = 0x0123;
  d.detail = 0xDEADBEEFu;
  CanFrame f;
  p914::packDiag(d, f);

  p914::NodeHealth nh;
  TEST_ASSERT_FALSE(p914::decodeNodeHealth(f, nh));
  p914::Diag out;
  TEST_ASSERT_TRUE(p914::decodeDiag(f, out));
  TEST_ASSERT_EQUAL_UINT8(3, out.index);
  TEST_ASSERT_EQUAL_HEX16(0x0123, out.raw);
  TEST_ASSERT_EQUAL_HEX32(0xDEADBEEFu, out.detail);
}

void test_board_check_round_trip_and_layout() {
  p914::BoardCheck in;
  in.verdict = p914::BoardVerdict::kFail;
  in.fail_mask = p914::board_check::kPsramRw | p914::board_check::kCanLoopback;
  in.warn_mask = p914::board_check::kResetHistory;
  in.reset_streak = 2;
  in.bringup_version = 1;

  CanFrame f;
  p914::packBoardCheck(in, f);
  TEST_ASSERT_EQUAL_HEX32(0x1F0, f.id);
  TEST_ASSERT_EQUAL_UINT8(8, f.dlc);
  TEST_ASSERT_EQUAL_HEX8(0xFE, f.data[0]);
  TEST_ASSERT_EQUAL_HEX8(2, f.data[1]);
  TEST_ASSERT_EQUAL_HEX8(0x10, f.data[2]);  // fail_mask 0x0410, little-endian
  TEST_ASSERT_EQUAL_HEX8(0x04, f.data[3]);
  TEST_ASSERT_EQUAL_HEX8(0x00, f.data[4]);  // warn_mask 0x4000
  TEST_ASSERT_EQUAL_HEX8(0x40, f.data[5]);
  TEST_ASSERT_EQUAL_HEX8(2, f.data[6]);
  TEST_ASSERT_EQUAL_HEX8(1, f.data[7]);

  p914::BoardCheck out;
  TEST_ASSERT_TRUE(p914::decodeBoardCheck(f, out));
  TEST_ASSERT_EQUAL(p914::BoardVerdict::kFail, out.verdict);
  TEST_ASSERT_EQUAL_HEX16(in.fail_mask, out.fail_mask);
  TEST_ASSERT_EQUAL_HEX16(in.warn_mask, out.warn_mask);
  TEST_ASSERT_EQUAL_UINT8(2, out.reset_streak);
  TEST_ASSERT_EQUAL_UINT8(1, out.bringup_version);

  // Not node health, and node health is not a board check.
  p914::NodeHealth nh;
  TEST_ASSERT_FALSE(p914::decodeNodeHealth(f, nh));
  p914::packNodeHealth(nh, f);
  TEST_ASSERT_FALSE(p914::decodeBoardCheck(f, out));
}

void test_board_check_defaults_and_bits() {
  const p914::BoardCheck d;
  TEST_ASSERT_EQUAL(p914::BoardVerdict::kNotRun, d.verdict);
  TEST_ASSERT_EQUAL_HEX8(0xFF, static_cast<uint8_t>(d.verdict));
  TEST_ASSERT_EQUAL_HEX8(p914::kNaU8, d.reset_streak);
  TEST_ASSERT_EQUAL_HEX16(0x8000, p914::board_check::kBringUpRecord);
  TEST_ASSERT_EQUAL_UINT8(15, p914::kProtocolVersion);
}

// ---------------------------------------------------------------------------
// Heartbeat
// ---------------------------------------------------------------------------
void test_heartbeat_round_trip() {
  p914::Heartbeat in;
  in.uptime_s = 0x00012345;
  in.node_state = p914::NodeState::kDegraded;
  in.reset_reason = 3;
  in.node_specific = 42;

  CanFrame f;
  p914::packHeartbeat(p914::kNodeEngine, in, f);
  TEST_ASSERT_EQUAL_HEX32(0x701, f.id);
  TEST_ASSERT_EQUAL_HEX8(0x45, f.data[0]);
  TEST_ASSERT_EQUAL_HEX8(0x23, f.data[1]);
  TEST_ASSERT_EQUAL_HEX8(0x01, f.data[2]);
  TEST_ASSERT_EQUAL_HEX8(0x00, f.data[3]);
  TEST_ASSERT_EQUAL_UINT8(p914::kProtocolVersion, f.data[6]);

  uint8_t node = 0;
  p914::Heartbeat out;
  TEST_ASSERT_TRUE(p914::decodeHeartbeat(f, node, out));
  TEST_ASSERT_EQUAL_UINT8(p914::kNodeEngine, node);
  TEST_ASSERT_EQUAL_UINT32(0x00012345, out.uptime_s);
  TEST_ASSERT_EQUAL(p914::NodeState::kDegraded, out.node_state);
  TEST_ASSERT_EQUAL_UINT8(3, out.reset_reason);
  TEST_ASSERT_EQUAL_UINT8(p914::kProtocolVersion, out.protocol_version);
  TEST_ASSERT_EQUAL_UINT8(42, out.node_specific);
}

void test_heartbeat_decode_node_range() {
  CanFrame f;
  p914::packHeartbeat(p914::kNodeGps, p914::Heartbeat{}, f);
  uint8_t node = 0;
  p914::Heartbeat hb;
  TEST_ASSERT_TRUE(p914::decodeHeartbeat(f, node, hb));
  TEST_ASSERT_EQUAL_UINT8(p914::kNodeGps, node);

  f.id = 0x700;  // node 0 does not exist
  TEST_ASSERT_FALSE(p914::decodeHeartbeat(f, node, hb));
  f.id = 0x705;  // Node E, the knock node
  TEST_ASSERT_TRUE(p914::decodeHeartbeat(f, node, hb));
  TEST_ASSERT_EQUAL_UINT8(p914::kNodeKnock, node);
  f.id = 0x706;  // Node F, the GPS node
  TEST_ASSERT_TRUE(p914::decodeHeartbeat(f, node, hb));
  TEST_ASSERT_EQUAL_UINT8(p914::kNodeGps, node);
  f.id = 0x707;  // beyond the last node
  TEST_ASSERT_FALSE(p914::decodeHeartbeat(f, node, hb));
}

// ---------------------------------------------------------------------------
// 0x102 fluids, 0x103 temperatures, 0x104 slow
// ---------------------------------------------------------------------------
void test_fluids_round_trip() {
  p914::Fluids in;
  in.oil_psi_x10 = 452;
  in.fuel_psi_x10 = 27;
  in.afr_x100 = 1470;
  in.oil_state = SignalState::kOk;
  in.fuel_state = SignalState::kFault;
  in.afr_state = SignalState::kStale;
  in.seq = 9;

  CanFrame f;
  p914::packFluids(in, f);
  TEST_ASSERT_EQUAL_HEX32(0x102, f.id);
  TEST_ASSERT_EQUAL_UINT8(8, f.dlc);
  TEST_ASSERT_EQUAL_HEX8(0xC4, f.data[0]);  // 452 = 0x01C4
  TEST_ASSERT_EQUAL_HEX8(0x01, f.data[1]);
  TEST_ASSERT_EQUAL_HEX8(0xD8, f.data[6]);  // ok | fault << 2 | stale << 4 | n/f << 6

  p914::Fluids out;
  TEST_ASSERT_TRUE(p914::decodeFluids(f, out));
  TEST_ASSERT_EQUAL_UINT16(452, out.oil_psi_x10);
  TEST_ASSERT_EQUAL_UINT16(27, out.fuel_psi_x10);
  TEST_ASSERT_EQUAL_UINT16(1470, out.afr_x100);
  TEST_ASSERT_EQUAL(SignalState::kOk, out.oil_state);
  TEST_ASSERT_EQUAL(SignalState::kFault, out.fuel_state);
  TEST_ASSERT_EQUAL(SignalState::kStale, out.afr_state);
  TEST_ASSERT_EQUAL_UINT8(9, out.seq);
}

void test_temps_round_trip_negative() {
  p914::Temps in;
  in.cht1_c = 180;
  in.cht2_c = -12;
  in.egt1_c = 750;
  in.cht1_state = SignalState::kOk;
  in.cht2_state = SignalState::kOk;
  in.egt1_state = SignalState::kOk;
  in.seq = 255;

  CanFrame f;
  p914::packTemps(in, f);
  TEST_ASSERT_EQUAL_HEX32(0x103, f.id);
  TEST_ASSERT_EQUAL_HEX8(0xF4, f.data[2]);  // -12 = 0xFFF4
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[3]);
  TEST_ASSERT_EQUAL_HEX8(0xC0, f.data[6]);  // three OK, 4th slot n/f

  p914::Temps out;
  TEST_ASSERT_TRUE(p914::decodeTemps(f, out));
  TEST_ASSERT_EQUAL_INT16(180, out.cht1_c);
  TEST_ASSERT_EQUAL_INT16(-12, out.cht2_c);
  TEST_ASSERT_EQUAL_INT16(750, out.egt1_c);
  TEST_ASSERT_EQUAL_UINT8(255, out.seq);
}

void test_temps2_round_trip_and_layout() {
  p914::Temps2 in;
  in.egt2_c = 812;
  in.trans_temp_c_x10 = -45;  // -4.5 C
  in.egt2_state = SignalState::kOk;
  in.trans_temp_state = SignalState::kFault;
  in.seq = 77;

  CanFrame f;
  p914::packTemps2(in, f);
  TEST_ASSERT_EQUAL_HEX32(0x105, f.id);
  TEST_ASSERT_EQUAL_UINT8(8, f.dlc);
  TEST_ASSERT_EQUAL_HEX8(0x2C, f.data[0]);  // 812 = 0x032C
  TEST_ASSERT_EQUAL_HEX8(0x03, f.data[1]);
  TEST_ASSERT_EQUAL_HEX8(0xD3, f.data[2]);  // -45 = 0xFFD3
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[3]);
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[4]);  // reserved, 0xFFFF
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[5]);
  TEST_ASSERT_EQUAL_HEX8(0xF8, f.data[6]);  // egt2 OK (0), trans fault (2), 3rd and 4th n/f (3)
  TEST_ASSERT_EQUAL_UINT8(77, f.data[7]);

  p914::Temps2 out;
  TEST_ASSERT_TRUE(p914::decodeTemps2(f, out));
  TEST_ASSERT_EQUAL_INT16(812, out.egt2_c);
  TEST_ASSERT_EQUAL_INT16(-45, out.trans_temp_c_x10);
  TEST_ASSERT_EQUAL(SignalState::kOk, out.egt2_state);
  TEST_ASSERT_EQUAL(SignalState::kFault, out.trans_temp_state);
  TEST_ASSERT_EQUAL_UINT8(77, out.seq);
}

void test_temps2_defaults_and_rejects_other_frames() {
  CanFrame f;
  p914::packTemps2(p914::Temps2{}, f);
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[0]);  // 0x7FFF little-endian
  TEST_ASSERT_EQUAL_HEX8(0x7F, f.data[1]);
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[2]);
  TEST_ASSERT_EQUAL_HEX8(0x7F, f.data[3]);
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[6]);  // both not fitted

  p914::Temps2 t2;
  p914::Temps t;
  p914::packTemps(p914::Temps{}, f);
  TEST_ASSERT_FALSE(p914::decodeTemps2(f, t2));  // 0x103 is not 0x105
  p914::packTemps2(p914::Temps2{}, f);
  TEST_ASSERT_FALSE(p914::decodeTemps(f, t));
  f.dlc = 7;
  TEST_ASSERT_FALSE(p914::decodeTemps2(f, t2));
}

void test_new_sensor_channels() {
  namespace sc = p914::sensor_channel;
  TEST_ASSERT_EQUAL_UINT8(13, sc::kTransTemp);
  TEST_ASSERT_EQUAL_UINT8(14, sc::kEgt2);
  TEST_ASSERT_EQUAL_UINT8(15, sc::kCount);
  TEST_ASSERT_EQUAL_HEX16(0x2000, sc::mask(sc::kTransTemp));
  TEST_ASSERT_EQUAL_HEX16(0x4000, sc::mask(sc::kEgt2));
  TEST_ASSERT_EQUAL_HEX16(0x7FFF, p914::kAllSensorChannels);
  TEST_ASSERT_TRUE(p914::isThermoDiagIndex(sc::kEgt2));
  TEST_ASSERT_FALSE(p914::isThermoDiagIndex(sc::kTransTemp));  // a resistive channel
}

void test_slow_round_trip() {
  p914::Slow in;
  in.batt_mv = 13800;
  in.fuel_lvl_x10 = 655;
  in.oil_temp_c_x10 = -45;
  in.batt_state = SignalState::kOk;
  in.fuel_state = SignalState::kNotFitted;
  in.oil_temp_state = SignalState::kOk;
  in.seq = 3;

  CanFrame f;
  p914::packSlow(in, f);
  TEST_ASSERT_EQUAL_HEX32(0x104, f.id);

  p914::Slow out;
  TEST_ASSERT_TRUE(p914::decodeSlow(f, out));
  TEST_ASSERT_EQUAL_UINT16(13800, out.batt_mv);
  TEST_ASSERT_EQUAL_UINT16(655, out.fuel_lvl_x10);
  TEST_ASSERT_EQUAL_INT16(-45, out.oil_temp_c_x10);
  TEST_ASSERT_EQUAL(SignalState::kOk, out.batt_state);
  TEST_ASSERT_EQUAL(SignalState::kNotFitted, out.fuel_state);
  TEST_ASSERT_EQUAL(SignalState::kOk, out.oil_temp_state);
}

void test_engine_frames_defaults_are_not_available() {
  CanFrame f;
  p914::packFluids(p914::Fluids{}, f);
  for (int i = 0; i < 7; ++i) TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[i]);
  p914::packTemps(p914::Temps{}, f);
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[0]);  // 0x7FFF little-endian
  TEST_ASSERT_EQUAL_HEX8(0x7F, f.data[1]);
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[6]);
  p914::packSlow(p914::Slow{}, f);
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[0]);
  TEST_ASSERT_EQUAL_HEX8(0x7F, f.data[5]);
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[6]);
}

void test_engine_frames_reject_other_ids() {
  CanFrame f;
  p914::packFluids(p914::Fluids{}, f);
  p914::Temps t;
  p914::Slow s;
  TEST_ASSERT_FALSE(p914::decodeTemps(f, t));
  TEST_ASSERT_FALSE(p914::decodeSlow(f, s));
  f.dlc = 6;
  p914::Fluids fl;
  TEST_ASSERT_FALSE(p914::decodeFluids(f, fl));
}

// ---------------------------------------------------------------------------
// 0x301 GPS status (Node F) and 0x310 security status (Node C)
// ---------------------------------------------------------------------------
void test_gps_status_round_trip() {
  p914::GpsStatus in;
  in.speed_kph_x10 = 885;
  in.heading_x10 = 2700;
  in.sats = 9;
  in.fix_type = 3;
  in.seq = 17;

  CanFrame f;
  p914::packGpsStatus(in, f);
  TEST_ASSERT_EQUAL_HEX32(0x301, f.id);
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[6]);  // reserved

  p914::GpsStatus out;
  TEST_ASSERT_TRUE(p914::decodeGpsStatus(f, out));
  TEST_ASSERT_EQUAL_UINT16(885, out.speed_kph_x10);
  TEST_ASSERT_EQUAL_UINT16(2700, out.heading_x10);
  TEST_ASSERT_EQUAL_UINT8(9, out.sats);
  TEST_ASSERT_EQUAL_UINT8(3, out.fix_type);
  TEST_ASSERT_EQUAL_UINT8(17, out.seq);
}

void test_security_round_trip() {
  p914::SecurityFrame in;
  in.immobilizer_state = p914::immobilizerState(p914::ImmobilizerMode::kArmed, true);
  in.seq = 23;
  CanFrame f;
  p914::packSecurity(in, f);
  TEST_ASSERT_EQUAL_HEX32(0x310, f.id);
  TEST_ASSERT_EQUAL_HEX8(0x81, f.data[0]);
  for (int i = 1; i < 7; ++i) TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[i]);

  p914::SecurityFrame out;
  TEST_ASSERT_TRUE(p914::decodeSecurity(f, out));
  TEST_ASSERT_EQUAL(p914::ImmobilizerMode::kArmed, p914::immobilizerMode(out.immobilizer_state));
  TEST_ASSERT_TRUE(p914::immobilizerLinkUp(out.immobilizer_state));
  TEST_ASSERT_EQUAL_UINT8(23, out.seq);

  p914::GpsStatus gps;
  TEST_ASSERT_FALSE(p914::decodeGpsStatus(f, gps));
}

void test_immobilizer_state_not_available() {
  TEST_ASSERT_EQUAL(p914::ImmobilizerMode::kUnknown, p914::immobilizerMode(0xFF));
  TEST_ASSERT_FALSE(p914::immobilizerLinkUp(0xFF));
  TEST_ASSERT_EQUAL(p914::ImmobilizerMode::kDisarmed, p914::immobilizerMode(0x00));
  TEST_ASSERT_EQUAL(p914::ImmobilizerMode::kImmobilized,
                    p914::immobilizerMode(p914::immobilizerState(
                        p914::ImmobilizerMode::kImmobilized, false)));
  CanFrame f;
  p914::packGpsStatus(p914::GpsStatus{}, f);
  for (int i = 0; i < 7; ++i) TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[i]);
}

// ---------------------------------------------------------------------------
// 0x050 time sync and 0x300 GPS position
// ---------------------------------------------------------------------------
void test_time_sync_round_trip() {
  p914::TimeSync in;
  in.unix_s = 1797336000u;
  in.ms = 250;
  in.time_source = p914::time_source::kGps;
  in.seq = 3;
  CanFrame f;
  p914::packTimeSync(in, f);
  TEST_ASSERT_EQUAL_HEX32(0x050, f.id);
  TEST_ASSERT_EQUAL_HEX8(0xC0, f.data[0]);  // 0x6B212BC0 little-endian
  TEST_ASSERT_EQUAL_HEX8(0x6B, f.data[3]);
  p914::TimeSync out;
  TEST_ASSERT_TRUE(p914::decodeTimeSync(f, out));
  TEST_ASSERT_EQUAL_UINT32(1797336000u, out.unix_s);
  TEST_ASSERT_EQUAL_UINT16(250, out.ms);
  TEST_ASSERT_EQUAL_UINT8(1, out.time_source);
  TEST_ASSERT_EQUAL_UINT8(3, out.seq);

  p914::packTimeSync(p914::TimeSync{}, f);  // no time yet
  for (int i = 0; i < 6; ++i) TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[i]);
  TEST_ASSERT_EQUAL_HEX8(0, f.data[6]);
}

void test_gps_pos_round_trip() {
  p914::GpsPos in;
  in.lat_e7 = 489000000;
  in.lon_e7 = -1225000000;
  CanFrame f;
  p914::packGpsPos(in, f);
  TEST_ASSERT_EQUAL_HEX32(0x300, f.id);
  p914::GpsPos out;
  TEST_ASSERT_TRUE(p914::decodeGpsPos(f, out));
  TEST_ASSERT_EQUAL_INT32(489000000, out.lat_e7);
  TEST_ASSERT_EQUAL_INT32(-1225000000, out.lon_e7);
  p914::packGpsPos(p914::GpsPos{}, f);
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[0]);
  TEST_ASSERT_EQUAL_HEX8(0x7F, f.data[3]);
  p914::TimeSync wrong_id;
  TEST_ASSERT_FALSE(p914::decodeTimeSync(f, wrong_id));
}

// ---------------------------------------------------------------------------
// IDs
// ---------------------------------------------------------------------------
void test_ids_match_can_map() {
  TEST_ASSERT_EQUAL_HEX16(0x050, p914::kIdTimeSync);
  TEST_ASSERT_EQUAL_HEX16(0x100, p914::kIdEngineFast);
  TEST_ASSERT_EQUAL_HEX16(0x101, p914::kIdRpmDetail);
  TEST_ASSERT_EQUAL_HEX16(0x102, p914::kIdFluids);
  TEST_ASSERT_EQUAL_HEX16(0x103, p914::kIdTemps);
  TEST_ASSERT_EQUAL_HEX16(0x104, p914::kIdSlow);
  TEST_ASSERT_EQUAL_HEX16(0x105, p914::kIdTemps2);
  TEST_ASSERT_EQUAL_HEX16(0x106, p914::kIdAir);
  TEST_ASSERT_EQUAL_HEX16(0x400, p914::kIdShiftLight);
  TEST_ASSERT_EQUAL_HEX16(0x401, p914::kIdAccel);
  TEST_ASSERT_EQUAL_HEX16(0x402, p914::kIdGyro);
  TEST_ASSERT_EQUAL_HEX16(0x107, p914::kIdFuel);
  TEST_ASSERT_EQUAL_HEX16(0x108, p914::kIdSupply);
  TEST_ASSERT_EQUAL_HEX16(0x110, p914::kIdKnock);
  TEST_ASSERT_EQUAL_HEX16(0x111, p914::kIdKnockDetail);
  TEST_ASSERT_EQUAL_HEX16(0x705, p914::heartbeatId(p914::kNodeKnock));
  TEST_ASSERT_EQUAL_HEX16(0x685, p914::replyId(p914::kNodeKnock));
  TEST_ASSERT_EQUAL_HEX16(0x1F0, p914::kIdNodeADiag);
  TEST_ASSERT_EQUAL_HEX16(0x300, p914::kIdGpsPos);
  TEST_ASSERT_EQUAL_HEX16(0x301, p914::kIdGpsStatus);
  TEST_ASSERT_EQUAL_HEX16(0x310, p914::kIdSecurity);
  TEST_ASSERT_EQUAL_HEX16(0x703, p914::heartbeatId(p914::kNodeSecurity));
  TEST_ASSERT_EQUAL_HEX16(0x706, p914::heartbeatId(p914::kNodeGps));
  TEST_ASSERT_EQUAL_HEX16(0x602, p914::cmdId(p914::kNodeDash));
  TEST_ASSERT_EQUAL_HEX16(0x681, p914::replyId(p914::kNodeEngine));
  TEST_ASSERT_EQUAL_HEX16(0x701, p914::heartbeatId(p914::kNodeEngine));
  TEST_ASSERT_TRUE(p914::allIdsUnique());
  TEST_ASSERT_TRUE(p914::allIdsStandard());
}

// ---------------------------------------------------------------------------
// 0x110 knock, 0x111 knock detail (Node E)
// ---------------------------------------------------------------------------
void test_knock_round_trip_and_layout() {
  p914::Knock in;
  in.ratio1_x10 = 23;
  in.ratio2_x10 = p914::kNaU8;
  in.events1 = 250;
  in.events2 = 7;
  in.level = p914::KnockLevel::kHeavy;
  in.threshold_x10 = 20;
  in.bank1_state = SignalState::kOk;
  in.bank2_state = SignalState::kFault;
  in.seq = 77;

  CanFrame f;
  p914::packKnock(in, f);
  TEST_ASSERT_EQUAL_HEX32(0x110, f.id);
  TEST_ASSERT_EQUAL_UINT8(8, f.dlc);
  const uint8_t expected[8] = {23, 0xFF, 250, 7, 2, 20, 0xF8, 77};  // unused slots 3
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, f.data, 8);

  p914::Knock out;
  TEST_ASSERT_TRUE(p914::decodeKnock(f, out));
  TEST_ASSERT_EQUAL_UINT8(23, out.ratio1_x10);
  TEST_ASSERT_EQUAL_HEX8(0xFF, out.ratio2_x10);
  TEST_ASSERT_EQUAL_UINT8(250, out.events1);
  TEST_ASSERT_EQUAL_UINT8(7, out.events2);
  TEST_ASSERT_EQUAL(p914::KnockLevel::kHeavy, out.level);
  TEST_ASSERT_EQUAL_UINT8(20, out.threshold_x10);
  TEST_ASSERT_EQUAL(SignalState::kOk, out.bank1_state);
  TEST_ASSERT_EQUAL(SignalState::kFault, out.bank2_state);
  TEST_ASSERT_EQUAL_UINT8(77, out.seq);

  // An unknown level byte decodes as not available.
  f.data[4] = 9;
  TEST_ASSERT_TRUE(p914::decodeKnock(f, out));
  TEST_ASSERT_EQUAL(p914::KnockLevel::kUnknown, out.level);
}

void test_knock_defaults_not_available() {
  const p914::Knock d;
  CanFrame f;
  p914::packKnock(d, f);
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[0]);
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[1]);
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[4]);
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[6]);  // both banks not fitted
}

void test_knock_detail_round_trip() {
  p914::KnockDetail in;
  in.background1 = 120;
  in.background2 = p914::kNaU16;
  in.rpm = 3000;
  in.diag_bits = p914::knock_diag::kBank2NoSignal | p914::knock_diag::kLearning;
  in.seq = 3;
  CanFrame f;
  p914::packKnockDetail(in, f);
  TEST_ASSERT_EQUAL_HEX32(0x111, f.id);
  const uint8_t expected[8] = {120, 0, 0xFF, 0xFF, 0xB8, 0x0B, 0x24, 3};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, f.data, 8);
  p914::KnockDetail out;
  TEST_ASSERT_TRUE(p914::decodeKnockDetail(f, out));
  TEST_ASSERT_EQUAL_UINT16(120, out.background1);
  TEST_ASSERT_EQUAL_HEX16(0xFFFF, out.background2);
  TEST_ASSERT_EQUAL_UINT16(3000, out.rpm);
  TEST_ASSERT_EQUAL_HEX8(0x24, out.diag_bits);
  p914::Knock k;
  TEST_ASSERT_FALSE(p914::decodeKnock(f, k));  // other ID
}

// ---------------------------------------------------------------------------
// 0x1F0 index 0xFD sensor setup
// ---------------------------------------------------------------------------
void test_sensor_setup_round_trip_and_layout() {
  namespace sc = p914::sensor_channel;
  p914::SensorSetup in;
  in.installed_mask = static_cast<uint16_t>(sc::mask(sc::kRpm) | sc::mask(sc::kOilPressure) |
                                            sc::mask(sc::kBattery));
  in.fault_mask = sc::mask(sc::kOilPressure);
  in.stale_mask = sc::mask(sc::kBattery);
  CanFrame f;
  p914::packSensorSetup(in, f);
  TEST_ASSERT_EQUAL_HEX16(0x1F0, f.id);
  TEST_ASSERT_EQUAL_UINT8(8, f.dlc);
  TEST_ASSERT_EQUAL_HEX8(0xFD, f.data[0]);
  TEST_ASSERT_EQUAL_HEX8(0x00, f.data[1]);
  TEST_ASSERT_EQUAL_HEX8(0x09, f.data[2]);  // bits 0 and 3
  TEST_ASSERT_EQUAL_HEX8(0x02, f.data[3]);  // bit 9
  TEST_ASSERT_EQUAL_HEX8(0x08, f.data[4]);
  TEST_ASSERT_EQUAL_HEX8(0x00, f.data[5]);
  TEST_ASSERT_EQUAL_HEX8(0x00, f.data[6]);
  TEST_ASSERT_EQUAL_HEX8(0x02, f.data[7]);

  p914::SensorSetup out;
  TEST_ASSERT_TRUE(p914::decodeSensorSetup(f, out));
  TEST_ASSERT_EQUAL_HEX16(in.installed_mask, out.installed_mask);
  TEST_ASSERT_EQUAL_HEX16(in.fault_mask, out.fault_mask);
  TEST_ASSERT_EQUAL_HEX16(in.stale_mask, out.stale_mask);

  // Not node health or board check, and those are not sensor setup.
  p914::NodeHealth nh;
  p914::BoardCheck bc;
  TEST_ASSERT_FALSE(p914::decodeNodeHealth(f, nh));
  TEST_ASSERT_FALSE(p914::decodeBoardCheck(f, bc));
  p914::packNodeHealth(p914::NodeHealth{}, f);
  TEST_ASSERT_FALSE(p914::decodeSensorSetup(f, out));
}

void test_thermo_diag_round_trip_and_layout() {
  namespace sc = p914::sensor_channel;
  p914::ThermoDiag in;
  in.channel = sc::kEgt1;
  in.fault_flags = p914::fault::kShortCircuit;
  in.cold_junction_c_x10 = -125;  // -12.5 C
  in.chip_faults = p914::thermo_fault::kShortGnd;
  in.bad_reads = 0x1234;
  CanFrame f;
  p914::packThermoDiag(in, f);
  TEST_ASSERT_EQUAL_HEX16(0x1F0, f.id);
  TEST_ASSERT_EQUAL_UINT8(8, f.dlc);
  TEST_ASSERT_EQUAL_HEX8(0x08, f.data[0]);
  TEST_ASSERT_EQUAL_HEX8(0x08, f.data[1]);  // short circuit bit
  TEST_ASSERT_EQUAL_HEX8(0x83, f.data[2]);  // -125 = 0xFF83, little-endian
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[3]);
  TEST_ASSERT_EQUAL_HEX8(0x02, f.data[4]);
  TEST_ASSERT_EQUAL_HEX8(0x00, f.data[5]);
  TEST_ASSERT_EQUAL_HEX8(0x34, f.data[6]);
  TEST_ASSERT_EQUAL_HEX8(0x12, f.data[7]);

  p914::ThermoDiag out;
  TEST_ASSERT_TRUE(p914::decodeThermoDiag(f, out));
  TEST_ASSERT_EQUAL_UINT8(sc::kEgt1, out.channel);
  TEST_ASSERT_EQUAL_HEX8(in.fault_flags, out.fault_flags);
  TEST_ASSERT_EQUAL_INT16(-125, out.cold_junction_c_x10);
  TEST_ASSERT_EQUAL_HEX8(in.chip_faults, out.chip_faults);
  TEST_ASSERT_EQUAL_UINT16(0x1234, out.bad_reads);

  // Other records are not thermocouple records, and vice versa.
  p914::SensorSetup ss;
  TEST_ASSERT_FALSE(p914::decodeSensorSetup(f, ss));
  p914::packSensorSetup(ss, f);
  TEST_ASSERT_FALSE(p914::decodeThermoDiag(f, out));
  p914::packNodeHealth(p914::NodeHealth{}, f);
  TEST_ASSERT_FALSE(p914::decodeThermoDiag(f, out));
  TEST_ASSERT_TRUE(p914::isThermoDiagIndex(sc::kCht1));
  TEST_ASSERT_TRUE(p914::isThermoDiagIndex(sc::kCht2));
  TEST_ASSERT_FALSE(p914::isThermoDiagIndex(sc::kOilPressure));
}

void test_thermo_diag_defaults_not_available() {
  const p914::ThermoDiag d;
  TEST_ASSERT_EQUAL_INT16(p914::kNaI16, d.cold_junction_c_x10);
  CanFrame f;
  p914::packThermoDiag(d, f);
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[2]);
  TEST_ASSERT_EQUAL_HEX8(0x7F, f.data[3]);
}

// Every channel that can arrive in a thermocouple record has its own name, and
// any other number gets "?" (Node A's console looks the name up by channel).
void test_thermo_channel_names() {
  namespace sc = p914::sensor_channel;
  TEST_ASSERT_EQUAL_STRING("CHT1", p914::thermoChannelName(sc::kCht1));
  TEST_ASSERT_EQUAL_STRING("CHT2", p914::thermoChannelName(sc::kCht2));
  TEST_ASSERT_EQUAL_STRING("EGT1", p914::thermoChannelName(sc::kEgt1));
  TEST_ASSERT_EQUAL_STRING("EGT2", p914::thermoChannelName(sc::kEgt2));
  for (unsigned i = 0; i <= 0xFFu; ++i) {
    const uint8_t channel = static_cast<uint8_t>(i);
    const bool named = strcmp(p914::thermoChannelName(channel), "?") != 0;
    TEST_ASSERT_EQUAL(p914::isThermoDiagIndex(channel), named);
  }
}

void test_sensor_channel_masks() {
  namespace sc = p914::sensor_channel;
  TEST_ASSERT_EQUAL_HEX16(0x0001, sc::mask(sc::kRpm));
  TEST_ASSERT_EQUAL_HEX16(0x0200, sc::mask(sc::kBattery));
  TEST_ASSERT_EQUAL_HEX16(0x1000, sc::mask(sc::kSensorSupply));
  TEST_ASSERT_EQUAL_HEX16(0x0000, sc::mask(sc::kCount));  // out of range = no bit
}

// ---------------------------------------------------------------------------
// Commands and replies (0x600 / 0x680 + node), set installed (command 1)
// ---------------------------------------------------------------------------
void test_set_installed_command_layout() {
  p914::SetInstalled req;
  req.change_mask = 0x0408;  // oil pressure, oil temperature
  req.installed_bits = 0x0008;
  req.token = 0x42;
  CanFrame f;
  p914::packCommand(p914::makeSetInstalled(p914::kNodeDash, req), f);
  TEST_ASSERT_EQUAL_HEX32(0x602, f.id);
  TEST_ASSERT_EQUAL_UINT8(8, f.dlc);
  TEST_ASSERT_FALSE(f.extended);
  const uint8_t expected[8] = {0x01, 0x01, 0x08, 0x04, 0x08, 0x00, 0x42, 0x00};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, f.data, 8);

  p914::Command c;
  TEST_ASSERT_TRUE(p914::decodeCommand(f, c));
  TEST_ASSERT_EQUAL_UINT8(p914::kNodeDash, c.sender);
  TEST_ASSERT_EQUAL_UINT8(p914::kNodeEngine, c.target);
  TEST_ASSERT_EQUAL_UINT8(p914::cmd::kSetInstalled, c.cmd_id);
  p914::SetInstalled out;
  TEST_ASSERT_TRUE(p914::decodeSetInstalled(c, out));
  TEST_ASSERT_EQUAL_HEX16(0x0408, out.change_mask);
  TEST_ASSERT_EQUAL_HEX16(0x0008, out.installed_bits);
  TEST_ASSERT_EQUAL_HEX8(0x42, out.token);
}

void test_set_installed_decode_only_for_node_a_and_command_1() {
  p914::Command c = p914::makeSetInstalled(p914::kNodeDash, p914::SetInstalled{});
  p914::SetInstalled out;
  c.target = p914::kNodeKnock;
  TEST_ASSERT_FALSE(p914::decodeSetInstalled(c, out));
  c.target = p914::kNodeEngine;
  c.cmd_id = 2;
  TEST_ASSERT_FALSE(p914::decodeSetInstalled(c, out));
}

void test_set_installed_reply_layout() {
  p914::SetInstalledReply r;
  r.result = p914::CmdResult::kEngineRunning;
  r.installed_mask = 0x0009;
  r.token = 0x42;
  CanFrame f;
  p914::packReply(p914::makeSetInstalledReply(p914::kNodeDash, r), f);
  TEST_ASSERT_EQUAL_HEX32(0x681, f.id);
  const uint8_t expected[8] = {0x02, 0x01, 0x04, 0x09, 0x00, 0x42, 0x00, 0x00};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, f.data, 8);

  p914::Reply reply;
  TEST_ASSERT_TRUE(p914::decodeReply(f, reply));
  TEST_ASSERT_EQUAL_UINT8(p914::kNodeEngine, reply.sender);
  TEST_ASSERT_EQUAL_UINT8(p914::kNodeDash, reply.to_node);
  p914::SetInstalledReply out;
  TEST_ASSERT_TRUE(p914::decodeSetInstalledReply(reply, out));
  TEST_ASSERT_EQUAL(p914::CmdResult::kEngineRunning, out.result);
  TEST_ASSERT_EQUAL_HEX16(0x0009, out.installed_mask);
  TEST_ASSERT_EQUAL_HEX8(0x42, out.token);
}

void test_self_test_echo_is_not_a_set_installed_reply() {
  // Node A's boot echo: 0x681, to itself, command 0.
  CanFrame f;
  f.id = p914::replyId(p914::kNodeEngine);
  f.dlc = 8;
  f.data[0] = p914::kNodeEngine;
  f.data[1] = p914::cmd::kSelfTestEcho;
  p914::Reply reply;
  TEST_ASSERT_TRUE(p914::decodeReply(f, reply));
  p914::SetInstalledReply out;
  TEST_ASSERT_FALSE(p914::decodeSetInstalledReply(reply, out));
}

void test_command_decode_rejects_other_frames() {
  CanFrame f;
  p914::packCommand(p914::makeSetInstalled(p914::kNodeDash, p914::SetInstalled{}), f);
  p914::Command c;
  p914::Reply r;
  TEST_ASSERT_FALSE(p914::decodeReply(f, r));  // a command is not a reply

  CanFrame bad = f;
  bad.id = 0x600;  // no node 0
  TEST_ASSERT_FALSE(p914::decodeCommand(bad, c));
  bad.id = p914::cmdId(p914::kNodeMax + 1);
  TEST_ASSERT_FALSE(p914::decodeCommand(bad, c));
  bad = f;
  bad.dlc = 7;
  TEST_ASSERT_FALSE(p914::decodeCommand(bad, c));
  bad = f;
  bad.extended = true;
  TEST_ASSERT_FALSE(p914::decodeCommand(bad, c));
  bad = f;
  bad.rtr = true;
  TEST_ASSERT_FALSE(p914::decodeCommand(bad, c));
  bad = f;
  bad.id = p914::heartbeatId(p914::kNodeDash);
  TEST_ASSERT_FALSE(p914::decodeCommand(bad, c));
}

void test_check_set_installed_rules() {
  using p914::CmdResult;
  p914::SetInstalled ok;
  ok.change_mask = p914::sensor_channel::mask(p914::sensor_channel::kOilPressure);
  ok.installed_bits = ok.change_mask;
  TEST_ASSERT_EQUAL(CmdResult::kOk, p914::checkSetInstalled(p914::kNodeDash, ok, false));
  // Only the dash may switch sensors.
  TEST_ASSERT_EQUAL(CmdResult::kNotAllowed, p914::checkSetInstalled(p914::kNodeGps, ok, false));
  TEST_ASSERT_EQUAL(CmdResult::kNotAllowed, p914::checkSetInstalled(p914::kNodeKnock, ok, false));
  // Not while the engine turns.
  TEST_ASSERT_EQUAL(CmdResult::kEngineRunning, p914::checkSetInstalled(p914::kNodeDash, ok, true));
  // Switching off is refused while running too.
  p914::SetInstalled off = ok;
  off.installed_bits = 0;
  TEST_ASSERT_EQUAL(CmdResult::kEngineRunning,
                    p914::checkSetInstalled(p914::kNodeDash, off, true));
  TEST_ASSERT_EQUAL(CmdResult::kOk, p914::checkSetInstalled(p914::kNodeDash, off, false));

  p914::SetInstalled bad;
  bad.change_mask = 0;  // names no channel
  TEST_ASSERT_EQUAL(CmdResult::kBadParam, p914::checkSetInstalled(p914::kNodeDash, bad, false));
  bad.change_mask = 1u << p914::sensor_channel::kCount;  // no such channel
  bad.installed_bits = 0;
  TEST_ASSERT_EQUAL(CmdResult::kBadParam, p914::checkSetInstalled(p914::kNodeDash, bad, false));
  bad.change_mask = 0x0001;
  bad.installed_bits = 0x0003;  // sets a bit outside change_mask
  TEST_ASSERT_EQUAL(CmdResult::kBadParam, p914::checkSetInstalled(p914::kNodeDash, bad, false));
  bad.change_mask = p914::kAllSensorChannels;
  bad.installed_bits = p914::kAllSensorChannels;
  TEST_ASSERT_EQUAL(CmdResult::kOk, p914::checkSetInstalled(p914::kNodeDash, bad, false));
}

void test_apply_set_installed() {
  p914::SetInstalled req;
  req.change_mask = 0x0018;     // oil and fuel pressure
  req.installed_bits = 0x0008;  // oil on, fuel off
  TEST_ASSERT_EQUAL_HEX16(0x0009, p914::applySetInstalled(0x0011, req));  // RPM kept
  TEST_ASSERT_EQUAL_HEX16(0x0009, p914::applySetInstalled(0x0009, req));  // repeat: no change
  req.change_mask = p914::kAllSensorChannels;
  req.installed_bits = 0;
  TEST_ASSERT_EQUAL_HEX16(0x0000, p914::applySetInstalled(0x1FFF, req));
}

void test_cmd_result_names() {
  TEST_ASSERT_EQUAL_STRING("ok", p914::cmdResultName(p914::CmdResult::kOk));
  TEST_ASSERT_EQUAL_STRING("engine running",
                           p914::cmdResultName(p914::CmdResult::kEngineRunning));
  TEST_ASSERT_EQUAL_STRING("?", p914::cmdResultName(static_cast<p914::CmdResult>(99)));
}

// ---------------------------------------------------------------------------
// 0x106 air, 0x107 fuel, command 2 set fuel
// ---------------------------------------------------------------------------
void test_shift_light_round_trip_and_layout() {
  p914::ShiftLightState in;
  in.enabled = false;
  in.alert_override = true;
  in.alert_red = true;
  in.brightness_pct = 40;
  in.seq = 7;
  p914::CanFrame f;
  p914::packShiftLight(in, f);
  TEST_ASSERT_EQUAL_HEX16(0x400, f.id);
  TEST_ASSERT_EQUAL_UINT8(8, f.dlc);
  const uint8_t expected[8] = {0x06, 40, 0, 0, 0, 0, 0, 7};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, f.data, 8);

  p914::ShiftLightState out;
  TEST_ASSERT_TRUE(p914::decodeShiftLight(f, out));
  TEST_ASSERT_FALSE(out.enabled);
  TEST_ASSERT_TRUE(out.alert_override);
  TEST_ASSERT_TRUE(out.alert_red);
  TEST_ASSERT_EQUAL_UINT8(40, out.brightness_pct);
  TEST_ASSERT_EQUAL_UINT8(7, out.seq);

  f.id = p914::kIdAir;
  TEST_ASSERT_FALSE(p914::decodeShiftLight(f, out));
}

void test_motion_round_trip_and_layout() {
  p914::MotionAxes in;
  in.x = -1000;  // 0xFC18
  in.y = 250;    // 0x00FA
  in.z = 8000;   // 0x1F40
  in.state = SignalState::kOk;
  in.seq = 77;
  const uint8_t expected[8] = {0x18, 0xFC, 0xFA, 0x00, 0x40, 0x1F, 0xFC, 77};
  CanFrame f;
  p914::MotionAxes out;

  p914::packAccel(in, f);
  TEST_ASSERT_EQUAL_HEX32(0x401, f.id);
  TEST_ASSERT_EQUAL_UINT8(8, f.dlc);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, f.data, 8);
  TEST_ASSERT_FALSE(p914::decodeGyro(f, out));
  TEST_ASSERT_TRUE(p914::decodeAccel(f, out));
  TEST_ASSERT_EQUAL_INT16(-1000, out.x);
  TEST_ASSERT_EQUAL_INT16(250, out.y);
  TEST_ASSERT_EQUAL_INT16(8000, out.z);
  TEST_ASSERT_EQUAL(SignalState::kOk, out.state);
  TEST_ASSERT_EQUAL_UINT8(77, out.seq);

  p914::packGyro(in, f);
  TEST_ASSERT_EQUAL_HEX32(0x402, f.id);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, f.data, 8);
  TEST_ASSERT_FALSE(p914::decodeAccel(f, out));
  TEST_ASSERT_TRUE(p914::decodeGyro(f, out));
}

void test_motion_defaults_are_not_available() {
  CanFrame f;
  p914::packAccel(p914::MotionAxes{}, f);
  const uint8_t expected[8] = {0xFF, 0x7F, 0xFF, 0x7F, 0xFF, 0x7F, 0xFF, 0};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, f.data, 8);
}

void test_air_round_trip_and_layout() {
  p914::Air a;
  a.baro_hpa_x10 = 10132;     // 1013.2 hPa
  a.air_temp_c_x10 = -55;     // -5.5 C
  a.humidity_pct_x10 = 455;   // 45.5 %
  a.baro_state = p914::SignalState::kOk;
  a.temp_state = p914::SignalState::kOk;
  a.humidity_state = p914::SignalState::kStale;
  a.seq = 9;
  p914::CanFrame f;
  p914::packAir(a, f);
  TEST_ASSERT_EQUAL_HEX32(0x106, f.id);
  TEST_ASSERT_EQUAL_UINT8(8, f.dlc);
  TEST_ASSERT_EQUAL_HEX8(0x94, f.data[0]);  // 10132 = 0x2794, little-endian
  TEST_ASSERT_EQUAL_HEX8(0x27, f.data[1]);
  TEST_ASSERT_EQUAL_HEX8(0xC9, f.data[2]);  // -55 = 0xFFC9
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[3]);
  TEST_ASSERT_EQUAL_HEX8(0xD0, f.data[6]);  // baro ok, temp ok, humidity stale, unused slot not fitted
  TEST_ASSERT_EQUAL_UINT8(9, f.data[7]);
  p914::Air out;
  TEST_ASSERT_TRUE(p914::decodeAir(f, out));
  TEST_ASSERT_EQUAL_UINT16(10132, out.baro_hpa_x10);
  TEST_ASSERT_EQUAL_INT16(-55, out.air_temp_c_x10);
  TEST_ASSERT_EQUAL_UINT16(455, out.humidity_pct_x10);
  TEST_ASSERT_EQUAL(p914::SignalState::kStale, out.humidity_state);
  TEST_ASSERT_EQUAL_UINT8(9, out.seq);
  p914::Slow other;
  p914::CanFrame g;
  p914::packSlow(other, g);
  TEST_ASSERT_FALSE(p914::decodeAir(g, out));
}

void test_supply_round_trip_and_layout() {
  p914::Supply in;
  in.supply_mv = 13800;     // 0x35E8
  in.current_ma = -1500;    // 0xFA24
  in.volts_state = SignalState::kOk;
  in.amps_state = SignalState::kFault;
  in.seq = 200;
  CanFrame f;
  p914::packSupply(in, f);
  TEST_ASSERT_EQUAL_HEX32(0x108, f.id);
  TEST_ASSERT_EQUAL_UINT8(8, f.dlc);
  // volts ok, amps fault, two unused slots not fitted: 0b11111000
  const uint8_t expected[8] = {0xE8, 0x35, 0x24, 0xFA, 0xFF, 0xFF, 0xF8, 200};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, f.data, 8);
  p914::Supply out;
  TEST_ASSERT_TRUE(p914::decodeSupply(f, out));
  TEST_ASSERT_EQUAL_UINT16(13800, out.supply_mv);
  TEST_ASSERT_EQUAL_INT16(-1500, out.current_ma);
  TEST_ASSERT_EQUAL(SignalState::kOk, out.volts_state);
  TEST_ASSERT_EQUAL(SignalState::kFault, out.amps_state);
  TEST_ASSERT_EQUAL_UINT8(200, out.seq);
  f.id = p914::kIdSlow;
  TEST_ASSERT_FALSE(p914::decodeSupply(f, out));
}

void test_supply_defaults_are_not_fitted() {
  CanFrame f;
  p914::packSupply(p914::Supply{}, f);
  const uint8_t expected[8] = {0xFF, 0xFF, 0xFF, 0x7F, 0xFF, 0xFF, 0xFF, 0};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, f.data, 8);
}

void test_air_defaults_are_not_available() {
  p914::CanFrame f;
  p914::packAir(p914::Air{}, f);
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[0]);
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[1]);
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[4]);
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[6]);  // all slots not fitted
}

void test_fuel_round_trip_and_layout() {
  p914::Fuel x;
  x.fuel1_pct = 25;
  x.fuel1_octane = 110;
  x.fuel2_octane = 93;
  x.est_octane_x10 = 973;
  x.state = p914::SignalState::kOk;
  x.seq = 4;
  p914::CanFrame f;
  p914::packFuel(x, f);
  TEST_ASSERT_EQUAL_HEX32(0x107, f.id);
  TEST_ASSERT_EQUAL_UINT8(25, f.data[0]);
  TEST_ASSERT_EQUAL_UINT8(110, f.data[1]);
  TEST_ASSERT_EQUAL_UINT8(93, f.data[2]);
  TEST_ASSERT_EQUAL_HEX8(0xCD, f.data[3]);  // 973 = 0x03CD
  TEST_ASSERT_EQUAL_HEX8(0x03, f.data[4]);
  TEST_ASSERT_EQUAL_HEX8(0x00, f.data[5]);
  TEST_ASSERT_EQUAL_HEX8(0xFC, f.data[6]);  // fuel ok, unused slots not fitted
  TEST_ASSERT_EQUAL_UINT8(4, f.data[7]);
  p914::Fuel out;
  TEST_ASSERT_TRUE(p914::decodeFuel(f, out));
  TEST_ASSERT_EQUAL_UINT8(25, out.fuel1_pct);
  TEST_ASSERT_EQUAL_UINT16(973, out.est_octane_x10);
  TEST_ASSERT_EQUAL(p914::SignalState::kOk, out.state);
}

void test_fuel_defaults_mean_never_set() {
  p914::CanFrame f;
  p914::packFuel(p914::Fuel{}, f);
  for (int i = 0; i <= 4; ++i) TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[i]);
  TEST_ASSERT_EQUAL_HEX8(0xFF, f.data[6]);  // not fitted = never set
}

void test_set_fuel_command_and_reply_layout() {
  p914::SetFuel req;
  req.fuel1_pct = 25;
  req.fuel1_octane = 110;
  req.fuel2_octane = 93;
  req.token = 7;
  p914::CanFrame f;
  p914::packCommand(p914::makeSetFuel(p914::kNodeDash, req), f);
  TEST_ASSERT_EQUAL_HEX32(0x602, f.id);
  TEST_ASSERT_EQUAL_UINT8(p914::kNodeEngine, f.data[0]);
  TEST_ASSERT_EQUAL_UINT8(p914::cmd::kSetFuel, f.data[1]);
  TEST_ASSERT_EQUAL_UINT8(25, f.data[2]);
  TEST_ASSERT_EQUAL_UINT8(110, f.data[3]);
  TEST_ASSERT_EQUAL_UINT8(93, f.data[4]);
  TEST_ASSERT_EQUAL_UINT8(7, f.data[5]);
  p914::Command c;
  TEST_ASSERT_TRUE(p914::decodeCommand(f, c));
  p914::SetFuel out;
  TEST_ASSERT_TRUE(p914::decodeSetFuel(c, out));
  TEST_ASSERT_EQUAL_UINT8(93, out.fuel2_octane);
  TEST_ASSERT_EQUAL_UINT8(7, out.token);
  // A set-installed command is not a set-fuel command.
  TEST_ASSERT_FALSE(p914::decodeSetFuel(p914::makeSetInstalled(p914::kNodeDash, {}), out));

  p914::SetFuelReply r;
  r.result = p914::CmdResult::kEngineRunning;
  r.fuel1_pct = 100;
  r.fuel1_octane = 110;
  r.fuel2_octane = 93;
  r.token = 7;
  p914::packReply(p914::makeSetFuelReply(p914::kNodeDash, r), f);
  TEST_ASSERT_EQUAL_HEX32(0x681, f.id);
  TEST_ASSERT_EQUAL_UINT8(p914::cmd::kSetFuel, f.data[1]);
  TEST_ASSERT_EQUAL_UINT8(4, f.data[2]);
  TEST_ASSERT_EQUAL_UINT8(100, f.data[3]);
  TEST_ASSERT_EQUAL_UINT8(7, f.data[6]);
  p914::Reply reply;
  TEST_ASSERT_TRUE(p914::decodeReply(f, reply));
  p914::SetFuelReply rout;
  TEST_ASSERT_TRUE(p914::decodeSetFuelReply(reply, rout));
  TEST_ASSERT_EQUAL(p914::CmdResult::kEngineRunning, rout.result);
  TEST_ASSERT_EQUAL_UINT8(93, rout.fuel2_octane);
  p914::SetInstalledReply si;
  TEST_ASSERT_FALSE(p914::decodeSetInstalledReply(reply, si));
}

void test_check_set_fuel_rules() {
  p914::SetFuel ok;
  ok.fuel1_pct = 75;
  ok.fuel1_octane = 93;
  ok.fuel2_octane = 110;
  TEST_ASSERT_EQUAL(p914::CmdResult::kOk, p914::checkSetFuel(p914::kNodeDash, ok, false));
  TEST_ASSERT_EQUAL(p914::CmdResult::kNotAllowed, p914::checkSetFuel(p914::kNodeGps, ok, false));
  TEST_ASSERT_EQUAL(p914::CmdResult::kEngineRunning, p914::checkSetFuel(p914::kNodeDash, ok, true));
  p914::SetFuel bad = ok;
  bad.fuel1_pct = 101;
  TEST_ASSERT_EQUAL(p914::CmdResult::kBadParam, p914::checkSetFuel(p914::kNodeDash, bad, false));
  bad = ok;
  bad.fuel1_octane = 79;
  TEST_ASSERT_EQUAL(p914::CmdResult::kBadParam, p914::checkSetFuel(p914::kNodeDash, bad, false));
  bad = ok;
  bad.fuel2_octane = 121;
  TEST_ASSERT_EQUAL(p914::CmdResult::kBadParam, p914::checkSetFuel(p914::kNodeDash, bad, false));
  bad = ok;
  bad.fuel1_pct = 0;  // 0 and 100 are both fine
  bad.fuel1_octane = 80;
  bad.fuel2_octane = 120;
  TEST_ASSERT_EQUAL(p914::CmdResult::kOk, p914::checkSetFuel(p914::kNodeDash, bad, false));
}


int main() {
  UNITY_BEGIN();
  RUN_TEST(test_little_endian_u16_u32);
  RUN_TEST(test_signed_round_trip);
  RUN_TEST(test_status_byte_layout);
  RUN_TEST(test_status_byte_all_ok_is_zero);
  RUN_TEST(test_encode_u16_scaling_and_saturation);
  RUN_TEST(test_encode_non_finite_is_not_available);
  RUN_TEST(test_encode_i16);
  RUN_TEST(test_sentinels);
  RUN_TEST(test_engine_fast_round_trip);
  RUN_TEST(test_engine_fast_defaults_are_not_fitted);
  RUN_TEST(test_decode_rejects_wrong_frames);
  RUN_TEST(test_rpm_detail_round_trip);
  RUN_TEST(test_node_health_round_trip);
  RUN_TEST(test_diag_other_index_is_not_node_health);
  RUN_TEST(test_board_check_round_trip_and_layout);
  RUN_TEST(test_board_check_defaults_and_bits);
  RUN_TEST(test_heartbeat_round_trip);
  RUN_TEST(test_heartbeat_decode_node_range);
  RUN_TEST(test_fluids_round_trip);
  RUN_TEST(test_temps_round_trip_negative);
  RUN_TEST(test_temps2_round_trip_and_layout);
  RUN_TEST(test_temps2_defaults_and_rejects_other_frames);
  RUN_TEST(test_new_sensor_channels);
  RUN_TEST(test_slow_round_trip);
  RUN_TEST(test_engine_frames_defaults_are_not_available);
  RUN_TEST(test_engine_frames_reject_other_ids);
  RUN_TEST(test_gps_status_round_trip);
  RUN_TEST(test_security_round_trip);
  RUN_TEST(test_time_sync_round_trip);
  RUN_TEST(test_gps_pos_round_trip);
  RUN_TEST(test_immobilizer_state_not_available);
  RUN_TEST(test_sensor_setup_round_trip_and_layout);
  RUN_TEST(test_thermo_diag_round_trip_and_layout);
  RUN_TEST(test_thermo_diag_defaults_not_available);
  RUN_TEST(test_thermo_channel_names);
  RUN_TEST(test_sensor_channel_masks);
  RUN_TEST(test_ids_match_can_map);
  RUN_TEST(test_knock_round_trip_and_layout);
  RUN_TEST(test_knock_defaults_not_available);
  RUN_TEST(test_knock_detail_round_trip);
  RUN_TEST(test_set_installed_command_layout);
  RUN_TEST(test_set_installed_decode_only_for_node_a_and_command_1);
  RUN_TEST(test_set_installed_reply_layout);
  RUN_TEST(test_self_test_echo_is_not_a_set_installed_reply);
  RUN_TEST(test_command_decode_rejects_other_frames);
  RUN_TEST(test_check_set_installed_rules);
  RUN_TEST(test_apply_set_installed);
  RUN_TEST(test_cmd_result_names);
  RUN_TEST(test_shift_light_round_trip_and_layout);
  RUN_TEST(test_air_round_trip_and_layout);
  RUN_TEST(test_air_defaults_are_not_available);
  RUN_TEST(test_supply_round_trip_and_layout);
  RUN_TEST(test_supply_defaults_are_not_fitted);
  RUN_TEST(test_motion_round_trip_and_layout);
  RUN_TEST(test_motion_defaults_are_not_available);
  RUN_TEST(test_fuel_round_trip_and_layout);
  RUN_TEST(test_fuel_defaults_mean_never_set);
  RUN_TEST(test_set_fuel_command_and_reply_layout);
  RUN_TEST(test_check_set_fuel_rules);
  return UNITY_END();
}
