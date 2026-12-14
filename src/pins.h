// pins.h - Single source of truth for every GPIO used by the node.
//
// Target: ESP32-S3-WROOM-1 N16R8 (16 MB QIO flash + 8 MB Octal PSRAM).
// Never assign a GPIO from the reserved list below to a peripheral.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace pins {

// ---------------------------------------------------------------------------
// Reserved GPIOs (do NOT use)
// ---------------------------------------------------------------------------
// GPIO 19/20 : native USB D-/D+ (USB-OTG / USB-Serial-JTAG)
// GPIO 26-32 : SPI flash (internal to module)
// GPIO 33-37 : Octal PSRAM data lines (N16R8 / R8 variants)
// GPIO 43/44 : UART0 TX/RX (Serial console / bootloader)
// GPIO 0,3,45,46 : strapping pins
constexpr uint8_t kReserved[] = {
    0,  3,                       // strapping
    19, 20,                      // native USB
    26, 27, 28, 29, 30, 31, 32,  // SPI flash
    33, 34, 35, 36, 37,          // Octal PSRAM
    43, 44,                      // UART0 console
    45, 46,                      // strapping
};

constexpr bool isReserved(uint8_t gpio) {
  for (uint8_t r : kReserved) {
    if (r == gpio) return true;
  }
  return false;
}

// ---------------------------------------------------------------------------
// CAN / TWAI  (to SN65HVD230 / TJA1051 transceiver on real hardware)
// For the bench/Wokwi loopback test, jumper TX -> RX directly.
// ---------------------------------------------------------------------------
constexpr uint8_t kCanTx = 4;
constexpr uint8_t kCanRx = 5;

// ---------------------------------------------------------------------------
// RPM input: conditioned 3.3 V logic pulse, one rising edge per ignition event
// (coil negative or PerTronix output -> optocoupler -> Schmitt trigger).
// Digital only, so every ADC1 pin stays free for analog senders.
// ---------------------------------------------------------------------------
constexpr uint8_t kRpmIn = 21;

// ---------------------------------------------------------------------------
// Supply monitors (ADC1), divided down to the ADC range. Read by the board
// check once cfg::kSupplyMonitorFitted is true.
// ---------------------------------------------------------------------------
constexpr uint8_t kBatterySense = 9;
constexpr uint8_t kSensorSupplySense = 10;

// ---------------------------------------------------------------------------
// Bring-up self-test pin lists (bare board, nothing fitted but USB and the
// GPIO4-GPIO5 CAN jumper). CAN TX/RX are left out: the CAN loopback check
// tests them, and the jumper would look like a short.
// ---------------------------------------------------------------------------
// Every planned GPIO from docs/architecture.md, tested for working internal
// pulls and for shorts to each other.
constexpr uint8_t kBringUpGpioPins[] = {
    1, 2, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 21, 39, 40, 41, 42, 47,
};
// ADC1 inputs, read with the pull-down and then the pull-up enabled.
constexpr uint8_t kBringUpAdcPins[] = {1, 2, 6, 7, 8, 9, 10};

constexpr bool listIsUsable(const uint8_t* list, size_t n) {
  for (size_t i = 0; i < n; ++i) {
    const uint8_t g = list[i];
    if (isReserved(g) || g > 48 || g == 38 || g == 48 || g == kCanTx || g == kCanRx) return false;
    for (size_t j = i + 1; j < n; ++j) {
      if (list[j] == g) return false;
    }
  }
  return true;
}

constexpr bool isAdc1(uint8_t g) { return g >= 1 && g <= 10; }  // ESP32-S3 ADC1 = GPIO 1-10

constexpr bool allAdc1(const uint8_t* list, size_t n) {
  for (size_t i = 0; i < n; ++i) {
    if (!isAdc1(list[i])) return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
// Compile-time sanity checks
// ---------------------------------------------------------------------------
static_assert(!isReserved(kCanTx), "CAN TX uses a reserved GPIO");
static_assert(!isReserved(kCanRx), "CAN RX uses a reserved GPIO");
static_assert(kCanTx != kCanRx, "CAN TX and RX must differ");
static_assert(kCanTx <= 48 && kCanRx <= 48, "ESP32-S3 has GPIO 0-48 only");
static_assert(!isReserved(kRpmIn), "RPM input uses a reserved GPIO");
static_assert(kRpmIn != kCanTx && kRpmIn != kCanRx, "RPM input clashes with CAN");
static_assert(kRpmIn != 38 && kRpmIn != 48, "RPM input on the on-board RGB LED pin");
static_assert(kRpmIn <= 48, "ESP32-S3 has GPIO 0-48 only");

static_assert(!isReserved(kBatterySense) && isAdc1(kBatterySense), "Battery sense must be ADC1");
static_assert(!isReserved(kSensorSupplySense) && isAdc1(kSensorSupplySense),
              "5 V supply sense must be ADC1");
static_assert(kBatterySense != kSensorSupplySense, "Supply sense pins must differ");
static_assert(kBatterySense != kRpmIn && kSensorSupplySense != kRpmIn, "Supply sense clashes with RPM");
static_assert(kBatterySense != kCanTx && kBatterySense != kCanRx, "Battery sense clashes with CAN");
static_assert(kSensorSupplySense != kCanTx && kSensorSupplySense != kCanRx,
              "5 V supply sense clashes with CAN");
static_assert(listIsUsable(kBringUpGpioPins, sizeof(kBringUpGpioPins)),
              "Bring-up GPIO list has a reserved, LED, CAN or duplicate pin");
static_assert(listIsUsable(kBringUpAdcPins, sizeof(kBringUpAdcPins)),
              "Bring-up ADC list has a reserved, LED, CAN or duplicate pin");
static_assert(allAdc1(kBringUpAdcPins, sizeof(kBringUpAdcPins)), "Bring-up ADC pins must be ADC1");

}  // namespace pins
