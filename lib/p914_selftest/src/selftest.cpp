#include "selftest.h"

namespace selftest {

namespace {

bool isSingleBit(uint16_t v) { return v != 0 && (v & (v - 1u)) == 0; }

size_t popcount16(uint16_t v) {
  size_t n = 0;
  for (; v != 0; v = static_cast<uint16_t>(v & (v - 1u))) ++n;
  return n;
}

}  // namespace

const char* outcomeName(Outcome o) {
  switch (o) {
    case Outcome::kPass: return "PASS";
    case Outcome::kWarn: return "WARN";
    case Outcome::kFail: return "FAIL";
    case Outcome::kSkip: return "SKIP";
  }
  return "?";
}

const char* checkName(uint16_t check_bit) {
  namespace bc = p914::board_check;
  switch (check_bit) {
    case bc::kChip: return "chip";
    case bc::kFlashSize: return "flash_size";
    case bc::kFlashRw: return "flash_rw";
    case bc::kPsramSize: return "psram_size";
    case bc::kPsramRw: return "psram_rw";
    case bc::kInternalRam: return "internal_ram";
    case bc::kEfuse: return "efuse";
    case bc::kNvs: return "nvs";
    case bc::kGpio: return "gpio";
    case bc::kAdc: return "adc";
    case bc::kCanLoopback: return "can_loopback";
    case bc::kCanBus: return "can_bus";
    case bc::kSupply5v: return "supply_5v";
    case bc::kSupplyBatt: return "supply_batt";
    case bc::kResetHistory: return "reset_history";
    case bc::kBringUpRecord: return "bringup_record";
    default: break;
  }
  return "?";
}

const char* verdictName(p914::BoardVerdict v) {
  switch (v) {
    case p914::BoardVerdict::kPass: return "PASS";
    case p914::BoardVerdict::kPassWithWarnings: return "PASS with warnings";
    case p914::BoardVerdict::kFail: return "FAIL";
    case p914::BoardVerdict::kNotRun: return "NOT RUN";
  }
  return "?";
}

void Report::record(uint16_t check_bit, Outcome outcome) {
  if (!isSingleBit(check_bit)) return;
  const uint16_t clear = static_cast<uint16_t>(~check_bit);
  pass_ &= clear;
  warn_ &= clear;
  fail_ &= clear;
  skip_ &= clear;
  switch (outcome) {
    case Outcome::kPass: pass_ |= check_bit; break;
    case Outcome::kWarn: warn_ |= check_bit; break;
    case Outcome::kFail: fail_ |= check_bit; break;
    case Outcome::kSkip: skip_ |= check_bit; break;
  }
}

p914::BoardVerdict Report::verdict() const {
  if (fail_ != 0) return p914::BoardVerdict::kFail;
  if (warn_ != 0) return p914::BoardVerdict::kPassWithWarnings;
  if (pass_ != 0) return p914::BoardVerdict::kPass;
  return p914::BoardVerdict::kNotRun;
}

size_t Report::count(Outcome o) const {
  switch (o) {
    case Outcome::kPass: return popcount16(pass_);
    case Outcome::kWarn: return popcount16(warn_);
    case Outcome::kFail: return popcount16(fail_);
    case Outcome::kSkip: return popcount16(skip_);
  }
  return 0;
}

// ---------------------------------------------------------------------------
// Memory patterns
// ---------------------------------------------------------------------------
uint32_t patternWord(Pattern p, size_t index) {
  const uint32_t i = static_cast<uint32_t>(index);
  switch (p) {
    case Pattern::kAddress: return i;
    case Pattern::kAddressInverted: return ~i;
    case Pattern::kChecker: return (i & 1u) ? 0xAAAAAAAAu : 0x55555555u;
    case Pattern::kCheckerInverted: return (i & 1u) ? 0x55555555u : 0xAAAAAAAAu;
  }
  return 0;
}

void fill(volatile uint32_t* buf, size_t words, Pattern p, size_t first_index) {
  for (size_t i = 0; i < words; ++i) buf[i] = patternWord(p, first_index + i);
}

void verify(const volatile uint32_t* buf, size_t words, Pattern p, size_t first_index,
            MemResult& result) {
  for (size_t i = 0; i < words; ++i) {
    const uint32_t want = patternWord(p, first_index + i);
    const uint32_t got = buf[i];
    if (got == want) continue;
    if (result.errors == 0) {
      result.first_bad_index = first_index + i;
      result.expected = want;
      result.actual = got;
    }
    ++result.errors;
  }
}

// ---------------------------------------------------------------------------
// Reset history
// ---------------------------------------------------------------------------
bool isAbnormalReset(uint8_t reason) {
  switch (reason) {
    case reset::kPanic:
    case reset::kIntWdt:
    case reset::kTaskWdt:
    case reset::kOtherWdt:
    case reset::kBrownout:
    case reset::kEfuse:
    case reset::kPowerGlitch:
    case reset::kCpuLockup:
      return true;
    default:
      return false;
  }
}

bool isSupplyReset(uint8_t reason) {
  return reason == reset::kBrownout || reason == reset::kPowerGlitch;
}

uint8_t nextResetStreak(uint8_t streak, uint8_t reason) {
  if (!isAbnormalReset(reason)) return 0;
  return streak >= 254u ? 254u : static_cast<uint8_t>(streak + 1u);
}

Outcome judgeResetStreak(uint8_t streak, uint8_t fail_at) {
  if (streak == 0) return Outcome::kPass;
  return streak >= fail_at ? Outcome::kFail : Outcome::kWarn;
}

// ---------------------------------------------------------------------------
// Ranges
// ---------------------------------------------------------------------------
Outcome judgeRange(float value, float lo, float hi) {
  // Written so NaN fails.
  return (value >= lo && value <= hi) ? Outcome::kPass : Outcome::kFail;
}

Outcome judgeSupply(float pin_mv, float ratio, float lo_mv, float hi_mv,
                    float open_below_pin_mv, float& supply_mv) {
  supply_mv = pin_mv * ratio;
  if (!(pin_mv >= open_below_pin_mv)) return Outcome::kFail;
  return judgeRange(supply_mv, lo_mv, hi_mv);
}

Outcome judgeAdcPulls(float mv_pulldown, float mv_pullup, float low_max_mv, float high_min_mv) {
  const bool low_ok = mv_pulldown <= low_max_mv;
  const bool high_ok = mv_pullup >= high_min_mv;
  return (low_ok && high_ok) ? Outcome::kPass : Outcome::kFail;
}

Outcome judgeCanBus(bool acked, uint8_t heard_nodes) {
  if (acked) return Outcome::kPass;
  return heard_nodes != 0 ? Outcome::kFail : Outcome::kWarn;
}

Outcome judgeBringUpRecord(uint8_t recorded, uint8_t min_version, bool required) {
  if (recorded != 0 && recorded >= min_version) return Outcome::kPass;
  return required ? Outcome::kFail : Outcome::kSkip;
}

Outcome judgeJumper(bool reads_low, bool reads_high) {
  return (reads_low && reads_high) ? Outcome::kPass : Outcome::kFail;
}

Outcome judgeModem(bool answered, bool required) {
  if (answered) return Outcome::kPass;
  return required ? Outcome::kFail : Outcome::kWarn;
}

Outcome judgePmu(bool found, bool vbus_present, bool required) {
  if (!found) return required ? Outcome::kFail : Outcome::kWarn;
  return vbus_present ? Outcome::kPass : Outcome::kWarn;
}

}  // namespace selftest
