// ina226.chip.c - Wokwi model of an INA226 volt and amp monitor with a 10 mOhm
// shunt ("R010") at I2C address 0x40, for Node A's 12 V feed monitor. Wokwi
// has no INA226 part, so the chip has sliders for the volts and amps and turns
// them into the register values the real chip would report. Built to
// ina226.chip.wasm; see README.md here.
//
// Registers as on the real chip: write the pointer byte, then two bytes (MSB
// first) to write a register; a read returns the pointed register, MSB first.
// 0x00 configuration, 0x01 shunt voltage (2.5 uV per count, signed, stops at
// +-81.92 mV), 0x02 bus voltage (1.25 mV per count), 0x06 mask/enable (bit 3 =
// conversion ready), 0xFE manufacturer ID, 0xFF die ID. Power (0x03) and
// current (0x04) read 0, as on a real chip without a calibration value.
//
// A measurement takes 64 averages of 2.2 ms (141 ms) after the configuration
// is written; until then both data registers read 0 and conversion ready is
// clear. After that they follow the sliders at once.
//
// Sliders (click the chip while the simulation runs):
//   Supply volts (V), Current (A): above about 8.2 A the reading clips
//   Fault: 0 none, 1 no acknowledge (like a missing module), 2 another chip
//          answers at this address (wrong die ID)
//
// Not modelled: other averaging and conversion times, the alert pin, noise
// and the chip's own errors.
#include <wokwi-api.h>  // Wokwi chip API, vendored from wokwi/inverter-chip
#include <stdint.h>

#define SHUNT_MOHM 10.0f
#define FIRST_RESULT_US 141000u

typedef struct {
  uint32_t attr_volts;
  uint32_t attr_amps;
  uint32_t attr_fault;
  timer_t timer;
  uint8_t pointer;
  uint8_t byte_index;  // bytes of this transfer so far
  uint8_t hi;          // first data byte of a register write
  uint16_t reg;        // register being read, latched at its first byte
  uint16_t config;
  bool measured;       // the first measurement is finished
} chip_state_t;

// One instance per Wokwi chip; no heap needed.
static chip_state_t chip_state;

static int32_t clip(float counts, int32_t lo, int32_t hi) {
  if (counts <= (float)lo) return lo;
  if (counts >= (float)hi) return hi;
  return (int32_t)(counts < 0.0f ? counts - 0.5f : counts + 0.5f);
}

static uint16_t read_register(const chip_state_t *chip) {
  switch (chip->pointer) {
    case 0x00: return chip->config;
    case 0x01: {
      if (!chip->measured) return 0;
      const float uv = attr_read_float(chip->attr_amps) * 1000.0f * SHUNT_MOHM;
      return (uint16_t)(int16_t)clip(uv / 2.5f, -32768, 32767);
    }
    case 0x02:
      if (!chip->measured) return 0;
      return (uint16_t)clip(attr_read_float(chip->attr_volts) * 1000.0f / 1.25f, 0, 32767);
    case 0x06: return chip->measured ? 0x0008u : 0u;
    case 0xFE: return 0x5449u;
    case 0xFF: return attr_read(chip->attr_fault) == 2 ? 0x2270u : 0x2260u;
    default: return 0;
  }
}

static void on_first_result(void *user_data) {
  chip_state_t *chip = (chip_state_t *)user_data;
  chip->measured = true;
}

static bool on_connect(void *user_data, uint32_t address, bool connect) {
  chip_state_t *chip = (chip_state_t *)user_data;
  (void)address;
  (void)connect;
  chip->byte_index = 0;
  return attr_read(chip->attr_fault) != 1;  // fault 1: no acknowledge
}

static uint8_t on_read(void *user_data) {
  chip_state_t *chip = (chip_state_t *)user_data;
  const bool first = (chip->byte_index & 1u) == 0;
  if (first) chip->reg = read_register(chip);
  chip->byte_index++;
  return first ? (uint8_t)(chip->reg >> 8) : (uint8_t)chip->reg;
}

static bool on_write(void *user_data, uint8_t data) {
  chip_state_t *chip = (chip_state_t *)user_data;
  if (chip->byte_index == 0) {
    chip->pointer = data;
  } else if (chip->byte_index == 1) {
    chip->hi = data;
  } else if (chip->byte_index == 2 && chip->pointer == 0x00) {
    chip->config = (uint16_t)((chip->hi << 8) | data);
    chip->measured = false;
    timer_start(chip->timer, FIRST_RESULT_US, false);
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
  chip->attr_volts = attr_init_float("volts", 13.8f);
  chip->attr_amps = attr_init_float("amps", 1.5f);
  chip->attr_fault = attr_init("fault", 0);
  chip->pointer = 0;
  chip->byte_index = 0;
  chip->hi = 0;
  chip->reg = 0;
  chip->config = 0x4127u;  // power-on default
  chip->measured = false;
  const timer_config_t timer = {
      .user_data = chip,
      .callback = on_first_result,
  };
  chip->timer = timer_init(&timer);
  const i2c_config_t i2c = {
      .user_data = chip,
      .address = 0x40,
      .scl = pin_init("SCL", INPUT),
      .sda = pin_init("SDA", INPUT),
      .connect = on_connect,
      .read = on_read,
      .write = on_write,
      .disconnect = on_disconnect,
  };
  i2c_init(&i2c);
}
