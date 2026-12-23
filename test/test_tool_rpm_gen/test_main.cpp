// Native unit tests for lib/p914_rpmgen: rpm to Hz, the sweep and the typed
// commands of the bench RPM generator. No hardware calls.
//
// Run with: pio test -e native
#include <unity.h>

#include <rpmgen_math.h>

using rpmgen::CommandKind;

void setUp() {}
void tearDown() {}

void test_rpm_to_hz() {
  TEST_ASSERT_EQUAL_UINT32(0, rpmgen::rpmToHz(0, 2));
  TEST_ASSERT_EQUAL_UINT32(33, rpmgen::rpmToHz(1000, 2));  // 33.3 Hz rounds down
  TEST_ASSERT_EQUAL_UINT32(100, rpmgen::rpmToHz(3000, 2));
  TEST_ASSERT_EQUAL_UINT32(250, rpmgen::rpmToHz(7500, 2));
  TEST_ASSERT_EQUAL_UINT32(200, rpmgen::rpmToHz(3000, 4));
  TEST_ASSERT_EQUAL_UINT32(1000, rpmgen::rpmToHz(30000, 2));
}

void test_half_period() {
  TEST_ASSERT_EQUAL_UINT32(0, rpmgen::halfPeriodUs(0, 2));
  TEST_ASSERT_EQUAL_UINT32(0, rpmgen::halfPeriodUs(3000, 0));
  TEST_ASSERT_EQUAL_UINT32(150000, rpmgen::halfPeriodUs(100, 2));
  TEST_ASSERT_EQUAL_UINT32(15000, rpmgen::halfPeriodUs(1000, 2));
  TEST_ASSERT_EQUAL_UINT32(5000, rpmgen::halfPeriodUs(3000, 2));
  TEST_ASSERT_EQUAL_UINT32(500, rpmgen::halfPeriodUs(30000, 2));
  TEST_ASSERT_EQUAL_UINT32(83, rpmgen::halfPeriodUs(30000, 12));
}

void test_sweep_profile() {
  const rpmgen::SweepProfile p = {800, 7700, 10000, 1500, 10000};
  uint32_t rpm = 0;
  TEST_ASSERT_EQUAL_UINT32(21500, rpmgen::sweepDurationMs(p));
  TEST_ASSERT_TRUE(rpmgen::sweepRpm(p, 0, rpm));
  TEST_ASSERT_EQUAL_UINT32(800, rpm);
  TEST_ASSERT_TRUE(rpmgen::sweepRpm(p, 5000, rpm));
  TEST_ASSERT_EQUAL_UINT32(4250, rpm);
  TEST_ASSERT_TRUE(rpmgen::sweepRpm(p, 10000, rpm));
  TEST_ASSERT_EQUAL_UINT32(7700, rpm);
  TEST_ASSERT_TRUE(rpmgen::sweepRpm(p, 11000, rpm));
  TEST_ASSERT_EQUAL_UINT32(7700, rpm);
  TEST_ASSERT_TRUE(rpmgen::sweepRpm(p, 16500, rpm));
  TEST_ASSERT_EQUAL_UINT32(4250, rpm);
  TEST_ASSERT_FALSE(rpmgen::sweepRpm(p, 21500, rpm));
  TEST_ASSERT_EQUAL_UINT32(0, rpm);
}

void test_sweep_never_leaves_range() {
  const rpmgen::SweepProfile p = {800, 7700, 10000, 1500, 10000};
  for (uint32_t t = 0; t < 21500; t += 7) {
    uint32_t rpm = 0;
    TEST_ASSERT_TRUE(rpmgen::sweepRpm(p, t, rpm));
    TEST_ASSERT_TRUE(rpm >= 800 && rpm <= 7700);
  }
}

void test_parse_commands() {
  rpmgen::Command c = rpmgen::parseCommand("rpm 6000");
  TEST_ASSERT_EQUAL(CommandKind::kRpm, c.kind);
  TEST_ASSERT_EQUAL_UINT32(6000, c.value);
  c = rpmgen::parseCommand("  rpm   0  ");
  TEST_ASSERT_EQUAL(CommandKind::kRpm, c.kind);
  TEST_ASSERT_EQUAL_UINT32(0, c.value);
  TEST_ASSERT_EQUAL(CommandKind::kSweep, rpmgen::parseCommand("sweep").kind);
  TEST_ASSERT_EQUAL(CommandKind::kStop, rpmgen::parseCommand("stop").kind);
  TEST_ASSERT_EQUAL(CommandKind::kStatus, rpmgen::parseCommand("status").kind);
  TEST_ASSERT_EQUAL(CommandKind::kHelp, rpmgen::parseCommand("help").kind);
  TEST_ASSERT_EQUAL(CommandKind::kHelp, rpmgen::parseCommand("?").kind);
  TEST_ASSERT_EQUAL(CommandKind::kNone, rpmgen::parseCommand("").kind);
  c = rpmgen::parseCommand("pulses 4");
  TEST_ASSERT_EQUAL(CommandKind::kPulses, c.kind);
  TEST_ASSERT_EQUAL_UINT32(4, c.value);
}

void test_parse_rejects_bad_input() {
  TEST_ASSERT_EQUAL(CommandKind::kBad, rpmgen::parseCommand("rpm").kind);
  TEST_ASSERT_EQUAL(CommandKind::kBad, rpmgen::parseCommand("rpm abc").kind);
  TEST_ASSERT_EQUAL(CommandKind::kBad, rpmgen::parseCommand("rpm 6000x").kind);
  TEST_ASSERT_EQUAL(CommandKind::kBad, rpmgen::parseCommand("rpm 30001").kind);
  TEST_ASSERT_EQUAL(CommandKind::kBad, rpmgen::parseCommand("rpm -5").kind);
  TEST_ASSERT_EQUAL(CommandKind::kBad, rpmgen::parseCommand("pulses 0").kind);
  TEST_ASSERT_EQUAL(CommandKind::kBad, rpmgen::parseCommand("pulses 13").kind);
  TEST_ASSERT_EQUAL(CommandKind::kBad, rpmgen::parseCommand("rpms 6000").kind);
  TEST_ASSERT_EQUAL(CommandKind::kBad, rpmgen::parseCommand("fly").kind);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_rpm_to_hz);
  RUN_TEST(test_half_period);
  RUN_TEST(test_sweep_profile);
  RUN_TEST(test_sweep_never_leaves_range);
  RUN_TEST(test_parse_commands);
  RUN_TEST(test_parse_rejects_bad_input);
  return UNITY_END();
}
