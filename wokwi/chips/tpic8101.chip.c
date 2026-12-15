// tpic8101.chip.c - Wokwi model of a TPIC8101 knock sensor interface, for
// testing Node E in the simulator (Wokwi has no TPIC8101 and cannot make
// engine vibration). Built to tpic8101.chip.wasm; see README.md here.
//
// What it does, like the real chip (lib/p914_knock/src/tpic8101.h):
//   - SPI mode 1, one command byte per chip select. The answer to a command
//     comes out during the next byte.
//   - 0x71 enters advanced mode; the next byte answers 0x8E.
//   - In advanced mode the answer to the prescaler command is integrator bits
//     D7-D0, and the answer to the channel command is D9-D8 in the top two bits.
//   - The channel command picks the sensor for the next window.
//   - While INT is high it "listens"; when INT falls it stores the result for
//     the sensor that was selected. SPI bytes are ignored while INT is high.
// The result is made from the sliders instead of a real signal:
//   (engine noise + knock on that bank) % of full scale (1023), +-4 % jitter.
// Fault slider: 1 = chip does not answer (SO never driven), 2 / 3 = sensor 1
// / 2 disconnected (its readings are near zero).
//
// Not modelled: the band-pass filter, gain and integrator time constant
// (accepted and ignored), the clock input, and anything about real engine
// noise. Those can only be tuned in the car.
#include <wokwi-api.h>  // Wokwi chip API, vendored from wokwi/inverter-chip
#include <stdint.h>
#include <stdlib.h>

typedef struct {
  pin_t cs;
  pin_t so;
  pin_t intpin;
  spi_dev_t spi;
  uint32_t attr_noise;
  uint32_t attr_knock1;
  uint32_t attr_knock2;
  uint32_t attr_fault;
  uint8_t buf;
  uint8_t reply;       // goes out during the next byte
  uint8_t channel;     // selected for the next window
  uint8_t window_ch;   // channel of the window in progress
  uint16_t result;     // last stored integrator value
  uint32_t rng;
  int advanced;
  int integrating;
} chip_state_t;

static uint32_t next_rand(chip_state_t *chip) {
  chip->rng = chip->rng * 1664525u + 1013904223u;
  return chip->rng >> 8;
}

static uint16_t make_result(chip_state_t *chip, uint8_t ch) {
  const uint32_t fault = attr_read(chip->attr_fault);
  if ((fault == 2 && ch == 0) || (fault == 3 && ch == 1)) return (uint16_t)(next_rand(chip) % 3u);
  float pct = attr_read_float(chip->attr_noise) +
              attr_read_float(ch == 0 ? chip->attr_knock1 : chip->attr_knock2);
  const float jitter = ((float)(next_rand(chip) % 801u) - 400.0f) / 10000.0f;  // +-4 %
  float v = pct / 100.0f * 1023.0f * (1.0f + jitter);
  if (v < 0.0f) v = 0.0f;
  if (v > 1023.0f) v = 1023.0f;
  return (uint16_t)(v + 0.5f);
}

static void handle_command(chip_state_t *chip, uint8_t cmd) {
  if (cmd == 0x71) {
    chip->advanced = 1;
    chip->reply = 0x8E;
  } else if ((cmd & 0xE0) == 0x40) {  // prescaler
    chip->reply = chip->advanced ? (uint8_t)(chip->result & 0xFF) : cmd;
  } else if ((cmd & 0xFE) == 0xE0) {  // channel select
    chip->channel = cmd & 0x01;
    chip->reply = chip->advanced ? (uint8_t)(((chip->result >> 8) & 0x03) << 6) : cmd;
  } else {  // band-pass, gain, integrator: accepted, not modelled
    chip->reply = cmd;
  }
}

static void chip_cs_change(void *user_data, pin_t pin, uint32_t value) {
  chip_state_t *chip = (chip_state_t *)user_data;
  (void)pin;
  if (value == LOW) {
    if (attr_read(chip->attr_fault) == 1 || chip->integrating) return;  // silent
    chip->buf = chip->reply;
    pin_mode(chip->so, OUTPUT);
    spi_start(chip->spi, &chip->buf, 1);
  } else {
    spi_stop(chip->spi);
    pin_mode(chip->so, INPUT);  // SO is high impedance while CS is high
  }
}

static void chip_spi_done(void *user_data, uint8_t *buffer, uint32_t count) {
  chip_state_t *chip = (chip_state_t *)user_data;
  if (count >= 1) handle_command(chip, buffer[0]);
}

static void chip_int_change(void *user_data, pin_t pin, uint32_t value) {
  chip_state_t *chip = (chip_state_t *)user_data;
  (void)pin;
  if (value == HIGH) {
    chip->integrating = 1;
    chip->window_ch = chip->channel;
  } else if (chip->integrating) {
    chip->integrating = 0;
    chip->result = make_result(chip, chip->window_ch);
  }
}

void chip_init(void) {
  chip_state_t *chip = malloc(sizeof(chip_state_t));
  chip->attr_noise = attr_init_float("noise", 20.0f);
  chip->attr_knock1 = attr_init_float("knock1", 0.0f);
  chip->attr_knock2 = attr_init_float("knock2", 0.0f);
  chip->attr_fault = attr_init("fault", 0);
  chip->buf = 0;
  chip->reply = 0;
  chip->channel = 0;
  chip->window_ch = 0;
  chip->result = 0;
  chip->rng = 12345u;
  chip->advanced = 0;
  chip->integrating = 0;
  chip->cs = pin_init("CS", INPUT_PULLUP);
  chip->so = pin_init("SO", INPUT);
  chip->intpin = pin_init("INT", INPUT_PULLDOWN);  // internal pull-down: default HOLD
  const spi_config_t spi = {
      .sck = pin_init("SCLK", INPUT),
      .mosi = pin_init("SI", INPUT),
      .miso = chip->so,
      .mode = 1,
      .done = chip_spi_done,
      .user_data = chip,
  };
  chip->spi = spi_init(&spi);
  const pin_watch_config_t cs_watch = {
      .edge = BOTH,
      .pin_change = chip_cs_change,
      .user_data = chip,
  };
  pin_watch(chip->cs, &cs_watch);
  const pin_watch_config_t int_watch = {
      .edge = BOTH,
      .pin_change = chip_int_change,
      .user_data = chip,
  };
  pin_watch(chip->intpin, &int_watch);
}
