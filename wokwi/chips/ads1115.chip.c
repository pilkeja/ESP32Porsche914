// ads1115.chip.c - Wokwi model of an ADS1115 16-bit ADC wired as Node A's
// slow-sender board: a 1 k pull-up from the 3.3 V rail to each sender,
// AIN0 = oil temperature sender, AIN1 = fuel level sender, AIN2 = the 3.3 V
// pull-up rail itself, AIN3 = transmission temperature sender. Wokwi has no ADS1115 part, and
// its potentiometers cannot model a resistive sender, so the chip has
// sliders for the sender resistances instead. Built to ads1115.chip.wasm;
// see README.md here.
//
// Registers as on the real chip (I2C address 0x48): write the pointer byte,
// then two bytes (MSB first) to write a register; a read returns the
// pointed register, MSB first. Writing the config register with OS = 1
// starts a single-shot conversion of the input in MUX at the gain in PGA.
// The model finishes it at once, so the config register always reads OS = 1.
//
// Sliders (click the chip while the simulation runs):
//   Oil temp sender (ohms), firmware default Bosch-style NTC preset:
//                           243 = about 90 C, 186 = 100 C, 1175 = 40 C
//   Fuel sender (ohms), firmware default 240-33 preset:
//                           240 = empty, 136 = half, 33 = full
//   Trans temp sender (ohms), firmware default GM-style NTC preset:
//                           332 = about 80 C, 177 = 100 C, 667 = 60 C
//   Fault: 0 none, 1 oil sender open, 2 oil sender shorted, 3 fuel sender
//          open, 4 fuel sender shorted, 5 chip does not answer, 6 trans
//          sender open, 7 trans sender shorted
//
// Not modelled: conversion time, differential inputs, the comparator,
// noise and the chip's own errors.
#include <wokwi-api.h>  // Wokwi chip API, vendored from wokwi/inverter-chip
#include <stdint.h>

#define PULL_UP_OHMS 1000.0f
#define RAIL_MV 3300.0f

typedef struct {
  uint32_t attr_oil;
  uint32_t attr_fuel;
  uint32_t attr_trans;
  uint32_t attr_fault;
  uint8_t pointer;
  uint8_t byte_index;  // bytes of this transfer so far
  uint8_t hi;          // first data byte of a register write
  uint16_t config;
  uint16_t conversion;
} chip_state_t;

// One instance per Wokwi chip; no heap needed.
static chip_state_t chip_state;

static float sender_mv(float ohms, int open, int shorted) {
  if (open) return RAIL_MV;
  if (shorted) return 0.0f;
  if (ohms < 0.0f) ohms = 0.0f;
  return RAIL_MV * ohms / (ohms + PULL_UP_OHMS);
}

static float input_mv(chip_state_t *chip, uint32_t input) {
  const uint32_t fault = attr_read(chip->attr_fault);
  switch (input) {
    case 0: return sender_mv(attr_read_float(chip->attr_oil), fault == 1, fault == 2);
    case 1: return sender_mv(attr_read_float(chip->attr_fuel), fault == 3, fault == 4);
    case 2: return RAIL_MV;
    case 3: return sender_mv(attr_read_float(chip->attr_trans), fault == 6, fault == 7);
    default: return 0.0f;
  }
}

static float full_scale_mv(uint32_t pga) {
  switch (pga) {
    case 0: return 6144.0f;
    case 1: return 4096.0f;
    case 2: return 2048.0f;
    case 3: return 1024.0f;
    case 4: return 512.0f;
    default: return 256.0f;
  }
}

static void convert(chip_state_t *chip) {
  const uint32_t mux = (chip->config >> 12) & 0x7u;
  float mv = 0.0f;
  if (mux >= 4) mv = input_mv(chip, mux - 4);  // single-ended AINx vs GND
  float counts = mv * 32768.0f / full_scale_mv((chip->config >> 9) & 0x7u);
  if (counts > 32767.0f) counts = 32767.0f;
  if (counts < -32768.0f) counts = -32768.0f;
  const int32_t c = (int32_t)(counts < 0.0f ? counts - 0.5f : counts + 0.5f);
  chip->conversion = (uint16_t)(int16_t)c;
}

static bool on_connect(void *user_data, uint32_t address, bool connect) {
  chip_state_t *chip = (chip_state_t *)user_data;
  (void)address;
  (void)connect;
  chip->byte_index = 0;
  return attr_read(chip->attr_fault) != 5;  // fault 5: no acknowledge
}

static uint8_t on_read(void *user_data) {
  chip_state_t *chip = (chip_state_t *)user_data;
  const uint16_t reg = chip->pointer == 0 ? chip->conversion : chip->config;
  const uint8_t b = (chip->byte_index & 1u) == 0 ? (uint8_t)(reg >> 8) : (uint8_t)reg;
  chip->byte_index++;
  return b;
}

static bool on_write(void *user_data, uint8_t data) {
  chip_state_t *chip = (chip_state_t *)user_data;
  if (chip->byte_index == 0) {
    chip->pointer = data & 0x3u;
  } else if (chip->byte_index == 1) {
    chip->hi = data;
  } else if (chip->byte_index == 2 && chip->pointer == 1) {
    const uint16_t value = (uint16_t)((chip->hi << 8) | data);
    chip->config = value | 0x8000u;  // finished at once: OS reads 1
    if (value & 0x8000u) convert(chip);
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
  chip->attr_oil = attr_init_float("oilOhms", 243.0f);
  chip->attr_fuel = attr_init_float("fuelOhms", 136.0f);
  chip->attr_trans = attr_init_float("transOhms", 332.0f);
  chip->attr_fault = attr_init("fault", 0);
  chip->pointer = 0;
  chip->byte_index = 0;
  chip->hi = 0;
  chip->config = 0x8583u;  // power-on default
  chip->conversion = 0;
  const i2c_config_t i2c = {
      .user_data = chip,
      .address = 0x48,
      .scl = pin_init("SCL", INPUT),
      .sda = pin_init("SDA", INPUT),
      .connect = on_connect,
      .read = on_read,
      .write = on_write,
      .disconnect = on_disconnect,
  };
  i2c_init(&i2c);
}
