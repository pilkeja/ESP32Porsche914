// pins.h - Node B (dash): every GPIO on the Waveshare ESP32-S3-Touch-LCD-2.8C.
//
// ESP32-S3 N16R8 like Node A, but almost every GPIO is wired on the board to
// the round LCD, its touch panel and the TF card. Pin numbers come from
// Waveshare's demo code and the board's pin table (docs/node_b_ui.md
// "Schematic check"). No pin numbers anywhere else in Node B code.
//
// Our own pins (CLAUDE.md Node B exception, approved 2026-12-14): CAN on
// GPIO 19/20 (the native USB pins, so the board is flashed and monitored only
// through its UART USB-C port). GPIO 0 was planned for the shift LEDs, but its
// 1 uF capacitor (C23) blocks the data signal: Node C drives the strip.
// Everything else in this file is fixed by the board wiring and is listed so
// nothing else is put on it.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace pins {

// ---------------------------------------------------------------------------
// Reserved on every ESP32-S3 N16R8 (as in src/node_a/pins.h): flash 26-32, Octal
// PSRAM 33-37, UART0 console 43/44. Strapping 0/3/45/46, USB 19/20 and the
// RGB LED pins 38/48 are taken by the board or by the Node B exception.
// ---------------------------------------------------------------------------
constexpr bool isFlashOrPsram(uint8_t g) { return g >= 26 && g <= 37; }
constexpr bool isConsole(uint8_t g) { return g == 43 || g == 44; }

// ---------------------------------------------------------------------------
// Node B's own pins (12-pin header). Exception to the reserved list.
// ---------------------------------------------------------------------------
constexpr uint8_t kCanTx = 19;    // header "D-": to the SN65HVD230 TXD
constexpr uint8_t kCanRx = 20;    // header "D+": from the SN65HVD230 RXD
constexpr uint8_t kBootButton = 0;  // header "IO0": the BOOT button and its capacitor, leave unwired

// ---------------------------------------------------------------------------
// Board wiring (fixed): I2C bus shared by the touch panel, the TCA9554 I/O
// expander, the PCF85063 RTC and the QMI8658 IMU. Also on the 12-pin header.
// ---------------------------------------------------------------------------
constexpr uint8_t kI2cSda = 15;
constexpr uint8_t kI2cScl = 7;
constexpr uint8_t kTouchInt = 16;  // GT911 interrupt (also picks its I2C address at reset)

// LCD: ST7701 set-up link (3-wire SPI, bit-banged at boot only; CS and reset
// are on the I/O expander) and the 16-bit RGB565 bus.
constexpr uint8_t kLcdSetupSda = 1;  // shared with the TF card CMD
constexpr uint8_t kLcdSetupScl = 2;  // shared with the TF card CLK
constexpr uint8_t kLcdBacklight = 6;
constexpr uint8_t kLcdHsync = 38;
constexpr uint8_t kLcdVsync = 39;
constexpr uint8_t kLcdDe = 40;
constexpr uint8_t kLcdPclk = 41;
// RGB565 data bus, D0..D15 = B0-B4, G0-G5, R0-R4.
constexpr uint8_t kLcdData[16] = {5, 45, 48, 47, 21,          // B0-B4
                                  14, 13, 12, 11, 10, 9,      // G0-G5
                                  46, 3, 8, 18, 17};          // R0-R4

constexpr uint8_t kSdD0 = 42;         // TF card (1-bit SD), CLK/CMD shared with the LCD set-up link
constexpr uint8_t kBatteryAdc = 4;    // Li-ion cell through a 1/3 divider (ADC1 channel 3)

// ---------------------------------------------------------------------------
// TCA9554 I/O expander outputs (bit n = EXIO n+1).
// ---------------------------------------------------------------------------
namespace exio {
constexpr uint8_t kLcdReset = 0;   // EXIO1, active low
constexpr uint8_t kTouchReset = 1; // EXIO2, active low
constexpr uint8_t kLcdCs = 2;      // EXIO3, active low
constexpr uint8_t kSdCs = 3;       // EXIO4, active low (SD D3)
constexpr uint8_t kBuzzer = 7;     // EXIO8, high = on
}  // namespace exio

// ---------------------------------------------------------------------------
// Bring-up self-test pin lists (bare board: UART USB-C plus a GPIO19-GPIO20
// jumper on the 12-pin header). GPIO 19/20 are tested by the jumper and the
// CAN loopback; GPIO 0 has the BOOT button's pull-up, so it is checked for
// reading high, not for its internal pulls.
// ---------------------------------------------------------------------------
constexpr uint8_t kBringUpGpioPins[] = {kCanTx, kCanRx, kBootButton};
constexpr uint8_t kBringUpAdcPins[] = {kBatteryAdc};

// ---------------------------------------------------------------------------
// Compile-time checks
// ---------------------------------------------------------------------------
constexpr bool contains(const uint8_t* list, size_t n, uint8_t g) {
  for (size_t i = 0; i < n; ++i) {
    if (list[i] == g) return true;
  }
  return false;
}

constexpr bool isAdc1(uint8_t g) { return g >= 1 && g <= 10; }  // ESP32-S3 ADC1 = GPIO 1-10

constexpr uint8_t kAllPins[] = {kCanTx,       kCanRx,       kBootButton,  kI2cSda,     kI2cScl,
                                kTouchInt,    kLcdSetupSda, kLcdSetupScl, kLcdBacklight,
                                kLcdHsync,    kLcdVsync,    kLcdDe,       kLcdPclk,    kSdD0,
                                kBatteryAdc,  kLcdData[0],  kLcdData[1],  kLcdData[2],
                                kLcdData[3],  kLcdData[4],  kLcdData[5],  kLcdData[6],
                                kLcdData[7],  kLcdData[8],  kLcdData[9],  kLcdData[10],
                                kLcdData[11], kLcdData[12], kLcdData[13], kLcdData[14],
                                kLcdData[15]};

constexpr bool allUsable(const uint8_t* list, size_t n) {
  for (size_t i = 0; i < n; ++i) {
    const uint8_t g = list[i];
    if (g > 48 || isFlashOrPsram(g) || isConsole(g)) return false;
    for (size_t j = i + 1; j < n; ++j) {
      if (list[j] == g) return false;
    }
  }
  return true;
}

static_assert(allUsable(kAllPins, sizeof(kAllPins)),
              "Node B: a pin is on flash/PSRAM/console, above GPIO 48, or used twice");
static_assert(kCanTx == 19 && kCanRx == 20, "Node B CAN must stay on the approved GPIO 19/20");
static_assert(kBootButton == 0, "GPIO 0 is the BOOT button");
static_assert(contains(kBringUpGpioPins, sizeof(kBringUpGpioPins), kCanTx) &&
                  contains(kBringUpGpioPins, sizeof(kBringUpGpioPins), kCanRx) &&
                  contains(kBringUpGpioPins, sizeof(kBringUpGpioPins), kBootButton),
              "Every Node B pin of our own must be in kBringUpGpioPins");
static_assert(isAdc1(kBatteryAdc) && contains(kBringUpAdcPins, sizeof(kBringUpAdcPins), kBatteryAdc),
              "Battery ADC must be ADC1 and in kBringUpAdcPins");

}  // namespace pins
