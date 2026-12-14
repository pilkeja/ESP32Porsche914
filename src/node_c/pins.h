// pins.h - Node C: every GPIO used on the LILYGO T-SIM7000G (v20200415).
//
// Target: ESP32-WROVER-B module, classic ESP32 (not the S3 of Nodes A and
// B). The pin plan and its reasons are in docs/node_c.md ("Pin plan").
// Never assign a GPIO from the reserved list below.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace pins {

// ---------------------------------------------------------------------------
// Reserved GPIOs on a classic ESP32 WROVER (do NOT use)
// ---------------------------------------------------------------------------
// GPIO 0, 5     : strapping pins, not used by the board
// GPIO 1 / 3    : UART0 TX/RX (USB serial console, flashing)
// GPIO 6-11     : SPI flash (internal to the module)
// GPIO 16 / 17  : PSRAM (WROVER modules)
// GPIO 20, 24, 28-31 and above 39 do not exist on the ESP32.
constexpr uint8_t kReserved[] = {
    0, 5,                     // strapping
    1, 3,                     // UART0 console
    6, 7, 8, 9, 10, 11,       // SPI flash
    16, 17,                   // PSRAM
    20, 24, 28, 29, 30, 31,   // not bonded out
};

constexpr bool isReserved(uint8_t gpio) {
  if (gpio > 39) return true;
  for (uint8_t r : kReserved) {
    if (r == gpio) return true;
  }
  return false;
}

// 34-39 are inputs only, with no internal pull-up or pull-down.
constexpr bool isInputOnly(uint8_t gpio) { return gpio >= 34 && gpio <= 39; }

// ADC1 = GPIO 32-39 (ADC2 is avoided: it is shared with the radio).
constexpr bool isAdc1(uint8_t gpio) { return gpio >= 32 && gpio <= 39; }

// ---------------------------------------------------------------------------
// Wired on the T-SIM7000G board (LILYGO README; check the schematic). Listed
// so nothing else is put on them. GPIO 2, 12 and 15 are strapping pins the
// board already uses.
// ---------------------------------------------------------------------------
constexpr uint8_t kModemPwrKey = 4;   // modem power key (through a transistor)
constexpr uint8_t kModemDtr = 25;     // modem sleep control
constexpr uint8_t kModemRx = 26;      // ESP32 RX <- modem TX (UART1)
constexpr uint8_t kModemTx = 27;      // ESP32 TX -> modem RX (UART1)
constexpr uint8_t kStatusLed = 12;    // blue LED; strapping pin, must stay low at reset
constexpr uint8_t kSdMiso = 2;        // microSD, unused for now (docs/node_c.md C16)
constexpr uint8_t kSdMosi = 15;
constexpr uint8_t kSdSck = 14;
constexpr uint8_t kSdCs = 13;
constexpr uint8_t kBoardBattAdc = 35;  // board 18650 divider, unused (no cell in the car)
constexpr uint8_t kSolarAdc = 36;      // solar input divider, unused

constexpr uint8_t kBoardPins[] = {kModemPwrKey, kModemDtr, kModemRx, kModemTx, kStatusLed,
                                  kSdMiso,      kSdMosi,   kSdSck,   kSdCs,    kBoardBattAdc,
                                  kSolarAdc};

// ---------------------------------------------------------------------------
// CAN / TWAI (SN65HVD230 transceiver). Bench and Wokwi: jumper TX -> RX.
// ---------------------------------------------------------------------------
constexpr uint8_t kCanTx = 22;
constexpr uint8_t kCanRx = 21;

// ---------------------------------------------------------------------------
// BN-220 GPS on UART2 (step 2). TX is needed to send the UBX setup.
// ---------------------------------------------------------------------------
constexpr uint8_t kGpsRx = 19;  // ESP32 RX <- BN-220 TX
constexpr uint8_t kGpsTx = 32;  // ESP32 TX -> BN-220 RX

// ---------------------------------------------------------------------------
// Immobilizer (step 3). The relay drive pin has an external 10k pull-down so
// the relay stays off during reset and boot (docs/node_c.md).
// ---------------------------------------------------------------------------
constexpr uint8_t kRelayDrive = 23;     // opto + MOSFET low-side driver, high = relay on
constexpr uint8_t kRelayFeedback = 34;  // opto on the relay load side, external pull-up
constexpr uint8_t kIgnitionSense = 33;  // opto on switched ignition, external pull-up, low = key on
constexpr uint8_t kReleaseButton = 18;  // hidden release button, internal pull-up, low = pressed
constexpr uint8_t kCar12vSense = 39;    // car 12 V through a ~47k/10k divider and clamp

constexpr uint8_t kNodePins[] = {kCanTx,         kCanRx,        kGpsRx,        kGpsTx,
                                 kRelayDrive,    kRelayFeedback, kIgnitionSense, kReleaseButton,
                                 kCar12vSense};

// ---------------------------------------------------------------------------
// Bring-up self-test (bare board: USB plus three jumpers, docs/node_c.md):
//   GPIO 21-22  CAN TX -> RX       (CAN loopback check)
//   GPIO 23-34  relay drive -> relay feedback   (gpio check, jumper part)
//   GPIO 32-39  GPS TX -> 12 V ADC              (adc check)
// ---------------------------------------------------------------------------
// Pins with internal pulls, tested for working pulls and shorts to each
// other. CAN pins are left out (the jumper would look like a short), and so
// are input-only pins (no pulls: they are tested through the jumpers).
constexpr uint8_t kBringUpGpioPins[] = {kGpsRx, kGpsTx, kRelayDrive, kIgnitionSense,
                                        kReleaseButton};
// Jumper pairs {output, input}: the input must follow the output.
constexpr uint8_t kBringUpJumpers[][2] = {{kRelayDrive, kRelayFeedback}, {kGpsTx, kCar12vSense}};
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

static_assert(noneReserved(kBoardPins, sizeof(kBoardPins)), "A board pin is on the reserved list");
static_assert(noneReserved(kNodePins, sizeof(kNodePins)), "A Node C pin is on the reserved list");
static_assert(noDuplicates(kBoardPins, sizeof(kBoardPins)), "Board pins must be unique");
static_assert(noDuplicates(kNodePins, sizeof(kNodePins)), "Node C pins must be unique");
static_assert(noneIn(kNodePins, sizeof(kNodePins), kBoardPins, sizeof(kBoardPins)),
              "A Node C pin is already wired on the T-SIM7000G board");

// Outputs must be able to drive; inputs without a pull need an external one.
static_assert(!isInputOnly(kCanTx) && !isInputOnly(kGpsTx) && !isInputOnly(kRelayDrive),
              "An output is on an input-only pin");
static_assert(!isInputOnly(kReleaseButton), "The release button relies on the internal pull-up");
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
    if (isInputOnly(list[i]) || list[i] == kCanTx || list[i] == kCanRx) return false;
  }
  return true;
}
static_assert(pullTestable(kBringUpGpioPins, sizeof(kBringUpGpioPins)),
              "Pull test list: no input-only or CAN pins");
static_assert(noDuplicates(kBringUpGpioPins, sizeof(kBringUpGpioPins)), "Pull test list has a duplicate");

constexpr bool jumpersValid() {
  for (const auto& j : kBringUpJumpers) {
    if (isInputOnly(j[0]) || j[0] == j[1]) return false;
    if (contains(kBringUpGpioPins, sizeof(kBringUpGpioPins), j[1])) return false;
  }
  return true;
}
static_assert(jumpersValid(), "Jumper outputs must drive and inputs must not be in the pull test");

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
