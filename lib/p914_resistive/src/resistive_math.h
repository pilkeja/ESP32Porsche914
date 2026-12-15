// resistive_math.h - Pure maths for Node A's resistive senders (oil
// temperature, fuel level) read through the ADS1115 on I2C.
//
// Each sender is a variable resistor to ground (chassis). A pull-up resistor
// from a reference rail feeds it, so the sender voltage is a divider:
//   R_sender = R_pull x V_sender / (V_ref - V_sender)
// The ADS1115 measures V_ref as well, so the result does not depend on the
// exact rail voltage (ratiometric).
//
// The resistance becomes a value through a lookup table (ohms -> value),
// interpolated linearly, or linearly in log(ohms) for NTC temperature senders
// whose resistance falls roughly exponentially with temperature. Outside the
// table the end segment is extrapolated, so an overheating engine still reads
// hotter than the table's last point and can be flagged out of range.
//
// Also here: the ADS1115 register maths (config word, counts -> mV), so the
// driver only moves bytes.
//
// Pure C++17: no Arduino or ESP-IDF headers, so it is unit tested on native.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <p914_can.h>

namespace resistive {

// One point of a sender curve.
struct Point {
  float ohms;
  float value;
};

struct ChannelConfig {
  const Point* table;      // sorted by ohms, either direction of value
  size_t points;           // at least 2
  bool log_ohms;           // interpolate in log(ohms) (NTC senders)
  float pull_up_ohms;      // pull-up from the reference rail to the sender
  float open_above_ohms;   // sender ohms above this = open circuit (wire off)
  float short_below_ohms;  // sender ohms below this = short to ground (<= 0 = off,
                           // for senders that read 0 ohms in normal use)
  float valid_min;         // calibrated value outside [min, max] = out of range
  float valid_max;
  float clamp_min;  // a valid value is clamped into [min, max]
  float clamp_max;
  float ema_alpha;         // weight of the newest reading, (0, 1]
  uint8_t fault_debounce;  // bad reads in a row before a fault is reported (>= 1)
};

// A named sender curve the user can pick with the console (`sender`).
// `config` nullptr = an NTC described by R25 and B (beta model), built at
// run time from the saved R25/B with betaConfig().
struct Preset {
  const char* name;         // console name, e.g. "240-33"
  const char* description;  // one line for the console
  const ChannelConfig* config;
};

// Per-channel correction, kept in NVS: value = table(ohms) x scale + offset.
struct Calibration {
  float offset = 0.0f;
  float scale = 1.0f;
};

constexpr float kCalScaleMin = 0.5f;
constexpr float kCalScaleMax = 2.0f;
constexpr float kCalOffsetSpanFraction = 0.25f;  // |offset| <= 25 % of the table span

// Span of the table in value units (always positive).
float tableSpan(const ChannelConfig& cfg);

// True if `cal` is finite, scale within [kCalScaleMin, kCalScaleMax] and the
// offset within kCalOffsetSpanFraction of the table span.
bool calibrationValid(const Calibration& cal, const ChannelConfig& cfg);

// True if the table has at least 2 points, strictly rising ohms, and (for a
// log table) every point above 0 ohms.
bool tableValid(const ChannelConfig& cfg);

// Sender resistance from the divider. Returns +infinity when the sender
// voltage reaches the reference (open circuit) and NaN for inputs that are
// not finite or a reference that is not positive. A negative sender voltage
// (ground offset, noise) reads as 0 ohms.
float senderOhms(float sender_mv, float ref_mv, float pull_up_ohms);

// Value for a resistance, interpolated in the table and extrapolated from
// the end segments beyond it.
float tableValue(float ohms, const ChannelConfig& cfg);

// ---------------------------------------------------------------------------
// NTC thermistors described by the beta model, for a sender with no table:
//   R(T) = R25 x exp(B x (1/T - 1/298.15 K))
// R25 and B come from the thermistor's data sheet (B25/85 or similar).
// ---------------------------------------------------------------------------
constexpr float kBetaR25Min = 100.0f;
constexpr float kBetaR25Max = 100000.0f;
constexpr float kBetaBMin = 2000.0f;
constexpr float kBetaBMax = 6000.0f;

// True if R25 and B are finite and inside the limits above.
bool betaValid(float r25_ohms, float beta);

// Thermistor resistance at `temp_c`.
float betaOhms(float r25_ohms, float beta, float temp_c);

// Fill `out` with `n` (>= 2) points from `t_hi_c` down to `t_lo_c` in equal
// steps, so the ohms rise as the table requires. Returns false (and leaves
// `out` alone) for invalid parameters.
bool fillBetaTable(float r25_ohms, float beta, float t_lo_c, float t_hi_c, Point* out, size_t n);

// Points used by betaConfig(): -40 to 200 C in 20 C steps.
constexpr size_t kBetaPoints = 13;
constexpr float kBetaTableLoC = -40.0f;
constexpr float kBetaTableHiC = 200.0f;

// A full channel config for a beta-model NTC, with `base` supplying the
// pull-up, plausible range, filter and debounce. The table goes into `buf`
// (kBetaPoints, must outlive the config). Open circuit = over twice the
// -40 C resistance, short = under half the 200 C resistance. Returns false
// for invalid R25/B.
bool betaConfig(float r25_ohms, float beta, const ChannelConfig& base, Point* buf,
                ChannelConfig& out);

struct Result {
  float value = 0.0f;  // filtered value for OK, raw value for an out-of-range fault
  float ohms = 0.0f;   // sender resistance of this read (NaN if none)
  p914::SignalState state = p914::SignalState::kStale;
  uint8_t faults = p914::fault::kNone;
  // False while a bad read is being debounced: keep the previous value.
  bool publish = true;
};

// One channel's running state (debounce, filter). Not thread-safe; one per
// channel.
class Processor {
 public:
  explicit Processor(const ChannelConfig& cfg) : cfg_(cfg) {}

  // Use another sender (preset changed). Forgets the filter and debounce.
  void configure(const ChannelConfig& cfg) {
    cfg_ = cfg;
    reset();
  }

  // A good bus read: sender and reference voltages in mV.
  Result update(float sender_mv, float ref_mv, const Calibration& cal);

  // The converter did not answer, or the reference rail is out of range:
  // `fault_bits` (comm error, or out of range for the reference), debounced.
  Result updateBad(uint8_t fault_bits);

  // Forget the filter and the debounce (channel switched off).
  void reset() {
    have_value_ = false;
    bad_in_row_ = 0;
  }
  bool hasValue() const { return have_value_; }

 private:
  Result bad(Result r);

  ChannelConfig cfg_;
  float filtered_ = 0.0f;
  bool have_value_ = false;
  uint8_t bad_in_row_ = 0;
};

}  // namespace resistive

// ---------------------------------------------------------------------------
// ADS1115 16-bit ADC (I2C), single-shot, single-ended inputs.
// ---------------------------------------------------------------------------
namespace ads1115 {

constexpr uint8_t kRegConversion = 0x00;
constexpr uint8_t kRegConfig = 0x01;

// Programmable gain: full-scale range of the conversion.
enum class Pga : uint8_t {
  k6144mV = 0,
  k4096mV = 1,
  k2048mV = 2,
  k1024mV = 3,
  k512mV = 4,
  k256mV = 5,
};

// Data rate (samples per second).
enum class Rate : uint8_t {
  k8 = 0,
  k16 = 1,
  k32 = 2,
  k64 = 3,
  k128 = 4,
  k250 = 5,
  k475 = 6,
  k860 = 7,
};

constexpr uint16_t kConfigOs = 0x8000;        // write: start; read: 1 = idle (done)
constexpr uint16_t kConfigMuxMask = 0x7000;
constexpr uint16_t kConfigPgaMask = 0x0E00;
constexpr uint16_t kConfigModeSingle = 0x0100;
constexpr uint16_t kConfigCompDisable = 0x0003;  // comparator off, ALERT/RDY high-Z

// Config word that starts one single-shot conversion of AIN`input` (0-3)
// against GND.
uint16_t startWord(uint8_t input, Pga pga, Rate rate);

// True if a config register read back after a conversion shows it finished
// (OS = 1) on the input and gain that `start` asked for. A chip that reset
// or missed the start fails this check.
bool conversionDone(uint16_t config_readback, uint16_t start);

// Full-scale range in mV for a gain setting.
float fullScaleMv(Pga pga);

// Conversion register counts -> mV.
float countsToMv(int16_t counts, Pga pga);

// Conversion time in microseconds for a rate (one sample plus 10 % margin
// for the chip's oscillator tolerance).
uint32_t conversionUs(Rate rate);

}  // namespace ads1115
