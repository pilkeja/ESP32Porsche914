// bme280_math.h - Bosch BME280 / BMP280 register decoding and compensation, as
// pure C++17 (native tests in test/test_node_a_baro). The Node A driver
// (src/node_a/sensors/air_sensor.*) reads the registers over I2C and uses this.
//
// The integer formulas are the ones in the Bosch datasheet (BME280 section 4.2.3,
// BMP280 section 3.11.3). The pressure is the sensor's own (station) pressure.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace bme280 {

constexpr uint8_t kRegChipId = 0xD0;
constexpr uint8_t kRegReset = 0xE0;
constexpr uint8_t kRegCtrlHum = 0xF2;
constexpr uint8_t kRegCtrlMeas = 0xF4;
constexpr uint8_t kRegConfig = 0xF5;
constexpr uint8_t kRegData = 0xF7;      // 8 bytes: press[3], temp[3], hum[2]
constexpr uint8_t kRegCalib1 = 0x88;    // 24 bytes: T1-T3, P1-P9
constexpr uint8_t kRegCalibH1 = 0xA1;   // 1 byte
constexpr uint8_t kRegCalib2 = 0xE1;    // 7 bytes: H2-H6 (BME280 only)
constexpr size_t kCalib1Len = 24;
constexpr size_t kCalib2Len = 7;
constexpr size_t kDataLen = 8;

constexpr uint8_t kChipIdBme280 = 0x60;
constexpr uint8_t kChipIdBmp280a = 0x56;  // early BMP280 samples
constexpr uint8_t kChipIdBmp280b = 0x57;
constexpr uint8_t kChipIdBmp280c = 0x58;
constexpr uint8_t kResetCommand = 0xB6;

// Normal mode, temperature x2, pressure x4, humidity x1, IIR filter 4,
// 1000 ms between measurements: a calm reading, about 1 mA.
constexpr uint8_t kCtrlHumValue = 0x01;                            // humidity x1
constexpr uint8_t kCtrlMeasValue = (2u << 5) | (3u << 2) | 3u;     // 0x4F
constexpr uint8_t kConfigValue = (5u << 5) | (2u << 2);            // 0xA8

enum class Chip : uint8_t { kNone, kBme280, kBmp280 };
Chip chipFromId(uint8_t id);

struct Calibration {
  uint16_t t1 = 0;
  int16_t t2 = 0, t3 = 0;
  uint16_t p1 = 0;
  int16_t p2 = 0, p3 = 0, p4 = 0, p5 = 0, p6 = 0, p7 = 0, p8 = 0, p9 = 0;
  uint8_t h1 = 0;
  int16_t h2 = 0;
  uint8_t h3 = 0;
  int16_t h4 = 0, h5 = 0;
  int8_t h6 = 0;
};

// `block1` = 24 bytes from 0x88, `h1` = the byte at 0xA1, `block2` = 7 bytes
// from 0xE1 (nullptr for a BMP280, which has no humidity).
Calibration parseCalibration(const uint8_t* block1, uint8_t h1, const uint8_t* block2);

struct Raw {
  int32_t press = 0;  // 20 bit
  int32_t temp = 0;   // 20 bit
  int32_t hum = 0;    // 16 bit
  bool press_skipped = false;  // the sensor reports 0x80000 when a channel was skipped
  bool temp_skipped = false;
  bool hum_skipped = false;
};
Raw parseData(const uint8_t* data8);

struct Reading {
  bool valid = false;      // temperature and pressure computed
  float temp_c = 0.0f;
  float press_hpa = 0.0f;
  bool has_humidity = false;
  float humidity_pct = 0.0f;
};

// Compensate one raw reading. `with_humidity` false for a BMP280.
Reading compensate(const Calibration& cal, const Raw& raw, bool with_humidity);

// The datasheet formulas on their own (tested against the Bosch example).
int32_t compensateTemp(const Calibration& cal, int32_t adc_t, int32_t& t_fine);  // 0.01 C
uint32_t compensatePress(const Calibration& cal, int32_t adc_p, int32_t t_fine);  // Pa x 256
uint32_t compensateHum(const Calibration& cal, int32_t adc_h, int32_t t_fine);    // %RH x 1024

}  // namespace bme280
