// Native unit tests for lib/p914_dash shift light: fill bands and colours,
// shift flash, over-rev, the critical-alert override, boot sweep and the
// current cap. No hardware calls.
//
// Run with: pio test -e native
#include <unity.h>

#include "../node_b_dash_bench.h"

using bench::Bench;
using dash::LedFrame;
using dash::Rgb;
using dash::ShiftConfig;
namespace colour = dash::colour;

void setUp() {}
void tearDown() {}

namespace {

const ShiftConfig kCfg;

size_t lit(const LedFrame& f) {
  size_t n = 0;
  for (const Rgb& c : f.led) n += (c != colour::kOff) ? 1 : 0;
  return n;
}

bool all(const LedFrame& f, Rgb c) {
  for (const Rgb& l : f.led) {
    if (l != c) return false;
  }
  return true;
}

LedFrame at(float rpm, int64_t now_us = 0, bool valid = true) {
  LedFrame f;
  dash::shiftPattern(kCfg, rpm, valid, now_us, f);
  return f;
}

}  // namespace

// 18 LEDs = 9 pairs between 4000 and 6500 rpm: one pair per 2500/9 = 277.8 rpm.
void test_off_below_fill_start() {
  TEST_ASSERT_EQUAL_UINT32(0, lit(at(0.0f)));
  TEST_ASSERT_EQUAL_UINT32(0, lit(at(3999.0f)));
}

void test_one_pair_per_step() {
  TEST_ASSERT_EQUAL_UINT32(2, lit(at(4000.0f)));
  TEST_ASSERT_EQUAL_UINT32(2, lit(at(4277.0f)));
  TEST_ASSERT_EQUAL_UINT32(4, lit(at(4279.0f)));
  TEST_ASSERT_EQUAL_UINT32(16, lit(at(6200.0f)));
  TEST_ASSERT_EQUAL_UINT32(18, lit(at(6223.0f)));
  TEST_ASSERT_EQUAL_UINT32(18, lit(at(6499.0f)));
}

void test_fill_starts_with_outer_pair_green() {
  const LedFrame f = at(4000.0f);
  TEST_ASSERT_EQUAL_UINT32(2, lit(f));
  TEST_ASSERT_TRUE(f.led[0] == colour::kGreen);
  TEST_ASSERT_TRUE(f.led[17] == colour::kGreen);
}

void test_fill_grows_from_both_ends_inwards() {
  size_t prev = 0;
  for (float rpm = 4000.0f; rpm < 6500.0f; rpm += 25.0f) {
    const LedFrame f = at(rpm);
    const size_t n = lit(f);
    TEST_ASSERT_TRUE(n >= prev);
    TEST_ASSERT_EQUAL_UINT32(0, n % 2);  // always symmetrical pairs
    for (size_t i = 0; i < n / 2; ++i) {
      TEST_ASSERT_TRUE(f.led[i] != colour::kOff);
      TEST_ASSERT_TRUE(f.led[17 - i] != colour::kOff);
    }
    prev = n;
  }
  TEST_ASSERT_EQUAL_UINT32(18, prev);  // full just before the redline
}

void test_fill_colours_green_yellow_red() {
  const LedFrame f = at(6499.0f);
  // Pairs light at 4000, 4278, 4556, 4833 (green: below 5000) ...
  for (size_t i = 0; i < 4; ++i) {
    TEST_ASSERT_TRUE(f.led[i] == colour::kGreen);
    TEST_ASSERT_TRUE(f.led[17 - i] == colour::kGreen);
  }
  // ... then yellow ...
  for (size_t i = 4; i < 8; ++i) {
    TEST_ASSERT_TRUE(f.led[i] == colour::kYellow);
    TEST_ASSERT_TRUE(f.led[17 - i] == colour::kYellow);
  }
  // ... and the two LEDs that meet in the middle are red.
  TEST_ASSERT_TRUE(f.led[8] == colour::kRed);
  TEST_ASSERT_TRUE(f.led[9] == colour::kRed);
}

void test_redline_flashes_red_at_8_hz() {
  TEST_ASSERT_TRUE(all(at(6500.0f, 0), colour::kRed));
  TEST_ASSERT_TRUE(all(at(6500.0f, 62500), colour::kOff));
  TEST_ASSERT_TRUE(all(at(7000.0f, 125000), colour::kRed));
  TEST_ASSERT_TRUE(all(at(7000.0f, 187500), colour::kOff));
}

void test_invalid_rpm_is_off() {
  TEST_ASSERT_EQUAL_UINT32(0, lit(at(5500.0f, 0, false)));
  TEST_ASSERT_EQUAL_UINT32(0, lit(at(7000.0f, 0, false)));
}

void test_shift_light_from_store() {
  Bench b;
  b.car.rpm = 6600;
  b.run(100);
  LedFrame f;
  // No alert state here: the over-rev alert would otherwise take over the LEDs.
  const dash::AlertView none;
  ShiftConfig fast = kCfg;
  fast.flash_half_us = 5000;  // short phases: the reading stays fresh between the two frames
  const int64_t phase = (b.now_us / 5000) * 5000;
  dash::shiftLight(fast, none, b.store, phase, f);
  LedFrame g;  // the redline flash is red in one half period and dark in the other
  dash::shiftLight(fast, none, b.store, phase + 5000, g);
  TEST_ASSERT_TRUE(all(f, colour::kRed) != all(g, colour::kRed));
  TEST_ASSERT_TRUE(all(f, colour::kRed) || all(g, colour::kRed));
  // RPM goes stale: off
  b.silence(200);
  dash::shiftLight(kCfg, none, b.store, b.now_us, f);
  TEST_ASSERT_EQUAL_UINT32(0, lit(f));
  // Engine stopped: off
  b.car.rpm = 0;
  b.car.stopped_bit = true;
  b.run(100);
  dash::shiftLight(kCfg, none, b.store, b.now_us, f);
  TEST_ASSERT_EQUAL_UINT32(0, lit(f));
}

void test_critical_alert_overrides_until_acknowledged() {
  Bench b;
  b.car.rpm = 5000;
  b.car.oil_psi = 3.0f;
  b.run(4100 + 1000);  // 3 s running delay + 1 s hold
  TEST_ASSERT_TRUE(b.active(dash::AlertId::kLowOilPressure));
  LedFrame f;
  const dash::AlertView v = b.view();
  TEST_ASSERT_TRUE(v.leds_override);
  dash::shiftLight(kCfg, v, b.store, b.now_us, f);
  TEST_ASSERT_TRUE(all(f, v.leds_red ? colour::kRed : colour::kOff));
  dash::shiftLight(kCfg, b.alerts.view(b.now_us + 250000), b.store, b.now_us, f);
  TEST_ASSERT_TRUE(all(f, v.leds_red ? colour::kOff : colour::kRed));  // other phase

  b.alerts.acknowledge();
  dash::shiftLight(kCfg, b.view(), b.store, b.now_us, f);
  TEST_ASSERT_EQUAL_UINT32(8, lit(f));  // back to the normal pattern at 5000 rpm
}

void test_boot_sweep() {
  LedFrame f;
  TEST_ASSERT_TRUE(dash::bootSweep(kCfg, 0, f));
  TEST_ASSERT_EQUAL_UINT32(2, lit(f));
  TEST_ASSERT_TRUE(dash::bootSweep(kCfg, 250000, f));
  TEST_ASSERT_EQUAL_UINT32(10, lit(f));
  TEST_ASSERT_TRUE(dash::bootSweep(kCfg, 600000, f));
  TEST_ASSERT_EQUAL_UINT32(18, lit(f));
  TEST_ASSERT_FALSE(dash::bootSweep(kCfg, 1000000, f));
  TEST_ASSERT_EQUAL_UINT32(0, lit(f));
}

void test_current_estimate_and_cap() {
  LedFrame f;
  for (Rgb& c : f.led) c = Rgb{255, 255, 255};
  TEST_ASSERT_EQUAL_UINT32(18 * 60 + 18, dash::estimateCurrentMa(f));
  dash::applyBrightness(f, 255, 300);
  TEST_ASSERT_TRUE(dash::estimateCurrentMa(f) <= 300);
  TEST_ASSERT_TRUE(f.led[0].r > 0);

  // Night level: already under the cap, scaled by level only
  LedFrame n;
  for (Rgb& c : n.led) c = colour::kRed;
  dash::applyBrightness(n, kCfg.night_level, kCfg.max_current_ma);
  TEST_ASSERT_EQUAL_UINT8(40, n.led[0].r);
  TEST_ASSERT_EQUAL_UINT8(0, n.led[0].g);

  // Redline flash (all red, full day level) fits under 300 mA
  LedFrame red = at(6500.0f, 0);
  dash::applyBrightness(red, kCfg.day_level, kCfg.max_current_ma);
  TEST_ASSERT_TRUE(dash::estimateCurrentMa(red) <= 300);
}

void test_pack_grb_order_for_the_ws2812b() {
  LedFrame f;
  f.led[0] = Rgb{1, 2, 3};
  f.led[17] = Rgb{10, 20, 30};
  uint8_t out[dash::kLedBytes];
  TEST_ASSERT_EQUAL_UINT32(54, dash::packGrb(f, out, sizeof(out)));
  // Green first, then red, then blue; LED 0 first.
  TEST_ASSERT_EQUAL_UINT8(2, out[0]);
  TEST_ASSERT_EQUAL_UINT8(1, out[1]);
  TEST_ASSERT_EQUAL_UINT8(3, out[2]);
  TEST_ASSERT_EQUAL_UINT8(0, out[3]);
  TEST_ASSERT_EQUAL_UINT8(20, out[51]);
  TEST_ASSERT_EQUAL_UINT8(10, out[52]);
  TEST_ASSERT_EQUAL_UINT8(30, out[53]);
}

void test_pack_grb_refuses_a_small_buffer() {
  LedFrame f;
  uint8_t out[dash::kLedBytes - 1];
  TEST_ASSERT_EQUAL_UINT32(0, dash::packGrb(f, out, sizeof(out)));
  TEST_ASSERT_EQUAL_UINT32(0, dash::packGrb(f, nullptr, 48));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_off_below_fill_start);
  RUN_TEST(test_fill_starts_with_outer_pair_green);
  RUN_TEST(test_one_pair_per_step);
  RUN_TEST(test_fill_grows_from_both_ends_inwards);
  RUN_TEST(test_fill_colours_green_yellow_red);
  RUN_TEST(test_redline_flashes_red_at_8_hz);
  RUN_TEST(test_invalid_rpm_is_off);
  RUN_TEST(test_shift_light_from_store);
  RUN_TEST(test_critical_alert_overrides_until_acknowledged);
  RUN_TEST(test_boot_sweep);
  RUN_TEST(test_current_estimate_and_cap);
  RUN_TEST(test_pack_grb_order_for_the_ws2812b);
  RUN_TEST(test_pack_grb_refuses_a_small_buffer);
  return UNITY_END();
}
