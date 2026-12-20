#include "bme280_math.h"

namespace bme280 {
namespace {

uint16_t u16le(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
int16_t s16le(const uint8_t* p) { return static_cast<int16_t>(u16le(p)); }

}  // namespace

Chip chipFromId(uint8_t id) {
  if (id == kChipIdBme280) return Chip::kBme280;
  if (id == kChipIdBmp280a || id == kChipIdBmp280b || id == kChipIdBmp280c) return Chip::kBmp280;
  return Chip::kNone;
}

Calibration parseCalibration(const uint8_t* b1, uint8_t h1, const uint8_t* b2) {
  Calibration c;
  c.t1 = u16le(&b1[0]);
  c.t2 = s16le(&b1[2]);
  c.t3 = s16le(&b1[4]);
  c.p1 = u16le(&b1[6]);
  c.p2 = s16le(&b1[8]);
  c.p3 = s16le(&b1[10]);
  c.p4 = s16le(&b1[12]);
  c.p5 = s16le(&b1[14]);
  c.p6 = s16le(&b1[16]);
  c.p7 = s16le(&b1[18]);
  c.p8 = s16le(&b1[20]);
  c.p9 = s16le(&b1[22]);
  c.h1 = h1;
  if (b2 != nullptr) {
    c.h2 = s16le(&b2[0]);
    c.h3 = b2[2];
    // H4 = 0xE4[7:0] << 4 | 0xE5[3:0]; H5 = 0xE6[7:0] << 4 | 0xE5[7:4]; both signed 12 bit.
    c.h4 = static_cast<int16_t>((static_cast<int16_t>(static_cast<int8_t>(b2[3])) * 16) |
                                (b2[4] & 0x0F));
    c.h5 = static_cast<int16_t>((static_cast<int16_t>(static_cast<int8_t>(b2[5])) * 16) |
                                (b2[4] >> 4));
    c.h6 = static_cast<int8_t>(b2[6]);
  }
  return c;
}

Raw parseData(const uint8_t* d) {
  Raw r;
  r.press = (static_cast<int32_t>(d[0]) << 12) | (static_cast<int32_t>(d[1]) << 4) | (d[2] >> 4);
  r.temp = (static_cast<int32_t>(d[3]) << 12) | (static_cast<int32_t>(d[4]) << 4) | (d[5] >> 4);
  r.hum = (static_cast<int32_t>(d[6]) << 8) | d[7];
  r.press_skipped = r.press == 0x80000;
  r.temp_skipped = r.temp == 0x80000;
  r.hum_skipped = r.hum == 0x8000;
  return r;
}

int32_t compensateTemp(const Calibration& c, int32_t adc_t, int32_t& t_fine) {
  const int32_t var1 =
      (((adc_t >> 3) - (static_cast<int32_t>(c.t1) << 1)) * static_cast<int32_t>(c.t2)) >> 11;
  const int32_t d = (adc_t >> 4) - static_cast<int32_t>(c.t1);
  const int32_t var2 = (((d * d) >> 12) * static_cast<int32_t>(c.t3)) >> 14;
  t_fine = var1 + var2;
  return (t_fine * 5 + 128) >> 8;
}

uint32_t compensatePress(const Calibration& c, int32_t adc_p, int32_t t_fine) {
  int64_t var1 = static_cast<int64_t>(t_fine) - 128000;
  int64_t var2 = var1 * var1 * static_cast<int64_t>(c.p6);
  var2 = var2 + ((var1 * static_cast<int64_t>(c.p5)) << 17);
  var2 = var2 + (static_cast<int64_t>(c.p4) << 35);
  var1 = ((var1 * var1 * static_cast<int64_t>(c.p3)) >> 8) +
         ((var1 * static_cast<int64_t>(c.p2)) << 12);
  var1 = (((static_cast<int64_t>(1) << 47) + var1) * static_cast<int64_t>(c.p1)) >> 33;
  if (var1 == 0) return 0;  // would divide by zero: calibration not loaded
  int64_t p = 1048576 - adc_p;
  p = (((p << 31) - var2) * 3125) / var1;
  var1 = (static_cast<int64_t>(c.p9) * (p >> 13) * (p >> 13)) >> 25;
  var2 = (static_cast<int64_t>(c.p8) * p) >> 19;
  p = ((p + var1 + var2) >> 8) + (static_cast<int64_t>(c.p7) << 4);
  return static_cast<uint32_t>(p);
}

uint32_t compensateHum(const Calibration& c, int32_t adc_h, int32_t t_fine) {
  int32_t v = t_fine - 76800;
  v = (((((adc_h << 14) - (static_cast<int32_t>(c.h4) << 20) -
          (static_cast<int32_t>(c.h5) * v)) +
         16384) >>
        15) *
       (((((((v * static_cast<int32_t>(c.h6)) >> 10) *
            (((v * static_cast<int32_t>(c.h3)) >> 11) + 32768)) >>
           10) +
          2097152) *
             static_cast<int32_t>(c.h2) +
         8192) >>
        14));
  v = v - (((((v >> 15) * (v >> 15)) >> 7) * static_cast<int32_t>(c.h1)) >> 4);
  v = v < 0 ? 0 : v;
  v = v > 419430400 ? 419430400 : v;
  return static_cast<uint32_t>(v >> 12);
}

Reading compensate(const Calibration& cal, const Raw& raw, bool with_humidity) {
  Reading r;
  if (raw.temp_skipped || raw.press_skipped) return r;
  int32_t t_fine = 0;
  const int32_t t = compensateTemp(cal, raw.temp, t_fine);
  const uint32_t p = compensatePress(cal, raw.press, t_fine);
  if (p == 0) return r;
  r.temp_c = static_cast<float>(t) / 100.0f;
  r.press_hpa = static_cast<float>(p) / 256.0f / 100.0f;
  r.valid = true;
  if (with_humidity && !raw.hum_skipped) {
    r.humidity_pct = static_cast<float>(compensateHum(cal, raw.hum, t_fine)) / 1024.0f;
    r.has_humidity = true;
  }
  return r;
}

}  // namespace bme280
