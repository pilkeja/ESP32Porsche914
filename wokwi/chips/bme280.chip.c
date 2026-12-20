// bme280.chip.c - Wokwi model of a Bosch BME280 (or, with the fault slider on 2,
// a BMP280) at I2C address 0x76, for Node A's air sensor. Wokwi has no BME280
// part with the real register map, so the chip has sliders for the air
// temperature, pressure and humidity and turns them into the raw values the
// real chip would report. Built to bme280.chip.wasm; see README.md here.
//
// Registers as on the real chip: write the register address, then data bytes
// (each goes to the next register); a read returns the registers from the
// last address on, the address advancing by one per byte. The chip ID (0xD0)
// reads 0x60 (BME280) or 0x58 (BMP280); the calibration registers hold the
// Bosch datasheet example values (temperature and pressure) and a fixed set
// of humidity values; 0xF7-0xFE hold the measurement for the slider values.
// The model measures instantly: the mode, oversampling and filter registers
// are stored but change nothing.
//
// Sliders (click the chip while the simulation runs):
//   Air temperature (C), Air pressure (hPa), Humidity (%)
//   Fault: 0 none, 1 no acknowledge (like a missing board), 2 BMP280 (no
//          humidity registers; the chip ID reads 0x58)
//
// Not modelled: measurement time, noise, self-heating and the chip's own errors.
#include <wokwi-api.h>  // Wokwi chip API, vendored from wokwi/inverter-chip
#include <stdint.h>

typedef struct {
  uint32_t attr_temp;
  uint32_t attr_press;
  uint32_t attr_hum;
  uint32_t attr_fault;
  uint8_t regs[256];
  uint8_t pointer;
  uint8_t byte_index;  // bytes of this write so far
} chip_state_t;

static chip_state_t chip_state;

// Calibration: the Bosch BMP280 datasheet example for temperature and pressure,
// plus fixed humidity values. The same numbers the firmware's unit tests use.
#define T1 27504
#define T2 26435
#define T3 (-1000)
#define P1 36477
#define P2 (-10685)
#define P3 3024
#define P4 2855
#define P5 140
#define P6 (-7)
#define P7 15500
#define P8 (-14600)
#define P9 6000
#define H1 75
#define H2 366
#define H3 0
#define H4 312
#define H5 50
#define H6 30

static int32_t comp_temp(int32_t adc_t, int32_t *t_fine) {
  const int32_t v1 = (((adc_t >> 3) - ((int32_t)T1 << 1)) * (int32_t)T2) >> 11;
  const int32_t d = (adc_t >> 4) - (int32_t)T1;
  const int32_t v2 = (((d * d) >> 12) * (int32_t)T3) >> 14;
  *t_fine = v1 + v2;
  return (*t_fine * 5 + 128) >> 8;  // 0.01 C
}

static uint32_t comp_press(int32_t adc_p, int32_t t_fine) {
  int64_t v1 = (int64_t)t_fine - 128000;
  int64_t v2 = v1 * v1 * (int64_t)P6;
  v2 = v2 + ((v1 * (int64_t)P5) << 17);
  v2 = v2 + ((int64_t)P4 << 35);
  v1 = ((v1 * v1 * (int64_t)P3) >> 8) + ((v1 * (int64_t)P2) << 12);
  v1 = (((((int64_t)1) << 47) + v1) * (int64_t)P1) >> 33;
  if (v1 == 0) return 0;
  int64_t p = 1048576 - adc_p;
  p = (((p << 31) - v2) * 3125) / v1;
  v1 = ((int64_t)P9 * (p >> 13) * (p >> 13)) >> 25;
  v2 = ((int64_t)P8 * p) >> 19;
  p = ((p + v1 + v2) >> 8) + ((int64_t)P7 << 4);
  return (uint32_t)p;  // Pa x 256
}

static uint32_t comp_hum(int32_t adc_h, int32_t t_fine) {
  int32_t v = t_fine - 76800;
  v = (((((adc_h << 14) - ((int32_t)H4 << 20) - ((int32_t)H5 * v)) + 16384) >> 15) *
       (((((((v * (int32_t)H6) >> 10) * (((v * (int32_t)H3) >> 11) + 32768)) >> 10) + 2097152) *
             (int32_t)H2 + 8192) >> 14));
  v = v - (((((v >> 15) * (v >> 15)) >> 7) * (int32_t)H1) >> 4);
  v = v < 0 ? 0 : v;
  v = v > 419430400 ? 419430400 : v;
  return (uint32_t)(v >> 12);  // %RH x 1024
}

// Smallest raw value whose compensated value reaches `target`. All three
// compensations rise (temperature, humidity) or fall (pressure) with the raw
// value, so a binary search over the raw range finds it.
static int32_t raw_temp(int32_t target_centi_c, int32_t *t_fine) {
  int32_t lo = 0, hi = (1 << 20) - 1;
  while (lo < hi) {
    const int32_t mid = lo + ((hi - lo) >> 1);
    int32_t tf;
    if (comp_temp(mid, &tf) < target_centi_c) lo = mid + 1; else hi = mid;
  }
  comp_temp(lo, t_fine);
  return lo;
}

static int32_t raw_press(uint32_t target_q8, int32_t t_fine) {
  int32_t lo = 0, hi = (1 << 20) - 1;  // pressure falls as the raw value rises
  while (lo < hi) {
    const int32_t mid = lo + ((hi - lo) >> 1);
    if (comp_press(mid, t_fine) > target_q8) lo = mid + 1; else hi = mid;
  }
  return lo;
}

static int32_t raw_hum(uint32_t target_q10, int32_t t_fine) {
  int32_t lo = 0, hi = 65535;
  while (lo < hi) {
    const int32_t mid = lo + ((hi - lo) >> 1);
    if (comp_hum(mid, t_fine) < target_q10) lo = mid + 1; else hi = mid;
  }
  return lo;
}

static void put16(uint8_t *r, int32_t v) {
  r[0] = (uint8_t)(v & 0xFF);
  r[1] = (uint8_t)((v >> 8) & 0xFF);
}

static void load_calibration(chip_state_t *chip) {
  uint8_t *r = chip->regs;
  put16(&r[0x88], T1); put16(&r[0x8A], T2); put16(&r[0x8C], T3);
  put16(&r[0x8E], P1); put16(&r[0x90], P2); put16(&r[0x92], P3);
  put16(&r[0x94], P4); put16(&r[0x96], P5); put16(&r[0x98], P6);
  put16(&r[0x9A], P7); put16(&r[0x9C], P8); put16(&r[0x9E], P9);
  r[0xA1] = H1;
  put16(&r[0xE1], H2);
  r[0xE3] = H3;
  r[0xE4] = (uint8_t)(H4 >> 4);
  r[0xE5] = (uint8_t)((H4 & 0x0F) | ((H5 & 0x0F) << 4));
  r[0xE6] = (uint8_t)(H5 >> 4);
  r[0xE7] = (uint8_t)H6;
}

// Fill 0xF7-0xFE from the sliders.
static void measure(chip_state_t *chip) {
  float c = attr_read_float(chip->attr_temp);
  float hpa = attr_read_float(chip->attr_press);
  float rh = attr_read_float(chip->attr_hum);
  const uint32_t fault = attr_read(chip->attr_fault);
  chip->regs[0xD0] = fault == 2 ? 0x58 : 0x60;
  int32_t t_fine;
  const int32_t rt = raw_temp((int32_t)(c * 100.0f + (c < 0 ? -0.5f : 0.5f)), &t_fine);
  const int32_t rp = raw_press((uint32_t)(hpa * 100.0f * 256.0f), t_fine);
  const int32_t rh_raw = raw_hum((uint32_t)(rh * 1024.0f), t_fine);
  uint8_t *r = &chip->regs[0xF7];
  r[0] = (uint8_t)(rp >> 12); r[1] = (uint8_t)(rp >> 4); r[2] = (uint8_t)((rp & 0xF) << 4);
  r[3] = (uint8_t)(rt >> 12); r[4] = (uint8_t)(rt >> 4); r[5] = (uint8_t)((rt & 0xF) << 4);
  r[6] = (uint8_t)(rh_raw >> 8); r[7] = (uint8_t)rh_raw;
  if (fault == 2) { r[6] = 0x80; r[7] = 0x00; }  // a BMP280 has no humidity: reads the skipped value
}

static bool on_connect(void *user_data, uint32_t address, bool connect) {
  chip_state_t *chip = (chip_state_t *)user_data;
  (void)address;
  (void)connect;
  chip->byte_index = 0;
  if (attr_read(chip->attr_fault) == 1) return false;  // no acknowledge
  measure(chip);
  return true;
}

static uint8_t on_read(void *user_data) {
  chip_state_t *chip = (chip_state_t *)user_data;
  return chip->regs[chip->pointer++];
}

static bool on_write(void *user_data, uint8_t data) {
  chip_state_t *chip = (chip_state_t *)user_data;
  if (chip->byte_index == 0) {
    chip->pointer = data;
  } else if (chip->pointer == 0xE0) {
    chip->pointer++;  // reset register: ignored
  } else if (chip->pointer == 0xF2 || chip->pointer == 0xF4 || chip->pointer == 0xF5) {
    chip->regs[chip->pointer++] = data;
  } else {
    chip->pointer++;  // read-only register: ignored
  }
  chip->byte_index++;
  return true;
}

static void on_disconnect(void *user_data) {
  chip_state_t *chip = (chip_state_t *)user_data;
  chip->byte_index = 0;
}

void chip_init(void) {
  chip_state_t *chip = &chip_state;
  chip->attr_temp = attr_init_float("airC", 22.5f);
  chip->attr_press = attr_init_float("baroHpa", 1013.2f);
  chip->attr_hum = attr_init_float("humidity", 45.0f);
  chip->attr_fault = attr_init("fault", 0);
  for (int i = 0; i < 256; ++i) chip->regs[i] = 0;
  chip->pointer = 0;
  chip->byte_index = 0;
  load_calibration(chip);
  const i2c_config_t i2c = {
      .user_data = chip,
      .address = 0x76,
      .scl = pin_init("SCL", INPUT),
      .sda = pin_init("SDA", INPUT),
      .connect = on_connect,
      .read = on_read,
      .write = on_write,
      .disconnect = on_disconnect,
  };
  i2c_init(&i2c);
}
