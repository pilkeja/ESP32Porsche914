// pins.h - Node C: every GPIO used on the LILYGO T-SIM7080G V1.0.
//
// Target: ESP32-S3-WROOM-1 (16 MB flash, 8 MB Octal PSRAM), the same chip
// family as Nodes A, B and E. The pin plan, agreed with James on 2026-12-18,
// and its reasons are in docs/node_c.md ("Pin plan"). Never assign a GPIO
// from the reserved list below to a Node C function.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace pins {

// ---------------------------------------------------------------------------
// Reserved GPIOs on an ESP32-S3 with Octal PSRAM (do NOT use for Node C)
// ---------------------------------------------------------------------------
// GPIO 0, 3, 45, 46 : strapping pins
// GPIO 19 / 20      : native USB D- / D+
// GPIO 26-32        : SPI flash (internal to the module)
// GPIO 33-37        : Octal PSRAM (GPIO 35-37 are on the header but unusable)
// GPIO 43 / 44      : UART0 console (the labelled TXD / RXD and the 4-pin JST)
constexpr uint8_t kReserved[] = {
    0,  3,                       // strapping
    19, 20,                      // native USB
    26, 27, 28, 29, 30, 31, 32,  // SPI flash
    33, 34, 35, 36, 37,          // Octal PSRAM
    43, 44,                      // UART0 console
    45, 46,                      // strapping
};

constexpr bool isReserved(uint8_t gpio) {
  if (gpio > 48) return true;
  for (uint8_t r : kReserved) {
    if (r == gpio) return true;
  }
  return false;
}

// ADC1 = GPIO 1-10 (ADC2 is avoided: it is shared with the radio).
constexpr bool isAdc1(uint8_t gpio) { return gpio >= 1 && gpio <= 10; }

// ---------------------------------------------------------------------------
// Wired on the T-SIM7080G board. Bench-checked by James's probe on 2026-12-18:
// modem UART 4/5, power chip I2C 15/7, PWRKEY 41. The others are from the
// LILYGO README (not yet checked on the schematic). Listed so nothing else is
// put on them. GPIO 3 (RI) is a strapping pin that the board itself uses.
// ---------------------------------------------------------------------------
constexpr uint8_t kModemRx = 4;       // ESP32 RX <- modem TX (UART1)
constexpr uint8_t kModemTx = 5;       // ESP32 TX -> modem RX (UART1)
constexpr uint8_t kModemPwrKey = 41;  // modem power key
constexpr uint8_t kModemDtr = 42;     // modem sleep control
constexpr uint8_t kModemRi = 3;       // modem ring indicator (strapping pin)
constexpr uint8_t kPmuSda = 15;       // AXP2101 power chip, I2C data
constexpr uint8_t kPmuScl = 7;        // AXP2101 power chip, I2C clock
constexpr uint8_t kPmuIrq = 6;        // AXP2101 interrupt
constexpr uint8_t kSdClk = 38;        // microSD, unused for now (docs/node_c.md C16)
constexpr uint8_t kSdCmd = 39;
constexpr uint8_t kSdData = 40;

// Camera control bus (I2C): 2k pull-ups R12 and R14 to the AXP2101 rail ALDO2
// (LILYGO schematic V1.0, sheet 1), also with no camera fitted. Bring-up found
// GPIO 2 stuck high on 2026-12-24, so neither pin can be a sense input.
constexpr uint8_t kCamSda = 2;
constexpr uint8_t kCamScl = 1;

constexpr uint8_t kBoardPins[] = {kModemRx, kModemTx, kModemPwrKey, kModemDtr, kModemRi, kPmuSda,
                                  kPmuScl,  kPmuIrq,  kSdClk,       kSdCmd,    kSdData,
                                  kCamSda,  kCamScl};

// ---------------------------------------------------------------------------
// CAN / TWAI (SN65HVD230 transceiver, powered from the DC1 header pin, 3.3 V).
// Bench and Wokwi: jumper TX -> RX. 47 and 48 sit next to each other.
// ---------------------------------------------------------------------------
constexpr uint8_t kCanTx = 47;
constexpr uint8_t kCanRx = 48;

// ---------------------------------------------------------------------------
// Immobilizer (step 3). The relay drive pin has an external 10k pull-down so
// the relay stays off during reset and boot (docs/node_c.md).
// ---------------------------------------------------------------------------
constexpr uint8_t kRelayDrive = 17;     // opto + MOSFET low-side driver, high = relay on
constexpr uint8_t kRelayFeedback = 18;  // opto on the relay load side, external pull-up
constexpr uint8_t kIgnitionSense = 11;  // opto on switched ignition, external pull-up, low = key on
                                        // (an RTC pin: it can wake Node C from sleep)
constexpr uint8_t kReleaseButton = 21;  // hidden release button, internal pull-up, low = pressed
constexpr uint8_t kCar12vSense = 10;    // car 12 V through a ~47k/10k divider and clamp (ADC1)
constexpr uint8_t kStatusLed = 14;      // optional status LED (spare pin)

// ---------------------------------------------------------------------------
// Shift light strip data, to the 74AHCT125 level shifter (docs/node_c.md
// "Shift light"). Shared with the empty camera connector, like 8-14.
// ---------------------------------------------------------------------------
constexpr uint8_t kShiftLedData = 9;

constexpr uint8_t kNodePins[] = {kCanTx,         kCanRx,         kRelayDrive,  kRelayFeedback,
                                 kIgnitionSense, kReleaseButton, kCar12vSense, kStatusLed,
                                 kShiftLedData};

// ---------------------------------------------------------------------------
// Bring-up self-test (bare board: USB plus three jumpers, docs/node_c.md):
//   GPIO 47-48  CAN TX -> RX                    (CAN loopback check)
//   GPIO 17-18  relay drive -> relay feedback   (gpio check, jumper part)
//   GPIO 11-10  ignition pin -> 12 V ADC        (adc check)
// ---------------------------------------------------------------------------
// Pins with internal pulls, tested for working pulls and shorts to each
// other. CAN pins are left out (the jumper would look like a short), and so
// are the inputs of the jumpers (they are tested through the jumper).
constexpr uint8_t kBringUpGpioPins[] = {kRelayDrive, kIgnitionSense, kReleaseButton, kStatusLed,
                                        kShiftLedData};
// Jumper pairs {output, input}: the input must follow the output.
constexpr uint8_t kBringUpJumpers[][2] = {{kRelayDrive, kRelayFeedback},
                                          {kIgnitionSense, kCar12vSense}};
// ADC1 inputs, driven low and high through their jumper.
constexpr uint8_t kBringUpAdcPins[] = {kCar12vSense};

// ---------------------------------------------------------------------------
// Compile-time checks
// ---------------------------------------------------------------------------
constexpr bool contains(const uint8_t* list, size_t n, uint8_t g) {
  for (size_t i = 0; i < n; ++i) {
    if (list[i] == g) return true;
  }
  return false;
}

constexpr bool noneReserved(const uint8_t* list, size_t n) {
  for (size_t i = 0; i < n; ++i) {
    if (isReserved(list[i])) return false;
  }
  return true;
}

constexpr bool noDuplicates(const uint8_t* list, size_t n) {
  for (size_t i = 0; i < n; ++i) {
    for (size_t j = i + 1; j < n; ++j) {
      if (list[i] == list[j]) return false;
    }
  }
  return true;
}

constexpr bool noneIn(const uint8_t* list, size_t n, const uint8_t* in, size_t in_n) {
  for (size_t i = 0; i < n; ++i) {
    if (contains(in, in_n, list[i])) return false;
  }
  return true;
}

// The board wires 3 (RI, a strapping pin) itself, so the board list is not
// checked against the reserved list; Node C's own pins are.
static_assert(noneReserved(kNodePins, sizeof(kNodePins)), "A Node C pin is on the reserved list");
static_assert(noDuplicates(kBoardPins, sizeof(kBoardPins)), "Board pins must be unique");
static_assert(noDuplicates(kNodePins, sizeof(kNodePins)), "Node C pins must be unique");
static_assert(noneIn(kNodePins, sizeof(kNodePins), kBoardPins, sizeof(kBoardPins)),
              "A Node C pin is already wired on the T-SIM7080G board");
static_assert(isAdc1(kCar12vSense), "The 12 V monitor must be on ADC1");

// Bring-up must test every Node C pin: CAN through the loopback, the rest
// through the pull test, a jumper or both (CLAUDE.md: new GPIOs go in the
// bring-up lists).
constexpr bool inBringUp(uint8_t g) {
  if (g == kCanTx || g == kCanRx) return true;
  if (contains(kBringUpGpioPins, sizeof(kBringUpGpioPins), g)) return true;
  for (const auto& j : kBringUpJumpers) {
    if (j[0] == g || j[1] == g) return true;
  }
  return false;
}
constexpr bool allInBringUp(const uint8_t* list, size_t n) {
  for (size_t i = 0; i < n; ++i) {
    if (!inBringUp(list[i])) return false;
  }
  return true;
}
static_assert(allInBringUp(kNodePins, sizeof(kNodePins)), "Every Node C pin must be tested by bring-up");

constexpr bool pullTestable(const uint8_t* list, size_t n) {
  for (size_t i = 0; i < n; ++i) {
    if (list[i] == kCanTx || list[i] == kCanRx) return false;
  }
  return true;
}
static_assert(pullTestable(kBringUpGpioPins, sizeof(kBringUpGpioPins)),
              "Pull test list: no CAN pins");
static_assert(noDuplicates(kBringUpGpioPins, sizeof(kBringUpGpioPins)), "Pull test list has a duplicate");

constexpr bool jumpersValid() {
  for (const auto& j : kBringUpJumpers) {
    if (j[0] == j[1]) return false;
    if (contains(kBringUpGpioPins, sizeof(kBringUpGpioPins), j[1])) return false;
  }
  return true;
}
static_assert(jumpersValid(), "A jumper input must not be in the pull test");

constexpr bool adcPinsJumpered() {
  for (uint8_t a : kBringUpAdcPins) {
    bool found = false;
    for (const auto& j : kBringUpJumpers) found = found || j[1] == a;
    if (!found || !isAdc1(a)) return false;
  }
  return true;
}
static_assert(adcPinsJumpered(), "Every bring-up ADC pin must be ADC1 and the input of a jumper");

}  // namespace pins
