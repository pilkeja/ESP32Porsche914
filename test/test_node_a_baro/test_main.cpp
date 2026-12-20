// Native unit tests for lib/p914_baro: BME280 / BMP280 register decoding and
// the Bosch compensation formulas. The temperature and pressure vectors are
// the worked example in the Bosch BMP280 datasheet (section 3.12). No hardware
// calls.
//
// Run with: pio test -e native
#include <math.h>
#include <string.h>
#include <unity.h>

#include <bme280_math.h>

void setUp() {}
void tearDown() {}

namespace {

// The datasheet example calibration: T1 27504, T2 26435, T3 -1000, P1 36477,
// P2 -10685, P3 3024, P4 2855, P5 140, P6 -7, P7 15500, P8 -14600, P9 6000.
bme280::Calibration exampleCal() {
  bme280::Calibration c;
  c.t1 = 27504; c.t2 = 26435; c.t3 = -1000;
  c.p1 = 36477; c.p2 = -10685; c.p3 = 3024; c.p4 = 2855; c.p5 = 140;
  c.p6 = -7; c.p7 = 15500; c.p8 = -14600; c.p9 = 6000;
  return c;
}

// The same calibration as the 24 bytes read from register 0x88 (little-endian).
void exampleBlock1(uint8_t* b) {
  const int32_t v[12] = {27504, 26435, -1000, 36477, -10685, 3024,
                         2855,  140,   -7,    15500, -14600, 6000};
  for (int i = 0; i < 12; ++i) {
    b[2 * i] = static_cast<uint8_t>(v[i] & 0xFF);
    b[2 * i + 1] = static_cast<uint8_t>((v[i] >> 8) & 0xFF);
  }
}

}  // namespace

void test_chip_ids() {
  TEST_ASSERT_EQUAL(bme280::Chip::kBme280, bme280::chipFromId(0x60));
  TEST_ASSERT_EQUAL(bme280::Chip::kBmp280, bme280::chipFromId(0x58));
  TEST_ASSERT_EQUAL(bme280::Chip::kBmp280, bme280::chipFromId(0x56));
  TEST_ASSERT_EQUAL(bme280::Chip::kNone, bme280::chipFromId(0x00));
  TEST_ASSERT_EQUAL(bme280::Chip::kNone, bme280::chipFromId(0xFF));
}

void test_config_register_values() {
  TEST_ASSERT_EQUAL_HEX8(0x4F, bme280::kCtrlMeasValue);
  TEST_ASSERT_EQUAL_HEX8(0xA8, bme280::kConfigValue);
  TEST_ASSERT_EQUAL_HEX8(0x01, bme280::kCtrlHumValue);
}

void test_parse_calibration_block1() {
  uint8_t b1[24];
  exampleBlock1(b1);
  const bme280::Calibration c = bme280::parseCalibration(b1, 75, nullptr);
  TEST_ASSERT_EQUAL_UINT16(27504, c.t1);
  TEST_ASSERT_EQUAL_INT16(26435, c.t2);
  TEST_ASSERT_EQUAL_INT16(-1000, c.t3);
  TEST_ASSERT_EQUAL_UINT16(36477, c.p1);
  TEST_ASSERT_EQUAL_INT16(-10685, c.p2);
  TEST_ASSERT_EQUAL_INT16(-7, c.p6);
  TEST_ASSERT_EQUAL_INT16(-14600, c.p8);
  TEST_ASSERT_EQUAL_INT16(6000, c.p9);
  TEST_ASSERT_EQUAL_UINT8(75, c.h1);
}

void test_parse_calibration_humidity_block() {
  // H2 = 366 (0x016E), H3 = 0, H4 = 0x138 (E4 0x13, E5 low nibble 8),
  // H5 = -0x20 ... E6 0xFE (-2) with E5 high nibble 0xE: (-2 * 16) | 0xE = -18, H6 = 30
  const uint8_t b2[7] = {0x6E, 0x01, 0x00, 0x13, 0xE8, 0xFE, 0x1E};
  uint8_t b1[24];
  exampleBlock1(b1);
  const bme280::Calibration c = bme280::parseCalibration(b1, 75, b2);
  TEST_ASSERT_EQUAL_INT16(366, c.h2);
  TEST_ASSERT_EQUAL_UINT8(0, c.h3);
  TEST_ASSERT_EQUAL_INT16((0x13 << 4) | 0x8, c.h4);
  TEST_ASSERT_EQUAL_INT16(-18, c.h5);
  TEST_ASSERT_EQUAL_INT8(30, c.h6);
}

void test_datasheet_temperature() {
  const bme280::Calibration c = exampleCal();
  int32_t t_fine = 0;
  const int32_t t = bme280::compensateTemp(c, 519888, t_fine);
  TEST_ASSERT_EQUAL_INT32(2508, t);  // 25.08 C
  TEST_ASSERT_EQUAL_INT32(128422, t_fine);
}

void test_datasheet_pressure() {
  const bme280::Calibration c = exampleCal();
  int32_t t_fine = 0;
  bme280::compensateTemp(c, 519888, t_fine);
  const uint32_t p = bme280::compensatePress(c, 415148, t_fine);
  // The datasheet quotes 100653.27 Pa (its floating-point formula); the 64-bit integer
  // formula lands within a few hundredths of a pascal of that.
  TEST_ASSERT_UINT32_WITHIN(26u, 25767237u, p);  // +-0.1 Pa in units of 1/256 Pa
}

void test_parse_data_bytes() {
  // press 0x65A5C (415324 ... any value), temp 0x7EEF0, hum 0x6000
  const uint8_t d[8] = {0x65, 0x5A, 0xC0, 0x7E, 0xED, 0x00, 0x60, 0x00};
  const bme280::Raw r = bme280::parseData(d);
  TEST_ASSERT_EQUAL_INT32(0x655AC, r.press);
  TEST_ASSERT_EQUAL_INT32(0x7EED0, r.temp);
  TEST_ASSERT_EQUAL_INT32(0x6000, r.hum);
  TEST_ASSERT_FALSE(r.press_skipped);
}

void test_skipped_channels_are_flagged() {
  const uint8_t d[8] = {0x80, 0x00, 0x00, 0x80, 0x00, 0x00, 0x80, 0x00};
  const bme280::Raw r = bme280::parseData(d);
  TEST_ASSERT_TRUE(r.press_skipped);
  TEST_ASSERT_TRUE(r.temp_skipped);
  TEST_ASSERT_TRUE(r.hum_skipped);
  const bme280::Reading rd = bme280::compensate(exampleCal(), r, true);
  TEST_ASSERT_FALSE(rd.valid);
}

void test_compensate_gives_degrees_and_hpa() {
  bme280::Raw raw;
  raw.temp = 519888;
  raw.press = 415148;
  const bme280::Reading r = bme280::compensate(exampleCal(), raw, false);
  TEST_ASSERT_TRUE(r.valid);
  TEST_ASSERT_FALSE(r.has_humidity);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 25.08f, r.temp_c);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 1006.53f, r.press_hpa);
}

void test_missing_calibration_does_not_divide_by_zero() {
  bme280::Raw raw;
  raw.temp = 519888;
  raw.press = 415148;
  const bme280::Reading r = bme280::compensate(bme280::Calibration{}, raw, false);
  TEST_ASSERT_FALSE(r.valid);
}

void test_humidity_is_in_range_and_rises_with_the_raw_value() {
  bme280::Calibration c = exampleCal();
  c.h1 = 75; c.h2 = 366; c.h3 = 0; c.h4 = 312; c.h5 = 50; c.h6 = 30;
  int32_t t_fine = 0;
  bme280::compensateTemp(c, 519888, t_fine);
  uint32_t prev = 0;
  for (int32_t adc = 22000; adc <= 40000; adc += 6000) {
    const uint32_t h = bme280::compensateHum(c, adc, t_fine);
    TEST_ASSERT_TRUE(h <= 100u * 1024u);
    TEST_ASSERT_TRUE(h >= prev);
    prev = h;
  }
  TEST_ASSERT_TRUE(prev > 0);
  // Out-of-range raw values clamp to 0 and 100 %.
  TEST_ASSERT_EQUAL_UINT32(0, bme280::compensateHum(c, 0, t_fine));
  TEST_ASSERT_EQUAL_UINT32(100u * 1024u, bme280::compensateHum(c, 65535, t_fine));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_chip_ids);
  RUN_TEST(test_config_register_values);
  RUN_TEST(test_parse_calibration_block1);
  RUN_TEST(test_parse_calibration_humidity_block);
  RUN_TEST(test_datasheet_temperature);
  RUN_TEST(test_datasheet_pressure);
  RUN_TEST(test_parse_data_bytes);
  RUN_TEST(test_skipped_channels_are_flagged);
  RUN_TEST(test_compensate_gives_degrees_and_hpa);
  RUN_TEST(test_missing_calibration_does_not_divide_by_zero);
  RUN_TEST(test_humidity_is_in_range_and_rises_with_the_raw_value);
  return UNITY_END();
}
