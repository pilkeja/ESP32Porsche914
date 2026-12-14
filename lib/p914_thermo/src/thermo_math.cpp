#include "thermo_math.h"

#include <cmath>

namespace thermo {

namespace {

// Sign-extend the low `bits` bits of `v`.
int32_t signExtend(uint32_t v, unsigned bits) {
  const uint32_t m = 1u << (bits - 1);
  v &= (1u << bits) - 1u;
  return static_cast<int32_t>((v ^ m)) - static_cast<int32_t>(m);
}

uint32_t toField(float value, float lsb, float lo, float hi, unsigned bits) {
  if (!std::isfinite(value)) value = 0.0f;
  if (value < lo) value = lo;
  if (value > hi) value = hi;
  const int32_t counts = static_cast<int32_t>(std::lround(value / lsb));
  return static_cast<uint32_t>(counts) & ((1u << bits) - 1u);
}

}  // namespace

uint8_t faultFlags(uint8_t chip_faults) {
  if (chip_faults & chip_fault::kOpen) return p914::fault::kOpenCircuit;
  if (chip_faults & (chip_fault::kShortGnd | chip_fault::kShortVcc)) return p914::fault::kShortCircuit;
  if (chip_faults & chip_fault::kNoResponse) return p914::fault::kCommError;
  if (chip_faults & chip_fault::kColdJunction) return p914::fault::kOutOfRange;
  return p914::fault::kNone;
}

Decoded decodeMax31855(uint32_t raw) {
  Decoded d;
  const bool fault_flag = (raw & max31855::kFault) != 0;
  const bool fault_bits = (raw & max31855::kFaultBits) != 0;
  if ((raw & max31855::kReserved) != 0 || fault_flag != fault_bits) return d;
  d.valid = true;
  d.tc_c = static_cast<float>(signExtend(raw >> 18, 14)) * max31855::kTcLsbC;
  d.cj_c = static_cast<float>(signExtend(raw >> 4, 12)) * max31855::kCjLsbC;
  if (raw & max31855::kOpen) d.chip_faults |= chip_fault::kOpen;
  if (raw & max31855::kShortGnd) d.chip_faults |= chip_fault::kShortGnd;
  if (raw & max31855::kShortVcc) d.chip_faults |= chip_fault::kShortVcc;
  return d;
}

uint32_t encodeMax31855(float tc_c, float cj_c, uint8_t chip_faults) {
  uint32_t w = toField(tc_c, max31855::kTcLsbC, max31855::kTcMinC, max31855::kTcMaxC, 14) << 18;
  w |= toField(cj_c, max31855::kCjLsbC, max31855::kCjMinC, max31855::kCjMaxC, 12) << 4;
  if (chip_faults & chip_fault::kOpen) w |= max31855::kOpen;
  if (chip_faults & chip_fault::kShortGnd) w |= max31855::kShortGnd;
  if (chip_faults & chip_fault::kShortVcc) w |= max31855::kShortVcc;
  if (w & max31855::kFaultBits) w |= max31855::kFault;
  return w;
}

bool calibrationValid(const Calibration& cal) {
  if (!std::isfinite(cal.offset) || !std::isfinite(cal.scale)) return false;
  if (cal.scale < kCalScaleMin || cal.scale > kCalScaleMax) return false;
  return std::fabs(cal.offset) <= kCalOffsetMaxC;
}

void Processor::reset() {
  have_value_ = false;
  bad_streak_ = 0;
  zero_streak_ = 0;
}

Result Processor::bad(uint8_t faults, uint8_t chip_faults, float value, float cj_c) {
  if (bad_reads_ < 0xFFFFu) ++bad_reads_;
  if (bad_streak_ < 0xFFu) ++bad_streak_;
  Result r;
  r.chip_faults = chip_faults;
  r.cj_c = cj_c;
  const uint8_t debounce = cfg_.fault_debounce > 0 ? cfg_.fault_debounce : 1;
  if (bad_streak_ < debounce) {
    // Probably a spike (ignition noise on the leads): hold the last value.
    r.publish = false;
    r.state = have_value_ ? p914::SignalState::kOk : p914::SignalState::kStale;
    r.value = filtered_;
    return r;
  }
  have_value_ = false;  // a recovered probe reads its true value at once
  r.state = p914::SignalState::kFault;
  r.faults = faults;
  r.value = value;
  return r;
}

Result Processor::updateNoResponse() {
  return bad(faultFlags(chip_fault::kNoResponse), chip_fault::kNoResponse, NAN, NAN);
}

Result Processor::update(uint32_t raw, const Calibration& cal) {
  const Decoded d = decodeMax31855(raw);
  if (!d.valid) {
    zero_streak_ = 0;
    return updateNoResponse();
  }
  if (raw == 0) {
    if (zero_streak_ < 0xFFFFu) ++zero_streak_;
    if (zero_streak_ >= kZeroReadsForNoResponse) {
      // Stuck long enough to be a fault: skip the debounce.
      bad_streak_ = cfg_.fault_debounce;
      return updateNoResponse();
    }
  } else {
    zero_streak_ = 0;
  }

  if (d.chip_faults != chip_fault::kNone) {
    return bad(faultFlags(d.chip_faults), d.chip_faults, NAN, d.cj_c);
  }
  if (d.cj_c < kColdJunctionMinC || d.cj_c > kColdJunctionMaxC) {
    return bad(faultFlags(chip_fault::kColdJunction), chip_fault::kColdJunction, NAN, d.cj_c);
  }

  const Calibration c = calibrationValid(cal) ? cal : Calibration{};
  const float value = d.tc_c * c.scale + c.offset;
  if (value < cfg_.valid_min || value > cfg_.valid_max) {
    return bad(p914::fault::kOutOfRange, chip_fault::kNone, value, d.cj_c);
  }

  bad_streak_ = 0;
  if (!have_value_) {
    filtered_ = value;
    have_value_ = true;
  } else {
    filtered_ += cfg_.ema_alpha * (value - filtered_);
  }
  Result r;
  r.value = filtered_;
  r.cj_c = d.cj_c;
  r.state = p914::SignalState::kOk;
  return r;
}

}  // namespace thermo
