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
// Analog 0-5 V senders (ADC1), each through a 10k/11k divider, Schottky clamp
// to 3.3 V and RC anti-alias filter (docs/architecture.md, electrical notes).
// ---------------------------------------------------------------------------
constexpr uint8_t kOilPressureIn = 1;
constexpr uint8_t kFuelPressureIn = 2;
constexpr uint8_t kAfrIn = 6;
constexpr uint8_t kMapIn = 7;
constexpr uint8_t kTpsIn = 8;

// ---------------------------------------------------------------------------
// Supply monitors (ADC1), divided down to the ADC range. Read as sensor
// channels (battery, 5 V sensor supply) and by the board check while their
// channel is installed.
// ---------------------------------------------------------------------------
constexpr uint8_t kBatterySense = 9;
constexpr uint8_t kSensorSupplySense = 10;

// ---------------------------------------------------------------------------
// Thermocouple SPI bus (SPI2 / FSPI), one MAX31855K per Type-K probe. The
// MAX31855 only sends, so the bus has no MOSI pin: the SPI driver is started
// without one, which frees GPIO 11 (the S3's default FSPI MOSI) for the fourth
// chip select. A part that needs MOSI (a MAX31856, say) cannot join this bus.
// The SD card gets its own bus on GPIO 39-42 (docs/architecture.md), so slow
// SD writes never delay a temperature read.
// ---------------------------------------------------------------------------
constexpr uint8_t kThermoSck = 12;
constexpr uint8_t kThermoMiso = 13;
constexpr uint8_t kCsCht1 = 14;
constexpr uint8_t kCsCht2 = 15;
constexpr uint8_t kCsEgt1 = 16;
constexpr uint8_t kCsEgt2 = 11;  // EGT cylinders 3&4 (was the unused MOSI pin)

// ---------------------------------------------------------------------------
// I2C bus (I2C0): ADS1115 16-bit ADC for the slow resistive senders (oil
// temperature, fuel level, AIN2 = their pull-up reference rail, AIN3 spare),
// and later a barometer or IMU. 3.3 V, with pull-ups on the ADS1115 board.
// ---------------------------------------------------------------------------
constexpr uint8_t kI2cSda = 17;
constexpr uint8_t kI2cScl = 18;

// ---------------------------------------------------------------------------
// SD card logger SPI bus (SPI3 / HSPI), its own bus so a slow card write never
// holds up the thermocouples. Bare 3.3 V microSD socket (no 5 V module with a
// level shifter). The socket's card-detect switch is not wired: a missing
// card shows up as a failed mount.
// ---------------------------------------------------------------------------
constexpr uint8_t kSdSck = 39;
constexpr uint8_t kSdMosi = 40;
constexpr uint8_t kSdMiso = 41;
constexpr uint8_t kSdCs = 42;

// ---------------------------------------------------------------------------
// Ignition sense: the switched ignition line (+12 V with the key on) through
// an optocoupler, output to this pin with a 10k pull-up to 3.3 V on the board:
// LOW = key on. Debounced in software (src/node_a/power_hold.*). The firmware also
// turns on the internal pull-up, so a bare bench board reads "key off".
// ---------------------------------------------------------------------------
constexpr uint8_t kIgnitionIn = 47;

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
// Every analog input: ADC1, not reserved, not shared with anything else.
constexpr uint8_t kAnalogPins[] = {kOilPressureIn, kFuelPressureIn, kAfrIn, kMapIn,
                                   kTpsIn,         kBatterySense,   kSensorSupplySense};
static_assert(listIsUsable(kAnalogPins, sizeof(kAnalogPins)),
              "Analog pins: reserved, LED, CAN or duplicate pin");
static_assert(allAdc1(kAnalogPins, sizeof(kAnalogPins)), "Analog pins must be ADC1 (GPIO 1-10)");

constexpr bool contains(const uint8_t* list, size_t n, uint8_t g) {
  for (size_t i = 0; i < n; ++i) {
    if (list[i] == g) return true;
  }
  return false;
}

constexpr bool allIn(const uint8_t* list, size_t n, const uint8_t* in, size_t in_n) {
  for (size_t i = 0; i < n; ++i) {
    if (!contains(in, in_n, list[i])) return false;
  }
  return true;
}
static_assert(!contains(kAnalogPins, sizeof(kAnalogPins), kRpmIn), "Analog pin clashes with RPM");
// Bring-up must test every analog input (CLAUDE.md: new GPIOs go in both lists).
static_assert(allIn(kAnalogPins, sizeof(kAnalogPins), kBringUpAdcPins, sizeof(kBringUpAdcPins)),
              "Every analog pin must be in kBringUpAdcPins");
static_assert(allIn(kAnalogPins, sizeof(kAnalogPins), kBringUpGpioPins, sizeof(kBringUpGpioPins)),
              "Every analog pin must be in kBringUpGpioPins");
static_assert(listIsUsable(kBringUpGpioPins, sizeof(kBringUpGpioPins)),
              "Bring-up GPIO list has a reserved, LED, CAN or duplicate pin");
static_assert(listIsUsable(kBringUpAdcPins, sizeof(kBringUpAdcPins)),
              "Bring-up ADC list has a reserved, LED, CAN or duplicate pin");
static_assert(allAdc1(kBringUpAdcPins, sizeof(kBringUpAdcPins)), "Bring-up ADC pins must be ADC1");

// Thermocouple bus: usable pins, no clash with analog, RPM or each other,
// and every one tested by bring-up.
constexpr uint8_t kThermoPins[] = {kThermoSck, kThermoMiso, kCsCht1, kCsCht2, kCsEgt1, kCsEgt2};
static_assert(listIsUsable(kThermoPins, sizeof(kThermoPins)),
              "Thermocouple pins: reserved, LED, CAN or duplicate pin");
static_assert(!contains(kThermoPins, sizeof(kThermoPins), kRpmIn), "Thermocouple pin clashes with RPM");
constexpr bool noneIn(const uint8_t* list, size_t n, const uint8_t* in, size_t in_n) {
  for (size_t i = 0; i < n; ++i) {
    if (contains(in, in_n, list[i])) return false;
  }
  return true;
}
static_assert(noneIn(kThermoPins, sizeof(kThermoPins), kAnalogPins, sizeof(kAnalogPins)),
              "Thermocouple pin clashes with an analog input");
static_assert(allIn(kThermoPins, sizeof(kThermoPins), kBringUpGpioPins, sizeof(kBringUpGpioPins)),
              "Every thermocouple pin must be in kBringUpGpioPins");

// I2C bus: usable pins, no clash with anything else, tested by bring-up.
constexpr uint8_t kI2cPins[] = {kI2cSda, kI2cScl};
static_assert(listIsUsable(kI2cPins, sizeof(kI2cPins)), "I2C pins: reserved, LED, CAN or duplicate pin");
static_assert(!contains(kI2cPins, sizeof(kI2cPins), kRpmIn), "I2C pin clashes with RPM");
static_assert(noneIn(kI2cPins, sizeof(kI2cPins), kAnalogPins, sizeof(kAnalogPins)),
              "I2C pin clashes with an analog input");
static_assert(noneIn(kI2cPins, sizeof(kI2cPins), kThermoPins, sizeof(kThermoPins)),
              "I2C pin clashes with the thermocouple bus");
static_assert(allIn(kI2cPins, sizeof(kI2cPins), kBringUpGpioPins, sizeof(kBringUpGpioPins)),
              "Every I2C pin must be in kBringUpGpioPins");

// SD card bus: usable pins, no clash with anything else, every one tested by
// bring-up.
constexpr uint8_t kSdPins[] = {kSdSck, kSdMosi, kSdMiso, kSdCs};
static_assert(listIsUsable(kSdPins, sizeof(kSdPins)), "SD pins: reserved, LED, CAN or duplicate pin");
static_assert(!contains(kSdPins, sizeof(kSdPins), kRpmIn), "SD pin clashes with RPM");
static_assert(noneIn(kSdPins, sizeof(kSdPins), kAnalogPins, sizeof(kAnalogPins)),
              "SD pin clashes with an analog input");
static_assert(noneIn(kSdPins, sizeof(kSdPins), kThermoPins, sizeof(kThermoPins)),
              "SD pin clashes with the thermocouple bus");
static_assert(noneIn(kSdPins, sizeof(kSdPins), kI2cPins, sizeof(kI2cPins)),
              "SD pin clashes with the I2C bus");
static_assert(allIn(kSdPins, sizeof(kSdPins), kBringUpGpioPins, sizeof(kBringUpGpioPins)),
              "Every SD pin must be in kBringUpGpioPins");

// Ignition sense: its own pin, tested by bring-up.
constexpr uint8_t kIgnitionPins[] = {kIgnitionIn};
static_assert(listIsUsable(kIgnitionPins, sizeof(kIgnitionPins)), "Ignition sense: reserved, LED or CAN pin");
static_assert(kIgnitionIn != kRpmIn, "Ignition sense clashes with RPM");
static_assert(!contains(kAnalogPins, sizeof(kAnalogPins), kIgnitionIn), "Ignition sense clashes with an analog input");
static_assert(!contains(kThermoPins, sizeof(kThermoPins), kIgnitionIn), "Ignition sense clashes with the thermocouple bus");
static_assert(!contains(kI2cPins, sizeof(kI2cPins), kIgnitionIn), "Ignition sense clashes with the I2C bus");
static_assert(!contains(kSdPins, sizeof(kSdPins), kIgnitionIn), "Ignition sense clashes with the SD bus");
static_assert(contains(kBringUpGpioPins, sizeof(kBringUpGpioPins), kIgnitionIn),
              "Ignition sense must be in kBringUpGpioPins");
// ---------------------------------------------------------------------------
// Node E: knock monitor. Same board (DevKitC-1 N16R8) and the same CAN pins;
// every pin below is one Node A also plans to use, so the bring-up firmware
// tests a Node E board unchanged. See docs/architecture.md "Node E".
//   TPIC8101 (5 V) through a 74HCT245 for SCK, SI, CS, INT/HOLD and XIN;
//   its SO through a 10k/20k divider to MISO.
// ---------------------------------------------------------------------------
namespace knock_node {
constexpr uint8_t kIgnitionIn = 21;  // spark pulse, same opto circuit as Node A's RPM input
constexpr uint8_t kSpiMosi = 11;     // TPIC8101 SI
constexpr uint8_t kSpiSck = 12;      // TPIC8101 SCLK
constexpr uint8_t kSpiMiso = 13;     // TPIC8101 SO
constexpr uint8_t kCs = 14;          // TPIC8101 CS
constexpr uint8_t kIntHold = 15;     // TPIC8101 INT/HOLD: high = listening window
constexpr uint8_t kChipClock = 16;   // TPIC8101 XIN, 8 MHz from LEDC

constexpr uint8_t kAll[] = {kIgnitionIn, kSpiMosi, kSpiSck, kSpiMiso, kCs, kIntHold, kChipClock};
static_assert(listIsUsable(kAll, sizeof(kAll)), "Node E pins: reserved, LED, CAN or duplicate pin");
static_assert(allIn(kAll, sizeof(kAll), kBringUpGpioPins, sizeof(kBringUpGpioPins)),
              "Every Node E pin must be tested by the bring-up firmware");
}  // namespace knock_node

// ---------------------------------------------------------------------------
// Node F: GPS (Beitian BN-220). Same board and CAN pins; both pins are also
// Node A pins, so the bring-up firmware tests a Node F board unchanged.
// See docs/node_f_gps.md "Pins".
// ---------------------------------------------------------------------------
namespace gps_node {
constexpr uint8_t kGpsRx = 17;  // UART1 RX <- BN-220 TX
constexpr uint8_t kGpsTx = 18;  // UART1 TX -> BN-220 RX (sends the UBX setup)

constexpr uint8_t kAll[] = {kGpsRx, kGpsTx};
static_assert(listIsUsable(kAll, sizeof(kAll)), "Node F pins: reserved, LED, CAN or duplicate pin");
static_assert(allIn(kAll, sizeof(kAll), kBringUpGpioPins, sizeof(kBringUpGpioPins)),
              "Every Node F pin must be tested by the bring-up firmware");
}  // namespace gps_node

}  // namespace pins
