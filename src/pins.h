// pins.h - Single source of truth for every GPIO used by the node.
//
// Target: ESP32-S3-WROOM-1 N16R8 (16 MB QIO flash + 8 MB Octal PSRAM).
// Never assign a GPIO from the reserved list below to a peripheral.
#pragma once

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
// Compile-time sanity checks
// ---------------------------------------------------------------------------
static_assert(!isReserved(kCanTx), "CAN TX uses a reserved GPIO");
static_assert(!isReserved(kCanRx), "CAN RX uses a reserved GPIO");
static_assert(kCanTx != kCanRx, "CAN TX and RX must differ");
static_assert(kCanTx <= 48 && kCanRx <= 48, "ESP32-S3 has GPIO 0-48 only");

}  // namespace pins
