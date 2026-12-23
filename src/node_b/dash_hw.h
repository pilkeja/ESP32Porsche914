// dash_hw.h - Node B board hardware: TCA9554 I/O expander, the ST7701 round
// LCD on its RGB bus, backlight, GT911 touch and buzzer.
//
// The board bring-up uses it to light the screen, draw test pictures and
// read touches. The dash firmware (src/node_b/lvgl_port.*) copies LVGL's
// drawing into the same frame buffer with drawBitmap() and reads the touch
// with touchPoll().
//
// Every I2C access goes through the I2cBus wrapper (one mutex). Call the
// init functions from setup() only, in this order: expander, display,
// backlight, touch.
#pragma once

#include <stdint.h>

#include <selftest.h>

#include "../node_a/i2c_bus.h"

namespace dash_hw {

// RGB565 colours.
constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
  return static_cast<uint16_t>(((r & 0xF8u) << 8) | ((g & 0xFCu) << 3) | (b >> 3));
}
constexpr uint16_t kBlack = rgb565(0, 0, 0);
constexpr uint16_t kWhite = rgb565(255, 255, 255);
constexpr uint16_t kRed = rgb565(255, 0, 0);
constexpr uint16_t kGreen = rgb565(0, 255, 0);
constexpr uint16_t kBlue = rgb565(0, 0, 255);
constexpr uint16_t kYellow = rgb565(255, 220, 0);
constexpr uint16_t kDarkGrey = rgb565(40, 40, 40);
constexpr uint16_t kDarkGreen = rgb565(0, 70, 0);
constexpr uint16_t kDarkRed = rgb565(90, 0, 0);

// Print "  [PASS] name            detail" (the board_checks line style).
void printOutcome(selftest::Outcome o, const char* name, const char* fmt, ...)
    __attribute__((format(printf, 3, 4)));

// Which of the four I2C chips answer (expander, touch, RTC, IMU). Fails if
// any is missing: they are all soldered on the board.
selftest::Outcome checkI2cDevices(I2cBus& bus);

// TCA9554: every pin an output, LCD and touch out of reset, buzzer off.
bool expanderBegin(I2cBus& bus);
bool buzzer(I2cBus& bus, bool on);

// Reset the ST7701, send its set-up over the 3-wire link and start the RGB
// bus with a PSRAM frame buffer. The backlight stays off.
selftest::Outcome displayBegin(I2cBus& bus);
bool displayReady();

// Drawing straight into the frame buffer (coordinates clipped to 480x480).
void fill(uint16_t colour);
void fillRect(int x0, int y0, int x1, int y1, uint16_t colour);  // inclusive
void colourBars();  // red, green, blue, white bands, top to bottom
// Copy an RGB565 block (x1..x2, y1..y2 inclusive, rows packed) into the
// frame buffer. Returns false if the display is not running.
// Wake `task` (task notification) each time the panel starts a new picture,
// about 65 times a second. Call after displayBegin().
bool notifyOnVsync(TaskHandle_t task);
bool drawBitmap(int x1, int y1, int x2, int y2, const void* pixels);

// Backlight on GPIO 6, 0-100 %.
bool backlightBegin();
void backlight(uint8_t percent);

// GT911: reset (address 0x5D) and read its product ID.
selftest::Outcome touchBegin(I2cBus& bus);
// One touch point, if a finger is on the glass. False: no touch or no answer.
bool touchRead(I2cBus& bus, uint16_t& x, uint16_t& y);
// Poll the GT911. True when it had a new report: `pressed` says whether a
// finger is on the glass (then x, y are its first point). False: nothing
// new since the last poll (keep the previous state) or no answer.
bool touchPoll(I2cBus& bus, bool& pressed, uint16_t& x, uint16_t& y);

}  // namespace dash_hw
