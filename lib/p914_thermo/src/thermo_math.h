// thermo_math.h - Pure maths for the Type-K thermocouple channels on Node A
// (CHT1, CHT2, EGT1), each read through a MAX31855K converter on SPI.
//
// Decodes the MAX31855's 32-bit word, spots chip faults (open probe, probe
// shorted to GND or to VCC) and bus faults (no chip answering), applies the
// NVS calibration, checks the plausible range, debounces faults and filters
// the value.
//
// Pure C++17: no Arduino or ESP-IDF headers, so it is unit tested on native.
#pragma once

#include <stdint.h>

#include <p914_can.h>

namespace thermo {

// ---------------------------------------------------------------------------
// MAX31855 32-bit read (MSB first):
//   D31..D18  thermocouple temperature, signed 14 bit, 0.25 C per bit
//   D17       reserved, always 0
//   D16       fault: set when any of D2..D0 is set
//   D15..D4   cold-junction (chip) temperature, signed 12 bit, 0.0625 C per bit
//   D3        reserved, always 0
//   D2 SCV    probe shorted to VCC
//   D1 SCG    probe shorted to GND
//   D0 OC     probe open (not connected or broken)
// ---------------------------------------------------------------------------
namespace max31855 {
constexpr uint32_t kFault = 1u << 16;
constexpr uint32_t kReserved = (1u << 17) | (1u << 3);
constexpr uint32_t kShortVcc = 1u << 2;
constexpr uint32_t kShortGnd = 1u << 1;
constexpr uint32_t kOpen = 1u << 0;
constexpr uint32_t kFaultBits = kShortVcc | kShortGnd | kOpen;
constexpr float kTcLsbC = 0.25f;
constexpr float kCjLsbC = 0.0625f;
constexpr float kTcMinC = -2048.0f;   // 14-bit range
constexpr float kTcMaxC = 2047.75f;
constexpr float kCjMinC = -128.0f;    // 12-bit range
constexpr float kCjMaxC = 127.9375f;
}  // namespace max31855

// Chip fault code, sent in the 0x1F0 thermocouple record (docs/can_map.md);
// the bits are defined once in lib/p914_can.
namespace chip_fault {
constexpr uint8_t kNone = 0;
constexpr uint8_t kOpen = p914::thermo_fault::kOpen;              // probe open
constexpr uint8_t kShortGnd = p914::thermo_fault::kShortGnd;      // probe shorted to GND
constexpr uint8_t kShortVcc = p914::thermo_fault::kShortVcc;      // probe shorted to VCC
constexpr uint8_t kNoResponse = p914::thermo_fault::kNoResponse;  // no valid SPI answer
constexpr uint8_t kColdJunction = p914::thermo_fault::kColdJunction;  // chip temp out of range
}  // namespace chip_fault

// The p914::fault bit for a chip fault code: open -> open circuit, short to
// GND or VCC -> short circuit, no response -> comm error, cold junction ->
// out of range. 0 for kNone.
uint8_t faultFlags(uint8_t chip_faults);

struct Decoded {
  bool valid = false;   // false: the word cannot come from a working MAX31855
  float tc_c = 0.0f;    // thermocouple temperature (meaningless if chip_faults != 0)
  float cj_c = 0.0f;    // cold-junction (chip) temperature
  uint8_t chip_faults = chip_fault::kNone;  // kOpen / kShortGnd / kShortVcc
};

// Decode one 32-bit read. Reserved bits set (e.g. 0xFFFFFFFF from a pulled-up
// MISO with no chip) or a fault flag that disagrees with the fault bits make
// the word invalid.
Decoded decodeMax31855(uint32_t raw);

// The word a MAX31855 would send for these values (tests and the Wokwi chip
// model). `chip_faults` uses chip_fault::kOpen/kShortGnd/kShortVcc.
uint32_t encodeMax31855(float tc_c, float cj_c, uint8_t chip_faults);

// The MAX31855's rated cold-junction range. Outside it the chip's own
// compensation is unreliable, so the reading is a fault.
constexpr float kColdJunctionMinC = -40.0f;
constexpr float kColdJunctionMaxC = 125.0f;

// An all-zero word is what a MISO line stuck low reads. A working chip only
// sends it at exactly 0 C on both the probe and the die; this many in a row
// (at 5 Hz, 5 s) is treated as no response.
constexpr uint16_t kZeroReadsForNoResponse = 25;

// Per-channel settings (src/node_a/config.h).
struct ChannelConfig {
  float valid_min;       // calibrated value outside [min, max] = out of range
  float valid_max;
  float ema_alpha;       // weight of the newest reading, (0, 1]
  uint8_t fault_debounce;  // bad reads in a row before a fault is reported (>= 1)
};

// Per-channel correction, kept in NVS: value = reading x scale + offset.
struct Calibration {
  float offset = 0.0f;  // deg C
  float scale = 1.0f;
};

constexpr float kCalScaleMin = 0.8f;
constexpr float kCalScaleMax = 1.2f;
constexpr float kCalOffsetMaxC = 50.0f;

// True if finite, scale within [kCalScaleMin, kCalScaleMax] and |offset| at
// most kCalOffsetMaxC.
bool calibrationValid(const Calibration& cal);

struct Result {
  // False while a bad read is being debounced: keep the previous value (the
  // signal store ages it out if this goes on too long).
  bool publish = true;
  float value = 0.0f;  // filtered deg C when OK; calibrated raw value or NaN for a fault
  float cj_c = 0.0f;   // cold-junction temperature, NaN if unknown
  p914::SignalState state = p914::SignalState::kStale;
  uint8_t faults = p914::fault::kNone;  // p914::fault bits, 0 when OK
  uint8_t chip_faults = chip_fault::kNone;  // what this read showed
};

// One channel's running state (debounce, filter, counters). Not thread-safe;
// one per channel.
class Processor {
 public:
  explicit Processor(const ChannelConfig& cfg) : cfg_(cfg) {}

  Result update(uint32_t raw, const Calibration& cal);

  // A failed SPI transfer (bus busy, timeout): counts as a bad read.
  Result updateNoResponse();

  // Forget the filter and the debounce (channel switched off).
  void reset();

  bool hasValue() const { return have_value_; }
  // Bad reads since boot (saturates at 0xFFFF), including ones that were
  // debounced away: a rising count with no fault points at EMI on the leads.
  uint16_t badReads() const { return bad_reads_; }

 private:
  Result bad(uint8_t faults, uint8_t chip_faults, float value, float cj_c);

  ChannelConfig cfg_;
  float filtered_ = 0.0f;
  bool have_value_ = false;
  uint8_t bad_streak_ = 0;
  uint16_t zero_streak_ = 0;
  uint16_t bad_reads_ = 0;
};

}  // namespace thermo
