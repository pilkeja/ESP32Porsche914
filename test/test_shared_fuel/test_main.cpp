// Native unit tests for lib/p914_fuel: blend rules, the octane estimate, the
// short text and the 0x107 frame. No hardware calls.
//
// Run with: pio test -e native
#include <string.h>
#include <unity.h>

#include <fuel_blend.h>

void setUp() {}
void tearDown() {}

void test_defaults_are_race_fuel_only() {
  const fuel::Blend b;
  TEST_ASSERT_EQUAL_UINT8(100, b.fuel1_pct);
  TEST_ASSERT_EQUAL_UINT8(110, b.fuel1_octane);
  TEST_ASSERT_EQUAL_UINT8(93, b.fuel2_octane);
  TEST_ASSERT_TRUE(fuel::valid(b));
  TEST_ASSERT_EQUAL_UINT16(1100, fuel::estimateOctaneX10(b));
}

void test_valid_limits() {
  fuel::Blend b;
  b.fuel1_pct = 101;
  TEST_ASSERT_FALSE(fuel::valid(b));
  b = fuel::Blend{};
  b.fuel1_octane = p914::kFuelOctaneMin - 1;
  TEST_ASSERT_FALSE(fuel::valid(b));
  b = fuel::Blend{};
  b.fuel2_octane = p914::kFuelOctaneMax + 1;
  TEST_ASSERT_FALSE(fuel::valid(b));
  b.fuel2_octane = p914::kFuelOctaneMax;
  b.fuel1_octane = p914::kFuelOctaneMin;
  b.fuel1_pct = 0;
  TEST_ASSERT_TRUE(fuel::valid(b));
}

void test_estimate_is_a_straight_line_mix() {
  fuel::Blend b;  // 25 % of 110 + 75 % of 93 = 97.25, rounded to 97.3
  b.fuel1_pct = 25;
  TEST_ASSERT_EQUAL_UINT8(75, fuel::fuel2Pct(b));
  TEST_ASSERT_EQUAL_UINT16(973, fuel::estimateOctaneX10(b));
  b.fuel1_pct = 0;
  TEST_ASSERT_EQUAL_UINT16(930, fuel::estimateOctaneX10(b));
  b.fuel1_pct = 50;
  TEST_ASSERT_EQUAL_UINT16(1015, fuel::estimateOctaneX10(b));
  b.fuel1_pct = 101;  // invalid -> not available
  TEST_ASSERT_EQUAL_UINT16(p914::kNaU16, fuel::estimateOctaneX10(b));
}

void test_format_text() {
  char t[40];
  fuel::Blend b;
  fuel::formatBlend(b, t, sizeof(t));
  TEST_ASSERT_EQUAL_STRING("100% 110", t);
  b.fuel1_pct = 25;
  fuel::formatBlend(b, t, sizeof(t));
  TEST_ASSERT_EQUAL_STRING("75% 93 + 25% 110", t);
  b.fuel1_pct = 60;
  fuel::formatBlend(b, t, sizeof(t));
  TEST_ASSERT_EQUAL_STRING("60% 110 + 40% 93", t);
  b.fuel1_pct = 0;
  fuel::formatBlend(b, t, sizeof(t));
  TEST_ASSERT_EQUAL_STRING("100% 93", t);
  b.fuel1_pct = 120;
  fuel::formatBlend(b, t, sizeof(t));
  TEST_ASSERT_EQUAL_STRING("invalid", t);
}

void test_format_never_overruns() {
  char t[8];
  fuel::Blend b;
  b.fuel1_pct = 25;
  const size_t n = fuel::formatBlend(b, t, sizeof(t));
  TEST_ASSERT_EQUAL_UINT(7, n);
  TEST_ASSERT_EQUAL_UINT(7, strlen(t));
  TEST_ASSERT_EQUAL_UINT(0, fuel::formatBlend(b, t, 0));
}

void test_frame_set_and_not_set() {
  fuel::Blend b;
  b.fuel1_pct = 25;
  p914::Fuel f = fuel::toFrame(b, true, 3);
  TEST_ASSERT_EQUAL(p914::SignalState::kOk, f.state);
  TEST_ASSERT_EQUAL_UINT8(25, f.fuel1_pct);
  TEST_ASSERT_EQUAL_UINT16(973, f.est_octane_x10);
  TEST_ASSERT_EQUAL_UINT8(3, f.seq);
  f = fuel::toFrame(b, false, 4);
  TEST_ASSERT_EQUAL(p914::SignalState::kNotFitted, f.state);
  TEST_ASSERT_EQUAL_UINT8(p914::kNaU8, f.fuel1_pct);
  TEST_ASSERT_EQUAL_UINT16(p914::kNaU16, f.est_octane_x10);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_defaults_are_race_fuel_only);
  RUN_TEST(test_valid_limits);
  RUN_TEST(test_estimate_is_a_straight_line_mix);
  RUN_TEST(test_format_text);
  RUN_TEST(test_format_never_overruns);
  RUN_TEST(test_frame_set_and_not_set);
  return UNITY_END();
}
