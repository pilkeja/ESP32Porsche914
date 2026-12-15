// mcp23008.chip.c - Wokwi model of the MCP23008 I2C GPIO expander on Node A's
// latched supply board (docs/wifi_service.md, build step 3). Only GP0 is
// brought out: the "hold the supply on" output. In the diagram it lights an
// LED, so you can see when Node A holds the supply after key-off.
//
// Registers as on the real chip (I2C address 0x20, A2..A0 to GND): the first
// byte of a write is the register address, then data; the address
// increments after each byte (IOCON.SEQOP = 0, the power-on default) and
// wraps after 0x0A. Power-on: IODIR 0xFF (all inputs), everything else 0.
// GPIO reads the pin when it is an input, the latch when it is an output;
// writing GPIO writes the latch, like the real chip.
//
// Slider (click the chip while the simulation runs):
//   Fault: 0 none, 1 chip does not answer (missing board)
//
// Not modelled: interrupts, pull-ups, input polarity, GP1-GP7, and the
// timing of the bus.
#include <wokwi-api.h>  // Wokwi chip API, vendored from wokwi/inverter-chip
#include <stdint.h>

#define REG_IODIR 0x00
#define REG_GPIO 0x09
#define REG_OLAT 0x0A
#define REG_COUNT 11

typedef struct {
  uint32_t attr_fault;
  pin_t gp0;
  uint8_t regs[REG_COUNT];
  uint8_t pointer;
  uint8_t byte_index;  // bytes of this transfer so far
} chip_state_t;

// One instance per Wokwi chip; no heap needed.
static chip_state_t chip_state;

static void drive(chip_state_t *chip) {
  if ((chip->regs[REG_IODIR] & 0x01u) == 0) {
    pin_mode(chip->gp0, OUTPUT);
    pin_write(chip->gp0, (chip->regs[REG_OLAT] & 0x01u) ? HIGH : LOW);
  } else {
    pin_mode(chip->gp0, INPUT);
  }
}

static uint8_t read_reg(chip_state_t *chip, uint8_t reg) {
  if (reg == REG_GPIO) {
    uint8_t v = chip->regs[REG_OLAT] & (uint8_t)~chip->regs[REG_IODIR];
    if ((chip->regs[REG_IODIR] & 0x01u) && pin_read(chip->gp0)) v |= 0x01u;
    return v;
  }
  return chip->regs[reg];
}

static void next(chip_state_t *chip) {
  chip->pointer = (uint8_t)(chip->pointer + 1u);
  if (chip->pointer >= REG_COUNT) chip->pointer = 0;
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
  const uint8_t b = read_reg(chip, chip->pointer);
  next(chip);
  return b;
}

static bool on_write(void *user_data, uint8_t data) {
  chip_state_t *chip = (chip_state_t *)user_data;
  if (chip->byte_index == 0) {
    chip->pointer = data < REG_COUNT ? data : 0;
  } else {
    const uint8_t reg = chip->pointer == REG_GPIO ? REG_OLAT : chip->pointer;
    if (reg != 0x07 && reg != 0x08) chip->regs[reg] = data;  // INTF, INTCAP are read-only
    drive(chip);
    next(chip);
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
  chip->attr_fault = attr_init("fault", 0);
  for (int i = 0; i < REG_COUNT; ++i) chip->regs[i] = 0;
  chip->regs[REG_IODIR] = 0xFFu;
  chip->pointer = 0;
  chip->byte_index = 0;
  chip->gp0 = pin_init("GP0", INPUT);
  const i2c_config_t i2c = {
      .user_data = chip,
      .address = 0x20,
      .scl = pin_init("SCL", INPUT),
      .sda = pin_init("SDA", INPUT),
      .connect = on_connect,
      .read = on_read,
      .write = on_write,
      .disconnect = on_disconnect,
  };
  i2c_init(&i2c);
}
