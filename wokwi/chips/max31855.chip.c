// max31855.chip.c - Wokwi model of a MAX31855K thermocouple converter, for
// testing Node A's CHT and EGT channels in the simulator (Wokwi has no
// MAX31855 part). Built to max31855.chip.wasm; see README.md here.
//
// While CS is low the chip shifts out one 32-bit word on SO (SPI mode 0),
// in the same format as the real part (lib/p914_thermo/src/thermo_math.h):
//   D31..D18 probe temperature, 0.25 C/bit; D16 fault; D15..D4 chip
//   temperature, 0.0625 C/bit; D2 short to VCC, D1 short to GND, D0 open.
// Click the chip while the simulation runs to move its sliders:
//   Probe temperature (C), Chip temperature (C), and Fault:
//   0 none, 1 probe open, 2 probe shorted to GND, 3 probe shorted to VCC,
//   4 no answer (reads 0xFFFFFFFF, as a missing chip on a pulled-up MISO).
// SO is released (input) while CS is high, so several chips share one MISO.
//
// Not modelled: conversion time, the real chip's measurement errors and noise.
#include <wokwi-api.h>  // Wokwi chip API, vendored from wokwi/inverter-chip
#include <stdint.h>
#include <stdlib.h>

typedef struct {
  pin_t cs;
  pin_t so;
  spi_dev_t spi;
  uint32_t attr_temp;
  uint32_t attr_cj;
  uint32_t attr_fault;
  uint8_t buf[4];
} chip_state_t;

static uint32_t to_field(float value, float lsb, float lo, float hi, unsigned bits) {
  if (value < lo) value = lo;
  if (value > hi) value = hi;
  float scaled = value / lsb;
  int32_t counts = (int32_t)(scaled < 0.0f ? scaled - 0.5f : scaled + 0.5f);
  return (uint32_t)counts & ((1u << bits) - 1u);
}

static uint32_t make_word(chip_state_t *chip) {
  const uint32_t fault = attr_read(chip->attr_fault);
  if (fault >= 4) return 0xFFFFFFFFu;
  uint32_t w = to_field(attr_read_float(chip->attr_temp), 0.25f, -2048.0f, 2047.75f, 14) << 18;
  w |= to_field(attr_read_float(chip->attr_cj), 0.0625f, -128.0f, 127.9375f, 12) << 4;
  if (fault == 1) w |= 1u << 0;  // open
  if (fault == 2) w |= 1u << 1;  // short to GND
  if (fault == 3) w |= 1u << 2;  // short to VCC
  if (w & 0x7u) w |= 1u << 16;   // fault flag
  return w;
}

static void start_word(chip_state_t *chip) {
  const uint32_t w = make_word(chip);
  chip->buf[0] = (uint8_t)(w >> 24);
  chip->buf[1] = (uint8_t)(w >> 16);
  chip->buf[2] = (uint8_t)(w >> 8);
  chip->buf[3] = (uint8_t)w;
  pin_mode(chip->so, OUTPUT);
  spi_start(chip->spi, chip->buf, sizeof(chip->buf));
}

static void chip_cs_change(void *user_data, pin_t pin, uint32_t value) {
  chip_state_t *chip = (chip_state_t *)user_data;
  (void)pin;
  if (value == LOW) {
    start_word(chip);
  } else {
    spi_stop(chip->spi);
    pin_mode(chip->so, INPUT);  // release the shared MISO line
  }
}

static void chip_spi_done(void *user_data, uint8_t *buffer, uint32_t count) {
  chip_state_t *chip = (chip_state_t *)user_data;
  (void)buffer;
  (void)count;
  // The real chip keeps clocking out its word while CS stays low.
  if (pin_read(chip->cs) == LOW) start_word(chip);
}

void chip_init(void) {
  chip_state_t *chip = malloc(sizeof(chip_state_t));
  chip->attr_temp = attr_init_float("temperature", 25.0f);
  chip->attr_cj = attr_init_float("coldJunction", 25.0f);
  chip->attr_fault = attr_init("fault", 0);
  chip->cs = pin_init("CS", INPUT_PULLUP);
  chip->so = pin_init("SO", INPUT);
  const spi_config_t spi = {
      .sck = pin_init("SCK", INPUT),
      .mosi = NO_PIN,
      .miso = chip->so,
      .mode = 0,
      .done = chip_spi_done,
      .user_data = chip,
  };
  chip->spi = spi_init(&spi);
  const pin_watch_config_t watch = {
      .edge = BOTH,
      .pin_change = chip_cs_change,
      .user_data = chip,
  };
  pin_watch(chip->cs, &watch);
}
