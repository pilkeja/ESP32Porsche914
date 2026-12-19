// selftest.h - Pure logic for the board self-test (hardware gate): check
// outcomes and the overall verdict, memory test patterns, reset-history
// policy and range judgements.
//
// No Arduino or ESP-IDF headers, so it builds and is unit tested on the
// native platform. The hardware side (src/node_a/board_checks.*) runs the checks
// and feeds the measurements in here; every pass/fail decision is made here.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <p914_can.h>

namespace selftest {

// ---------------------------------------------------------------------------
// Outcomes and the report
// ---------------------------------------------------------------------------
enum class Outcome : uint8_t {
  kPass = 0,
  kWarn,  // works, but worth a look; does not block live operation
  kFail,  // blocks live operation
  kSkip,  // not run (not fitted, needs real hardware, or not part of this run)
};

const char* outcomeName(Outcome o);  // "PASS", "WARN", "FAIL", "SKIP"

// Short name of one p914::board_check bit, "?" if not exactly one known bit.
const char* checkName(uint16_t check_bit);

class Report {
 public:
  // Record the outcome of one check (a single p914::board_check bit). A
  // later record for the same check replaces the earlier one.
  void record(uint16_t check_bit, Outcome outcome);

  uint16_t passMask() const { return pass_; }
  uint16_t warnMask() const { return warn_; }
  uint16_t failMask() const { return fail_; }
  uint16_t skipMask() const { return skip_; }
  uint16_t ranMask() const { return static_cast<uint16_t>(pass_ | warn_ | fail_); }

  // Any fail -> kFail; else any warn -> kPassWithWarnings; else at least one
  // pass -> kPass; nothing ran -> kNotRun.
  p914::BoardVerdict verdict() const;
  bool blocksLiveOperation() const { return verdict() == p914::BoardVerdict::kFail; }

  size_t count(Outcome o) const;

 private:
  uint16_t pass_ = 0;
  uint16_t warn_ = 0;
  uint16_t fail_ = 0;
  uint16_t skip_ = 0;
};

const char* verdictName(p914::BoardVerdict v);

// ---------------------------------------------------------------------------
// Memory pattern test (PSRAM and internal RAM)
//
// fill() writes a pattern, verify() reads it back. Run each pattern over the
// whole region before verifying, so a fault that aliases two addresses shows
// up. `first_index` lets a large region be tested in chunks: it is the word
// index of buf[0] within the region, so address patterns stay unique.
// ---------------------------------------------------------------------------
enum class Pattern : uint8_t {
  kAddress,          // word = its index: catches address line faults
  kAddressInverted,  // ~index: every data bit takes both values
  kChecker,          // 0x55555555 / 0xAAAAAAAA alternating: adjacent bit shorts
  kCheckerInverted,
};
constexpr Pattern kAllPatterns[] = {Pattern::kAddress, Pattern::kAddressInverted,
                                    Pattern::kChecker, Pattern::kCheckerInverted};

uint32_t patternWord(Pattern p, size_t index);
void fill(volatile uint32_t* buf, size_t words, Pattern p, size_t first_index);

struct MemResult {
  size_t errors = 0;           // words that read back wrong
  size_t first_bad_index = 0;  // valid when errors > 0 (index within the region)
  uint32_t expected = 0;
  uint32_t actual = 0;
};

// Adds this chunk's errors to `result` (keeps the first bad word seen).
void verify(const volatile uint32_t* buf, size_t words, Pattern p, size_t first_index,
            MemResult& result);

// ---------------------------------------------------------------------------
// Reset history. Reason codes are ESP-IDF esp_reset_reason_t values (the same
// numbers the heartbeat carries); the board code static_asserts they match.
// ---------------------------------------------------------------------------
namespace reset {
constexpr uint8_t kUnknown = 0;
constexpr uint8_t kPowerOn = 1;
constexpr uint8_t kExternal = 2;
constexpr uint8_t kSoftware = 3;
constexpr uint8_t kPanic = 4;
constexpr uint8_t kIntWdt = 5;
constexpr uint8_t kTaskWdt = 6;
constexpr uint8_t kOtherWdt = 7;
constexpr uint8_t kDeepSleep = 8;
constexpr uint8_t kBrownout = 9;
constexpr uint8_t kSdio = 10;
constexpr uint8_t kUsb = 11;
constexpr uint8_t kJtag = 12;
constexpr uint8_t kEfuse = 13;
constexpr uint8_t kPowerGlitch = 14;
constexpr uint8_t kCpuLockup = 15;
}  // namespace reset

// Crash, watchdog, brownout, power glitch or lockup: the board did not shut
// down cleanly.
bool isAbnormalReset(uint8_t reason);
bool isSupplyReset(uint8_t reason);  // brownout or power glitch

// Consecutive abnormal resets: +1 (saturating at 254) on an abnormal reset,
// back to 0 on a normal one (power-on, software, USB, ...).
uint8_t nextResetStreak(uint8_t streak, uint8_t reason);

// 0 -> pass; 1 .. fail_at-1 -> warn; >= fail_at -> fail (crash or brownout loop).
Outcome judgeResetStreak(uint8_t streak, uint8_t fail_at);

// ---------------------------------------------------------------------------
// Range judgements
// ---------------------------------------------------------------------------
// Pass inside [lo, hi], fail outside or for NaN.
Outcome judgeRange(float value, float lo, float hi);

// A divided-down supply measured on an ADC pin. `pin_mv` is the pin voltage,
// `ratio` the divider ratio (supply = pin x ratio). Below `open_below_pin_mv`
// the divider or wire is open: fail. `supply_mv` receives the supply voltage.
Outcome judgeSupply(float pin_mv, float ratio, float lo_mv, float hi_mv,
                    float open_below_pin_mv, float& supply_mv);

// ADC channel test with the pin's internal pulls on a bare board: pass if it
// reads low with the pull-down and high with the pull-up.
Outcome judgeAdcPulls(float mv_pulldown, float mv_pullup, float low_max_mv, float high_min_mv);

// Bring-up CAN bus check: our frame was acknowledged (`acked`), and which
// other nodes' heartbeats were heard (`heard_nodes`, bit n = node n). Acked:
// pass. Not acked but others heard: fail (our TX path is broken). Neither:
// warn (no other node on the bench).
Outcome judgeCanBus(bool acked, uint8_t heard_nodes);

// Bring-up record left in NVS by the bring-up firmware. `recorded` is the
// bring-up version that passed on this board (0 = never). Missing or too old:
// fail when `required` (live mode), otherwise skip (bench mode).
Outcome judgeBringUpRecord(uint8_t recorded, uint8_t min_version, bool required);

// Bring-up jumper between an output and an input pin (Node C: relay drive to
// relay feedback, GPS TX to the 12 V ADC pin): pass only if the input reads
// low while the output drives low and high while it drives high.
Outcome judgeJumper(bool reads_low, bool reads_high);

// Did the on-board modem answer "AT" with "OK"? Not answering fails when
// `required` (bring-up on a real board), otherwise warns: a modem fault never
// makes the car unsafe, it only stops remote commands.
Outcome judgeModem(bool answered, bool required);

// Did the AXP2101 power chip (T-SIM7080G) answer on I2C, and does it see
// power on VBUS? Not found fails when `required` (bring-up on a real board),
// otherwise warns. Found but no VBUS always warns: the board may be running
// from a battery, which the bring-up set-up (USB only) does not do.
Outcome judgePmu(bool found, bool vbus_present, bool required);

}  // namespace selftest
