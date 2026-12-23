#include "dash_hw.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_rgb.h>
#include <esp_rom_sys.h>
#include <freertos/FreeRTOS.h>

#include "config.h"
#include "pins.h"

namespace dash_hw {

using selftest::Outcome;

namespace {

// TCA9554 registers.
constexpr uint8_t kRegOutput = 0x01;
constexpr uint8_t kRegConfig = 0x03;

// Power-on output state: every EXIO high (LCD and touch out of reset, LCD and
// SD chip selects idle) except the buzzer, which is off. Same as Waveshare's
// demo after its init.
constexpr uint8_t kExioIdle = static_cast<uint8_t>(0xFFu & ~(1u << pins::exio::kBuzzer));

uint8_t g_exio = kExioIdle;
esp_lcd_panel_handle_t g_panel = nullptr;
uint16_t* g_fb = nullptr;
bool g_backlight = false;
uint8_t g_touch_addr = 0;
TaskHandle_t g_vsync_task = nullptr;  // set once, before the callback is registered

bool ARDUINO_ISR_ATTR onVsyncIsr(esp_lcd_panel_handle_t, const esp_lcd_rgb_panel_event_data_t*,
                                 void*) {
  BaseType_t woken = pdFALSE;
  vTaskNotifyGiveFromISR(g_vsync_task, &woken);
  return woken == pdTRUE;
}

void wait(uint32_t ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }

bool exioSet(I2cBus& bus, uint8_t bit, bool high) {
  const uint8_t next = high ? static_cast<uint8_t>(g_exio | (1u << bit))
                            : static_cast<uint8_t>(g_exio & ~(1u << bit));
  if (!bus.writeReg8(cfg::kI2cAddrExpander, kRegOutput, next, cfg::kI2cLockMs)) return false;
  g_exio = next;
  return true;
}

// ---------------------------------------------------------------------------
// ST7701 set-up link: 3-wire SPI, 9 bits per word (D/C bit, then 8 bits MSB
// first), mode 0. Bit-banged: it runs once at boot, before any task, and the
// SPI peripheral cannot send 9-bit words. CS is on the expander.
// ---------------------------------------------------------------------------
void setupWord(bool data, uint8_t value) {
  const gpio_num_t sda = static_cast<gpio_num_t>(pins::kLcdSetupSda);
  const gpio_num_t scl = static_cast<gpio_num_t>(pins::kLcdSetupScl);
  const uint16_t word = static_cast<uint16_t>((data ? 0x100u : 0u) | value);
  for (int bit = 8; bit >= 0; --bit) {
    gpio_set_level(scl, 0);
    gpio_set_level(sda, (word >> bit) & 1u);
    esp_rom_delay_us(cfg::kLcdSetupHalfBitUs);
    gpio_set_level(scl, 1);
    esp_rom_delay_us(cfg::kLcdSetupHalfBitUs);
  }
  gpio_set_level(scl, 0);
}

struct PanelCmd {
  uint8_t cmd;
  uint8_t len;
  uint8_t data[16];
  uint16_t wait_ms;
};

// Waveshare's ST7701 set-up for this 2.8" round panel (demo "type 1").
constexpr PanelCmd kPanelInit[] = {
    {0xFF, 5, {0x77, 0x01, 0x00, 0x00, 0x13}, 0},
    {0xEF, 1, {0x08}, 0},
    {0xFF, 5, {0x77, 0x01, 0x00, 0x00, 0x10}, 0},
    {0xC0, 2, {0x3B, 0x00}, 0},
    {0xC1, 2, {0x10, 0x0C}, 0},
    {0xC2, 2, {0x07, 0x0A}, 0},
    {0xC7, 1, {0x00}, 0},
    {0xCC, 1, {0x10}, 0},
    {0xCD, 1, {0x08}, 0},
    {0xB0, 16, {0x05, 0x12, 0x98, 0x0E, 0x0F, 0x07, 0x07, 0x09, 0x09, 0x23, 0x05, 0x52, 0x0F,
                0x67, 0x2C, 0x11}, 0},
    {0xB1, 16, {0x0B, 0x11, 0x97, 0x0C, 0x12, 0x06, 0x06, 0x08, 0x08, 0x22, 0x03, 0x51, 0x11,
                0x66, 0x2B, 0x0F}, 0},
    {0xFF, 5, {0x77, 0x01, 0x00, 0x00, 0x11}, 0},
    {0xB0, 1, {0x5D}, 0},
    {0xB1, 1, {0x3E}, 0},
    {0xB2, 1, {0x81}, 0},
    {0xB3, 1, {0x80}, 0},
    {0xB5, 1, {0x4E}, 0},
    {0xB7, 1, {0x85}, 0},
    {0xB8, 1, {0x20}, 0},
    {0xC1, 1, {0x78}, 0},
    {0xC2, 1, {0x78}, 0},
    {0xD0, 1, {0x88}, 0},
    {0xE0, 3, {0x00, 0x00, 0x02}, 0},
    {0xE1, 11, {0x06, 0x30, 0x08, 0x30, 0x05, 0x30, 0x07, 0x30, 0x00, 0x33, 0x33}, 0},
    {0xE2, 12, {0x11, 0x11, 0x33, 0x33, 0xF4, 0x00, 0x00, 0x00, 0xF4, 0x00, 0x00, 0x00}, 0},
    {0xE3, 4, {0x00, 0x00, 0x11, 0x11}, 0},
    {0xE4, 2, {0x44, 0x44}, 0},
    {0xE5, 16, {0x0D, 0xF5, 0x30, 0xF0, 0x0F, 0xF7, 0x30, 0xF0, 0x09, 0xF1, 0x30, 0xF0, 0x0B,
                0xF3, 0x30, 0xF0}, 0},
    {0xE6, 4, {0x00, 0x00, 0x11, 0x11}, 0},
    {0xE7, 2, {0x44, 0x44}, 0},
    {0xE8, 16, {0x0C, 0xF4, 0x30, 0xF0, 0x0E, 0xF6, 0x30, 0xF0, 0x08, 0xF0, 0x30, 0xF0, 0x0A,
                0xF2, 0x30, 0xF0}, 0},
    {0xE9, 2, {0x36, 0x01}, 0},
    {0xEB, 7, {0x00, 0x01, 0xE4, 0xE4, 0x44, 0x88, 0x40}, 0},
    {0xED, 16, {0xFF, 0x10, 0xAF, 0x76, 0x54, 0x2B, 0xCF, 0xFF, 0xFF, 0xFC, 0xB2, 0x45, 0x67,
                0xFA, 0x01, 0xFF}, 0},
    {0xEF, 6, {0x08, 0x08, 0x08, 0x45, 0x3F, 0x54}, 0},
    {0xFF, 5, {0x77, 0x01, 0x00, 0x00, 0x00}, 0},
    {0x11, 0, {}, 120},  // sleep out
    {0x3A, 1, {0x66}, 0},
    {0x36, 1, {0x00}, 0},
    {0x35, 1, {0x00}, 0},
    {0x29, 0, {}, 0},  // display on
};

void sendPanelInit() {
  const gpio_num_t sda = static_cast<gpio_num_t>(pins::kLcdSetupSda);
  const gpio_num_t scl = static_cast<gpio_num_t>(pins::kLcdSetupScl);
  gpio_reset_pin(sda);
  gpio_reset_pin(scl);
  gpio_set_direction(sda, GPIO_MODE_OUTPUT);
  gpio_set_direction(scl, GPIO_MODE_OUTPUT);
  gpio_set_level(scl, 0);
  for (const PanelCmd& c : kPanelInit) {
    setupWord(false, c.cmd);
    for (uint8_t i = 0; i < c.len; ++i) setupWord(true, c.data[i]);
    if (c.wait_ms > 0) wait(c.wait_ms);
  }
  // Leave GPIO 1/2 to the TF card.
  gpio_reset_pin(sda);
  gpio_reset_pin(scl);
}

}  // namespace

void printOutcome(Outcome o, const char* name, const char* fmt, ...) {
  char detail[160];
  va_list args;
  va_start(args, fmt);
  vsnprintf(detail, sizeof(detail), fmt, args);
  va_end(args);
  Serial.printf("  [%s] %-15s %s\r\n", selftest::outcomeName(o), name, detail);
}

// ---------------------------------------------------------------------------
// I2C chips
// ---------------------------------------------------------------------------
Outcome checkI2cDevices(I2cBus& bus) {
  const bool exp = bus.probe(cfg::kI2cAddrExpander, cfg::kI2cLockMs);
  const bool tp = bus.probe(cfg::kI2cAddrTouch, cfg::kI2cLockMs) ||
                  bus.probe(cfg::kI2cAddrTouchAlt, cfg::kI2cLockMs);
  const bool rtc = bus.probe(cfg::kI2cAddrRtc, cfg::kI2cLockMs);
  const bool imu = bus.probe(cfg::kI2cAddrImu, cfg::kI2cLockMs) ||
                   bus.probe(cfg::kI2cAddrImuAlt, cfg::kI2cLockMs);
  const Outcome o = (exp && tp && rtc && imu) ? Outcome::kPass : Outcome::kFail;
  printOutcome(o, "i2c_chips", "expander 0x20 %s, touch %s, RTC 0x51 %s, IMU %s",
               exp ? "ok" : "MISSING", tp ? "ok" : "MISSING", rtc ? "ok" : "MISSING",
               imu ? "ok" : "MISSING");
  return o;
}

bool expanderBegin(I2cBus& bus) {
  // Outputs first, then the direction, so no pin glitches low.
  g_exio = kExioIdle;
  return bus.writeReg8(cfg::kI2cAddrExpander, kRegOutput, g_exio, cfg::kI2cLockMs) &&
         bus.writeReg8(cfg::kI2cAddrExpander, kRegConfig, 0x00, cfg::kI2cLockMs);
}

bool buzzer(I2cBus& bus, bool on) { return exioSet(bus, pins::exio::kBuzzer, on); }

// ---------------------------------------------------------------------------
// Display
// ---------------------------------------------------------------------------
Outcome displayBegin(I2cBus& bus) {
  // Hardware reset, then the set-up sequence with CS held low.
  bool ok = exioSet(bus, pins::exio::kLcdReset, false);
  wait(cfg::kLcdResetMs);
  ok = exioSet(bus, pins::exio::kLcdReset, true) && ok;
  wait(cfg::kLcdResetWaitMs);
  ok = exioSet(bus, pins::exio::kLcdCs, false) && ok;
  if (!ok) {
    printOutcome(Outcome::kFail, "display", "I/O expander did not take the LCD reset/CS");
    return Outcome::kFail;
  }
  sendPanelInit();
  exioSet(bus, pins::exio::kLcdCs, true);

  esp_lcd_rgb_panel_config_t c = {};
  c.clk_src = LCD_CLK_SRC_DEFAULT;
  c.timings.pclk_hz = cfg::kLcdPclkHz;
  c.timings.h_res = cfg::kLcdWidth;
  c.timings.v_res = cfg::kLcdHeight;
  c.timings.hsync_pulse_width = cfg::kLcdHsyncPulse;
  c.timings.hsync_back_porch = cfg::kLcdHsyncBackPorch;
  c.timings.hsync_front_porch = cfg::kLcdHsyncFrontPorch;
  c.timings.vsync_pulse_width = cfg::kLcdVsyncPulse;
  c.timings.vsync_back_porch = cfg::kLcdVsyncBackPorch;
  c.timings.vsync_front_porch = cfg::kLcdVsyncFrontPorch;
  c.data_width = 16;
  c.in_color_format = LCD_COLOR_FMT_RGB565;
  c.num_fbs = 1;
  c.bounce_buffer_size_px = cfg::kLcdBounceLines * cfg::kLcdWidth;
  c.hsync_gpio_num = static_cast<gpio_num_t>(pins::kLcdHsync);
  c.vsync_gpio_num = static_cast<gpio_num_t>(pins::kLcdVsync);
  c.de_gpio_num = static_cast<gpio_num_t>(pins::kLcdDe);
  c.pclk_gpio_num = static_cast<gpio_num_t>(pins::kLcdPclk);
  c.disp_gpio_num = GPIO_NUM_NC;
  for (size_t i = 0; i < 16; ++i) c.data_gpio_nums[i] = static_cast<gpio_num_t>(pins::kLcdData[i]);
  c.flags.fb_in_psram = 1;

  esp_err_t err = esp_lcd_new_rgb_panel(&c, &g_panel);
  if (err == ESP_OK) err = esp_lcd_panel_reset(g_panel);
  if (err == ESP_OK) err = esp_lcd_panel_init(g_panel);
  void* fb = nullptr;
  if (err == ESP_OK) err = esp_lcd_rgb_panel_get_frame_buffer(g_panel, 1, &fb);
  if (err != ESP_OK || fb == nullptr) {
    printOutcome(Outcome::kFail, "display", "RGB panel start: %s", esp_err_to_name(err));
    g_fb = nullptr;
    return Outcome::kFail;
  }
  g_fb = static_cast<uint16_t*>(fb);
  fill(kBlack);
  printOutcome(Outcome::kPass, "display", "ST7701 set up, %ux%u RGB565 at %lu MHz, frame buffer in PSRAM",
               cfg::kLcdWidth, cfg::kLcdHeight,
               static_cast<unsigned long>(cfg::kLcdPclkHz / 1000000u));
  return Outcome::kPass;
}

bool displayReady() { return g_fb != nullptr; }

void fillRect(int x0, int y0, int x1, int y1, uint16_t colour) {
  if (g_fb == nullptr) return;
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 >= cfg::kLcdWidth) x1 = cfg::kLcdWidth - 1;
  if (y1 >= cfg::kLcdHeight) y1 = cfg::kLcdHeight - 1;
  for (int y = y0; y <= y1; ++y) {
    uint16_t* row = g_fb + static_cast<size_t>(y) * cfg::kLcdWidth;
    for (int x = x0; x <= x1; ++x) row[x] = colour;
  }
}

void fill(uint16_t colour) { fillRect(0, 0, cfg::kLcdWidth - 1, cfg::kLcdHeight - 1, colour); }

bool notifyOnVsync(TaskHandle_t task) {
  if (g_panel == nullptr || task == nullptr) return false;
  g_vsync_task = task;
  esp_lcd_rgb_panel_event_callbacks_t callbacks = {};
  callbacks.on_vsync = onVsyncIsr;
  return esp_lcd_rgb_panel_register_event_callbacks(g_panel, &callbacks, nullptr) == ESP_OK;
}

bool drawBitmap(int x1, int y1, int x2, int y2, const void* pixels) {
  if (g_panel == nullptr) return false;
  // esp_lcd takes the end coordinates exclusive.
  return esp_lcd_panel_draw_bitmap(g_panel, x1, y1, x2 + 1, y2 + 1, pixels) == ESP_OK;
}

void colourBars() {
  constexpr uint16_t kBars[] = {kRed, kGreen, kBlue, kWhite};
  constexpr int kBand = cfg::kLcdHeight / 4;
  for (int i = 0; i < 4; ++i) fillRect(0, i * kBand, cfg::kLcdWidth - 1, (i + 1) * kBand - 1, kBars[i]);
}

// ---------------------------------------------------------------------------
// Backlight
// ---------------------------------------------------------------------------
bool backlightBegin() {
  g_backlight = ledcAttach(pins::kLcdBacklight, cfg::kBacklightPwmHz, cfg::kBacklightPwmBits);
  if (g_backlight) backlight(0);
  return g_backlight;
}

void backlight(uint8_t percent) {
  if (!g_backlight) return;
  if (percent > 100) percent = 100;
  const uint32_t full = 1u << cfg::kBacklightPwmBits;  // ledcWrite: 2^bits = fully on
  ledcWrite(pins::kLcdBacklight, full * percent / 100u);
}

// ---------------------------------------------------------------------------
// Touch (GT911)
// ---------------------------------------------------------------------------
Outcome touchBegin(I2cBus& bus) {
  // INT low while reset is released selects address 0x5D.
  const gpio_num_t int_pin = static_cast<gpio_num_t>(pins::kTouchInt);
  gpio_reset_pin(int_pin);
  gpio_set_direction(int_pin, GPIO_MODE_OUTPUT);
  gpio_set_level(int_pin, 0);
  bool ok = exioSet(bus, pins::exio::kTouchReset, false);
  wait(20);
  ok = exioSet(bus, pins::exio::kTouchReset, true) && ok;
  wait(60);
  gpio_set_direction(int_pin, GPIO_MODE_INPUT);
  wait(50);

  g_touch_addr = 0;
  if (bus.probe(cfg::kI2cAddrTouch, cfg::kI2cLockMs)) {
    g_touch_addr = cfg::kI2cAddrTouch;
  } else if (bus.probe(cfg::kI2cAddrTouchAlt, cfg::kI2cLockMs)) {
    g_touch_addr = cfg::kI2cAddrTouchAlt;
  }
  char id[5] = {};
  const uint8_t reg[2] = {0x81, 0x40};  // product ID, 4 ASCII bytes
  const bool read = g_touch_addr != 0 &&
                    bus.writeRead(g_touch_addr, reg, sizeof(reg),
                                  reinterpret_cast<uint8_t*>(id), 4, cfg::kI2cLockMs);
  const bool is_gt911 = read && strncmp(id, "911", 3) == 0;
  const Outcome o = (ok && is_gt911) ? Outcome::kPass : Outcome::kFail;
  printOutcome(o, "touch", "GT911 at 0x%02X, product ID \"%s\"%s", g_touch_addr,
               read ? id : "?", o == Outcome::kFail ? " - touch controller not answering" : "");
  if (!is_gt911) g_touch_addr = 0;
  return o;
}

bool touchPoll(I2cBus& bus, bool& pressed, uint16_t& x, uint16_t& y) {
  if (g_touch_addr == 0) return false;
  const uint8_t status_reg[2] = {0x81, 0x4E};
  uint8_t status = 0;
  if (!bus.writeRead(g_touch_addr, status_reg, sizeof(status_reg), &status, 1, cfg::kI2cLockMs)) {
    return false;
  }
  if ((status & 0x80u) == 0) return false;  // no new data
  pressed = false;
  if ((status & 0x0Fu) > 0) {
    const uint8_t point_reg[2] = {0x81, 0x50};  // first point: x lo, x hi, y lo, y hi
    uint8_t p[4] = {};
    if (bus.writeRead(g_touch_addr, point_reg, sizeof(point_reg), p, sizeof(p), cfg::kI2cLockMs)) {
      x = static_cast<uint16_t>(p[0] | (p[1] << 8));
      y = static_cast<uint16_t>(p[2] | (p[3] << 8));
      pressed = true;
    }
  }
  const uint8_t clear[3] = {0x81, 0x4E, 0x00};  // hand the buffer back to the GT911
  bus.write(g_touch_addr, clear, sizeof(clear), cfg::kI2cLockMs);
  return true;
}

bool touchRead(I2cBus& bus, uint16_t& x, uint16_t& y) {
  bool pressed = false;
  return touchPoll(bus, pressed, x, y) && pressed;
}

}  // namespace dash_hw
