// Native unit tests for lib/p914_selftest: verdict rules, memory patterns,
// reset-history policy and range judgements. No hardware calls.
//
// Run with: pio test -e native
#include <math.h>
#include <unity.h>

#include <selftest.h>

using p914::BoardVerdict;
using selftest::Outcome;
using selftest::Pattern;
using selftest::Report;
namespace bc = p914::board_check;

void setUp() {}
void tearDown() {}

// ---------------------------------------------------------------------------
// Report and verdict
// ---------------------------------------------------------------------------
void test_empty_report_is_not_run() {
  Report r;
  TEST_ASSERT_EQUAL(BoardVerdict::kNotRun, r.verdict());
  TEST_ASSERT_FALSE(r.blocksLiveOperation());
}

void test_only_skips_is_not_run() {
  Report r;
  r.record(bc::kGpio, Outcome::kSkip);
  TEST_ASSERT_EQUAL(BoardVerdict::kNotRun, r.verdict());
  TEST_ASSERT_EQUAL_HEX16(bc::kGpio, r.skipMask());
  TEST_ASSERT_EQUAL_HEX16(0, r.ranMask());
}

void test_all_pass_and_skip_is_pass() {
  Report r;
  r.record(bc::kChip, Outcome::kPass);
  r.record(bc::kPsramRw, Outcome::kPass);
  r.record(bc::kAdc, Outcome::kSkip);
  TEST_ASSERT_EQUAL(BoardVerdict::kPass, r.verdict());
  TEST_ASSERT_EQUAL_UINT32(2, r.count(Outcome::kPass));
  TEST_ASSERT_EQUAL_UINT32(1, r.count(Outcome::kSkip));
}

void test_warning_does_not_block() {
  Report r;
  r.record(bc::kChip, Outcome::kPass);
  r.record(bc::kResetHistory, Outcome::kWarn);
  TEST_ASSERT_EQUAL(BoardVerdict::kPassWithWarnings, r.verdict());
  TEST_ASSERT_FALSE(r.blocksLiveOperation());
  TEST_ASSERT_EQUAL_HEX16(bc::kResetHistory, r.warnMask());
}

void test_any_fail_blocks() {
  Report r;
  r.record(bc::kChip, Outcome::kPass);
  r.record(bc::kResetHistory, Outcome::kWarn);
  r.record(bc::kCanLoopback, Outcome::kFail);
  TEST_ASSERT_EQUAL(BoardVerdict::kFail, r.verdict());
  TEST_ASSERT_TRUE(r.blocksLiveOperation());
  TEST_ASSERT_EQUAL_HEX16(bc::kCanLoopback, r.failMask());
}

void test_rerecord_replaces_outcome() {
  Report r;
  r.record(bc::kNvs, Outcome::kFail);
  r.record(bc::kNvs, Outcome::kPass);
  TEST_ASSERT_EQUAL_HEX16(0, r.failMask());
  TEST_ASSERT_EQUAL_HEX16(bc::kNvs, r.passMask());
  TEST_ASSERT_EQUAL(BoardVerdict::kPass, r.verdict());
}

void test_multi_bit_or_zero_record_is_ignored() {
  Report r;
  r.record(static_cast<uint16_t>(bc::kChip | bc::kNvs), Outcome::kFail);
  r.record(0, Outcome::kFail);
  TEST_ASSERT_EQUAL(BoardVerdict::kNotRun, r.verdict());
}

void test_every_check_has_a_name() {
  for (size_t i = 0; i < bc::kCount; ++i) {
    const uint16_t bit = static_cast<uint16_t>(1u << i);
    TEST_ASSERT_NOT_EQUAL_MESSAGE('?', selftest::checkName(bit)[0], "check bit without a name");
  }
  TEST_ASSERT_EQUAL_STRING("?", selftest::checkName(0));
  TEST_ASSERT_EQUAL_STRING("can_loopback", selftest::checkName(bc::kCanLoopback));
}

// ---------------------------------------------------------------------------
// Memory patterns
// ---------------------------------------------------------------------------
void test_patterns_round_trip_clean_memory() {
  uint32_t buf[256];
  for (Pattern p : selftest::kAllPatterns) {
    selftest::fill(buf, 256, p, 0);
    selftest::MemResult r;
    selftest::verify(buf, 256, p, 0, r);
    TEST_ASSERT_EQUAL_UINT32(0, r.errors);
  }
}

void test_stuck_bit_is_found() {
  uint32_t buf[64];
  selftest::fill(buf, 64, Pattern::kAddressInverted, 0);
  buf[17] &= ~(1u << 5);  // bit 5 stuck at 0 (it was 1 in ~17)
  selftest::MemResult r;
  selftest::verify(buf, 64, Pattern::kAddressInverted, 0, r);
  TEST_ASSERT_EQUAL_UINT32(1, r.errors);
  TEST_ASSERT_EQUAL_UINT32(17, r.first_bad_index);
  TEST_ASSERT_EQUAL_HEX32(~17u, r.expected);
  TEST_ASSERT_EQUAL_HEX32(~17u & ~(1u << 5), r.actual);
}

void test_address_alias_is_found() {
  // A broken address line makes word 40 land on word 8: the later write wins.
  uint32_t buf[64];
  selftest::fill(buf, 64, Pattern::kAddress, 0);
  buf[8] = buf[40];
  selftest::MemResult r;
  selftest::verify(buf, 64, Pattern::kAddress, 0, r);
  TEST_ASSERT_EQUAL_UINT32(1, r.errors);
  TEST_ASSERT_EQUAL_UINT32(8, r.first_bad_index);
}

void test_chunked_verify_keeps_first_error_and_offsets() {
  uint32_t a[32];
  uint32_t b[32];
  selftest::fill(a, 32, Pattern::kAddress, 0);
  selftest::fill(b, 32, Pattern::kAddress, 32);
  TEST_ASSERT_EQUAL_HEX32(32, b[0]);  // second chunk continues the address count
  a[3] ^= 1u;
  b[1] ^= 1u;
  selftest::MemResult r;
  selftest::verify(a, 32, Pattern::kAddress, 0, r);
  selftest::verify(b, 32, Pattern::kAddress, 32, r);
  TEST_ASSERT_EQUAL_UINT32(2, r.errors);
  TEST_ASSERT_EQUAL_UINT32(3, r.first_bad_index);
}

void test_checker_patterns_alternate_and_invert() {
  TEST_ASSERT_EQUAL_HEX32(0x55555555u, selftest::patternWord(Pattern::kChecker, 0));
  TEST_ASSERT_EQUAL_HEX32(0xAAAAAAAAu, selftest::patternWord(Pattern::kChecker, 1));
  TEST_ASSERT_EQUAL_HEX32(0xAAAAAAAAu, selftest::patternWord(Pattern::kCheckerInverted, 0));
  TEST_ASSERT_EQUAL_HEX32(0xFFFFFFFFu, selftest::patternWord(Pattern::kAddressInverted, 0));
}

// ---------------------------------------------------------------------------
// Reset history
// ---------------------------------------------------------------------------
void test_abnormal_reset_classes() {
  namespace rs = selftest::reset;
  TEST_ASSERT_FALSE(selftest::isAbnormalReset(rs::kPowerOn));
  TEST_ASSERT_FALSE(selftest::isAbnormalReset(rs::kSoftware));
  TEST_ASSERT_FALSE(selftest::isAbnormalReset(rs::kUsb));
  TEST_ASSERT_FALSE(selftest::isAbnormalReset(rs::kExternal));
  TEST_ASSERT_TRUE(selftest::isAbnormalReset(rs::kPanic));
  TEST_ASSERT_TRUE(selftest::isAbnormalReset(rs::kTaskWdt));
  TEST_ASSERT_TRUE(selftest::isAbnormalReset(rs::kBrownout));
  TEST_ASSERT_TRUE(selftest::isAbnormalReset(rs::kCpuLockup));
  TEST_ASSERT_TRUE(selftest::isSupplyReset(rs::kBrownout));
  TEST_ASSERT_TRUE(selftest::isSupplyReset(rs::kPowerGlitch));
  TEST_ASSERT_FALSE(selftest::isSupplyReset(rs::kPanic));
}

void test_reset_streak_counts_and_clears() {
  namespace rs = selftest::reset;
  uint8_t s = 0;
  s = selftest::nextResetStreak(s, rs::kBrownout);
  s = selftest::nextResetStreak(s, rs::kPanic);
  TEST_ASSERT_EQUAL_UINT8(2, s);
  s = selftest::nextResetStreak(s, rs::kPowerOn);  // key off / key on
  TEST_ASSERT_EQUAL_UINT8(0, s);
  TEST_ASSERT_EQUAL_UINT8(254, selftest::nextResetStreak(254, rs::kBrownout));
}

void test_reset_streak_policy() {
  TEST_ASSERT_EQUAL(Outcome::kPass, selftest::judgeResetStreak(0, 3));
  TEST_ASSERT_EQUAL(Outcome::kWarn, selftest::judgeResetStreak(1, 3));
  TEST_ASSERT_EQUAL(Outcome::kWarn, selftest::judgeResetStreak(2, 3));
  TEST_ASSERT_EQUAL(Outcome::kFail, selftest::judgeResetStreak(3, 3));
}

// ---------------------------------------------------------------------------
// Range judgements
// ---------------------------------------------------------------------------
void test_judge_range_edges_and_nan() {
  TEST_ASSERT_EQUAL(Outcome::kPass, selftest::judgeRange(5.0f, 5.0f, 6.0f));
  TEST_ASSERT_EQUAL(Outcome::kPass, selftest::judgeRange(6.0f, 5.0f, 6.0f));
  TEST_ASSERT_EQUAL(Outcome::kFail, selftest::judgeRange(6.01f, 5.0f, 6.0f));
  TEST_ASSERT_EQUAL(Outcome::kFail, selftest::judgeRange(NAN, 5.0f, 6.0f));
}

void test_judge_supply() {
  float mv = 0.0f;
  // 2600 mV at the pin through a 5.0 ratio divider = 13.0 V battery.
  TEST_ASSERT_EQUAL(Outcome::kPass,
                    selftest::judgeSupply(2600.0f, 5.0f, 10500.0f, 16000.0f, 150.0f, mv));
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 13000.0f, mv);
  // Load dump / overvoltage.
  TEST_ASSERT_EQUAL(Outcome::kFail,
                    selftest::judgeSupply(3400.0f, 5.0f, 10500.0f, 16000.0f, 150.0f, mv));
  // Open divider reads near 0.
  TEST_ASSERT_EQUAL(Outcome::kFail,
                    selftest::judgeSupply(20.0f, 5.0f, 10500.0f, 16000.0f, 150.0f, mv));
}

void test_judge_adc_pulls() {
  TEST_ASSERT_EQUAL(Outcome::kPass, selftest::judgeAdcPulls(40.0f, 3000.0f, 400.0f, 1500.0f));
  TEST_ASSERT_EQUAL(Outcome::kFail, selftest::judgeAdcPulls(40.0f, 900.0f, 400.0f, 1500.0f));
  TEST_ASSERT_EQUAL(Outcome::kFail, selftest::judgeAdcPulls(2000.0f, 3000.0f, 400.0f, 1500.0f));
}

void test_judge_bringup_record() {
  TEST_ASSERT_EQUAL(Outcome::kPass, selftest::judgeBringUpRecord(1, 1, true));
  TEST_ASSERT_EQUAL(Outcome::kPass, selftest::judgeBringUpRecord(2, 1, true));
  TEST_ASSERT_EQUAL(Outcome::kFail, selftest::judgeBringUpRecord(0, 1, true));
  TEST_ASSERT_EQUAL(Outcome::kFail, selftest::judgeBringUpRecord(1, 2, true));
  TEST_ASSERT_EQUAL(Outcome::kSkip, selftest::judgeBringUpRecord(0, 1, false));
}

void test_judge_can_bus() {
  TEST_ASSERT_EQUAL(Outcome::kPass, selftest::judgeCanBus(true, 0));
  TEST_ASSERT_EQUAL(Outcome::kPass, selftest::judgeCanBus(true, 1u << 2));
  TEST_ASSERT_EQUAL(Outcome::kFail, selftest::judgeCanBus(false, 1u << 3));
  TEST_ASSERT_EQUAL(Outcome::kWarn, selftest::judgeCanBus(false, 0));
}

void test_judge_jumper() {
  TEST_ASSERT_EQUAL(Outcome::kPass, selftest::judgeJumper(true, true));
  TEST_ASSERT_EQUAL(Outcome::kFail, selftest::judgeJumper(false, true));  // stuck high / no jumper
  TEST_ASSERT_EQUAL(Outcome::kFail, selftest::judgeJumper(true, false));  // stuck low
  TEST_ASSERT_EQUAL(Outcome::kFail, selftest::judgeJumper(false, false));
}

void test_judge_modem() {
  TEST_ASSERT_EQUAL(Outcome::kPass, selftest::judgeModem(true, true));
  TEST_ASSERT_EQUAL(Outcome::kPass, selftest::judgeModem(true, false));
  TEST_ASSERT_EQUAL(Outcome::kFail, selftest::judgeModem(false, true));
  TEST_ASSERT_EQUAL(Outcome::kWarn, selftest::judgeModem(false, false));
}

void test_judge_pmu() {
  TEST_ASSERT_EQUAL(Outcome::kPass, selftest::judgePmu(true, true, true));
  TEST_ASSERT_EQUAL(Outcome::kPass, selftest::judgePmu(true, true, false));
  TEST_ASSERT_EQUAL(Outcome::kWarn, selftest::judgePmu(true, false, true));
  TEST_ASSERT_EQUAL(Outcome::kFail, selftest::judgePmu(false, false, true));
  TEST_ASSERT_EQUAL(Outcome::kWarn, selftest::judgePmu(false, false, false));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_empty_report_is_not_run);
  RUN_TEST(test_only_skips_is_not_run);
  RUN_TEST(test_all_pass_and_skip_is_pass);
  RUN_TEST(test_warning_does_not_block);
  RUN_TEST(test_any_fail_blocks);
  RUN_TEST(test_rerecord_replaces_outcome);
  RUN_TEST(test_multi_bit_or_zero_record_is_ignored);
  RUN_TEST(test_every_check_has_a_name);
  RUN_TEST(test_patterns_round_trip_clean_memory);
  RUN_TEST(test_stuck_bit_is_found);
  RUN_TEST(test_address_alias_is_found);
  RUN_TEST(test_chunked_verify_keeps_first_error_and_offsets);
  RUN_TEST(test_checker_patterns_alternate_and_invert);
  RUN_TEST(test_abnormal_reset_classes);
  RUN_TEST(test_reset_streak_counts_and_clears);
  RUN_TEST(test_reset_streak_policy);
  RUN_TEST(test_judge_range_edges_and_nan);
  RUN_TEST(test_judge_supply);
  RUN_TEST(test_judge_adc_pulls);
  RUN_TEST(test_judge_bringup_record);
  RUN_TEST(test_judge_can_bus);
  RUN_TEST(test_judge_jumper);
  RUN_TEST(test_judge_modem);
  RUN_TEST(test_judge_pmu);
  return UNITY_END();
}
