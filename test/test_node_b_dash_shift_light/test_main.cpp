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

LedFrame at(float rpm, int64_t = 0, bool valid = true) {
  LedFrame f;
  dash::shiftPattern(kCfg, rpm, valid, f);
  return f;
}

}  // namespace

// 28 LEDs = 14 pairs between 1000 and 7500 rpm: one pair per 464 rpm, the next
// pair fading in as the rpm moves through its step.
size_t full(const LedFrame& f) {  // LEDs at full colour (no fade)
  size_t n = 0;
  for (const Rgb& c : f.led) {
    if (c == colour::kGreen || c == colour::kYellow || c == colour::kRed) ++n;
  }
  return n;
}

void test_off_below_fill_start() {
  TEST_ASSERT_EQUAL_UINT32(0, lit(at(0.0f)));
  TEST_ASSERT_EQUAL_UINT32(0, lit(at(999.0f)));
}

void test_one_pair_per_464_rpm() {
  TEST_ASSERT_EQUAL_UINT32(0, full(at(1000.0f)));   // first pair just starting to glow
  TEST_ASSERT_EQUAL_UINT32(2, lit(at(1100.0f)));
  TEST_ASSERT_EQUAL_UINT32(2, full(at(1500.0f)));
  TEST_ASSERT_EQUAL_UINT32(6, full(at(2500.0f)));
  TEST_ASSERT_EQUAL_UINT32(14, full(at(4500.0f)));
  TEST_ASSERT_EQUAL_UINT32(26, full(at(7499.0f)));
  TEST_ASSERT_EQUAL_UINT32(28, full(at(7500.0f)));
  TEST_ASSERT_EQUAL_UINT32(28, full(at(9000.0f)));
}

void test_next_pair_fades_in() {
  // Halfway through the second step (1464 to 1929): pair 1 (LEDs 1 and 26) at half brightness.
  const LedFrame f = at(1696.0f);
  TEST_ASSERT_TRUE(f.led[0] == colour::kGreen);
  TEST_ASSERT_TRUE(f.led[27] == colour::kGreen);
  TEST_ASSERT_UINT8_WITHIN(2, 127, f.led[1].g);
  TEST_ASSERT_EQUAL_UINT8(f.led[1].g, f.led[26].g);
  TEST_ASSERT_EQUAL_UINT8(0, f.led[2].g);
  // The glow never dims as the rpm rises.
  uint8_t prev = 0;
  for (float rpm = 1470.0f; rpm < 1920.0f; rpm += 10.0f) {
    const uint8_t g = at(rpm).led[1].g;
    TEST_ASSERT_TRUE(g >= prev);
    prev = g;
  }
}

void test_fill_grows_from_both_ends_inwards() {
  size_t prev = 0;
  for (float rpm = 1000.0f; rpm <= 7500.0f; rpm += 25.0f) {
    const LedFrame f = at(rpm);
    const size_t n = lit(f);
    TEST_ASSERT_TRUE(n >= prev);
    TEST_ASSERT_EQUAL_UINT32(0, n % 2);  // always symmetrical pairs
    for (size_t i = 0; i < n / 2; ++i) {
      TEST_ASSERT_TRUE(f.led[i] != colour::kOff);
      TEST_ASSERT_TRUE(f.led[27 - i] != colour::kOff);
    }
    prev = n;
  }
  TEST_ASSERT_EQUAL_UINT32(28, prev);
}

void test_fill_colours_green_yellow_red() {
  const LedFrame f = at(7500.0f);
  for (size_t i = 0; i < 9; ++i) {  // pairs light at 1000 ... 4714: green
    TEST_ASSERT_TRUE(f.led[i] == colour::kGreen);
    TEST_ASSERT_TRUE(f.led[27 - i] == colour::kGreen);
  }
  for (size_t i = 9; i < 12; ++i) {  // 5179, 5643, 6107: yellow
    TEST_ASSERT_TRUE(f.led[i] == colour::kYellow);
    TEST_ASSERT_TRUE(f.led[27 - i] == colour::kYellow);
  }
  for (size_t i = 12; i < 14; ++i) {  // 6571, 7036: red, meeting in the middle
    TEST_ASSERT_TRUE(f.led[i] == colour::kRed);
    TEST_ASSERT_TRUE(f.led[27 - i] == colour::kRed);
  }
}

void test_no_flash_and_no_jump_at_6500() {
  // Past 6500 the strip keeps filling red, it does not light everything.
  TEST_ASSERT_EQUAL_UINT32(22, full(at(6500.0f)));
  TEST_ASSERT_EQUAL_UINT32(24, full(at(7000.0f)));
}

void test_switched_off_shows_nothing() {
  ShiftConfig off = kCfg;
  off.enabled = false;
  LedFrame f;
  dash::shiftPattern(off, 7000.0f, true, f);
  TEST_ASSERT_EQUAL_UINT32(0, lit(f));
}

void test_invalid_rpm_is_off() {
  TEST_ASSERT_EQUAL_UINT32(0, lit(at(5500.0f, 0, false)));
  TEST_ASSERT_EQUAL_UINT32(0, lit(at(7000.0f, 0, false)));
}

namespace {

// What Node C receives: Node A's 0x100 and the dash's 0x400.
void sendRpm(dash::ShiftRemote& r, uint16_t rpm, int64_t now_us,
             p914::SignalState state = p914::SignalState::kOk) {
  p914::EngineFast e;
  e.rpm = rpm;
  e.rpm_state = state;
  p914::CanFrame f;
  p914::packEngineFast(e, f);
  TEST_ASSERT_TRUE(r.onFrame(f, now_us));
}

void sendDash(dash::ShiftRemote& r, const p914::ShiftLightState& s, int64_t now_us) {
  p914::CanFrame f;
  p914::packShiftLight(s, f);
  TEST_ASSERT_TRUE(r.onFrame(f, now_us));
}

LedFrame shown(const dash::ShiftRemote& r, int64_t now_us) {
  LedFrame f;
  r.render(now_us, f);
  return f;
}

constexpr int64_t kS = 1000000;

}  // namespace

void test_remote_is_dark_until_something_arrives() {
  dash::ShiftRemote r;
  TEST_ASSERT_EQUAL_UINT32(0, lit(shown(r, kS)));
}

void test_remote_follows_rpm_and_goes_dark_when_it_stops() {
  dash::ShiftRemote r;
  sendRpm(r, 8100, 10 * kS);
  TEST_ASSERT_EQUAL_UINT32(28, lit(shown(r, 10 * kS)));
  TEST_ASSERT_EQUAL_UINT32(0, lit(shown(r, 10 * kS + 200000)));  // stale
  sendRpm(r, 8100, 11 * kS, p914::SignalState::kStale);
  TEST_ASSERT_EQUAL_UINT32(0, lit(shown(r, 11 * kS)));
  // Fault = over Node A's limit (8500), value kept: the strip stays full.
  sendRpm(r, 9000, 11 * kS + 500000, p914::SignalState::kFault);
  TEST_ASSERT_EQUAL_UINT32(28, lit(shown(r, 11 * kS + 500000)));
  sendRpm(r, 0, 12 * kS);
  TEST_ASSERT_EQUAL_UINT32(0, lit(shown(r, 12 * kS)));
}

void test_remote_sweeps_when_the_dash_starts_talking() {
  dash::ShiftRemote r;
  const p914::ShiftLightState s;
  sendDash(r, s, 10 * kS);
  TEST_ASSERT_EQUAL_UINT32(28, lit(shown(r, 10 * kS + 700000)));  // held full
  sendDash(r, s, 11 * kS);  // still talking: no second sweep
  TEST_ASSERT_EQUAL_UINT32(0, lit(shown(r, 11 * kS + 100000)));
  sendDash(r, s, 20 * kS);  // dash and strip powered up again
  TEST_ASSERT_TRUE(lit(shown(r, 20 * kS + 100000)) > 0);
}

void test_remote_switched_off_still_flashes_alerts() {
  dash::ShiftRemote r;
  p914::ShiftLightState s;
  s.enabled = false;
  sendDash(r, s, 10 * kS);
  sendRpm(r, 5000, 13 * kS);
  sendDash(r, s, 13 * kS);
  sendDash(r, s, 13 * kS + 100000);
  sendRpm(r, 5000, 14 * kS);
  sendDash(r, s, 14 * kS);
  TEST_ASSERT_EQUAL_UINT32(0, lit(shown(r, 14 * kS)));
  s.alert_override = true;
  s.alert_red = true;
  s.brightness_pct = 5;
  sendDash(r, s, 14 * kS);
  // Full brightness, limited only by the 2 A strip current cap.
  const LedFrame f = shown(r, 14 * kS);
  TEST_ASSERT_EQUAL_UINT32(28, lit(f));
  TEST_ASSERT_EQUAL_UINT8(255, f.led[0].r);
  s.alert_red = false;
  sendDash(r, s, 14 * kS + 50000);
  TEST_ASSERT_EQUAL_UINT32(0, lit(shown(r, 14 * kS + 50000)));
}

void test_remote_drops_the_alert_when_the_dash_goes_silent() {
  dash::ShiftRemote r;
  p914::ShiftLightState s;
  s.alert_override = true;
  s.alert_red = true;
  sendDash(r, s, 10 * kS);
  sendRpm(r, 5000, 11 * kS);
  // 1 s after the last dash frame: the normal pattern, 18 LEDs at 5000 rpm.
  TEST_ASSERT_EQUAL_UINT32(18, lit(shown(r, 11 * kS)));
  TEST_ASSERT_FALSE(r.dashHeard(11 * kS));
}

void test_remote_follows_the_dash_alert_engine() {
  Bench b;
  b.car.rpm = 5000;
  b.car.oil_psi = 3.0f;
  b.run(4100 + 1000);  // 3 s running delay + 1 s hold
  const dash::AlertView v = b.view();
  TEST_ASSERT_TRUE(v.leds_override);
  dash::ShiftRemote r;
  p914::ShiftLightState s;
  s.alert_override = v.leds_override;
  s.alert_red = v.leds_red;
  sendDash(r, s, b.now_us);
  TEST_ASSERT_TRUE(all(shown(r, b.now_us), v.leds_red ? colour::kRed : colour::kOff));
}

void test_boot_sweep() {
  LedFrame f;
  TEST_ASSERT_TRUE(dash::bootSweep(kCfg, 0, f));
  TEST_ASSERT_EQUAL_UINT32(2, lit(f));
  TEST_ASSERT_TRUE(dash::bootSweep(kCfg, 250000, f));
  TEST_ASSERT_EQUAL_UINT32(16, lit(f));
  TEST_ASSERT_TRUE(dash::bootSweep(kCfg, 600000, f));
  TEST_ASSERT_EQUAL_UINT32(28, lit(f));
  TEST_ASSERT_FALSE(dash::bootSweep(kCfg, 1000000, f));
  TEST_ASSERT_EQUAL_UINT32(0, lit(f));
}

void test_current_estimate_and_cap() {
  LedFrame f;
  for (Rgb& c : f.led) c = Rgb{255, 255, 255};
  TEST_ASSERT_EQUAL_UINT32(28 * 60 + 28, dash::estimateCurrentMa(f));
  dash::applyBrightness(f, 255, 300);
  TEST_ASSERT_TRUE(dash::estimateCurrentMa(f) <= 300);
  TEST_ASSERT_TRUE(f.led[0].r > 0);

  // Night level: already under the cap, scaled by level only
  LedFrame n;
  for (Rgb& c : n.led) c = colour::kRed;
  dash::applyBrightness(n, kCfg.night_level, kCfg.max_current_ma);
  TEST_ASSERT_EQUAL_UINT8(40, n.led[0].r);
  TEST_ASSERT_EQUAL_UINT8(0, n.led[0].g);

  // Default cap 2000 mA: the whole strip red or even white at full brightness fits
  // untouched (28 white LEDs are about 1.7 A).
  LedFrame white;
  for (Rgb& c : white.led) c = Rgb{255, 255, 255};
  dash::applyBrightness(white, kCfg.day_level, kCfg.max_current_ma);
  TEST_ASSERT_EQUAL_UINT8(255, white.led[0].r);
  TEST_ASSERT_TRUE(dash::estimateCurrentMa(white) <= kCfg.max_current_ma);
}

void test_brightness_percent_to_level() {
  TEST_ASSERT_EQUAL_UINT8(255, dash::brightnessLevel(100));
  TEST_ASSERT_EQUAL_UINT8(13, dash::brightnessLevel(5));
  TEST_ASSERT_EQUAL_UINT8(128, dash::brightnessLevel(50));
  // Out-of-range values (corrupt save) are clamped, never black or over the maximum.
  TEST_ASSERT_EQUAL_UINT8(13, dash::brightnessLevel(0));
  TEST_ASSERT_EQUAL_UINT8(255, dash::brightnessLevel(250));
  TEST_ASSERT_EQUAL_UINT8(5, dash::clampBrightnessPct(-3));
  TEST_ASSERT_EQUAL_UINT8(100, dash::clampBrightnessPct(1000));
  const dash::LightSettings defaults;
  TEST_ASSERT_TRUE(defaults.enabled);
  TEST_ASSERT_EQUAL_UINT8(100, defaults.brightness_pct);
}

void test_pack_grb_order_for_the_ws2812b() {
  LedFrame f;
  f.led[0] = Rgb{1, 2, 3};
  f.led[27] = Rgb{10, 20, 30};
  uint8_t out[dash::kLedBytes];
  TEST_ASSERT_EQUAL_UINT32(84, dash::packGrb(f, out, sizeof(out)));
  // Green first, then red, then blue; LED 0 first.
  TEST_ASSERT_EQUAL_UINT8(2, out[0]);
  TEST_ASSERT_EQUAL_UINT8(1, out[1]);
  TEST_ASSERT_EQUAL_UINT8(3, out[2]);
  TEST_ASSERT_EQUAL_UINT8(0, out[3]);
  TEST_ASSERT_EQUAL_UINT8(20, out[81]);
  TEST_ASSERT_EQUAL_UINT8(10, out[82]);
  TEST_ASSERT_EQUAL_UINT8(30, out[83]);
}

void test_pack_grb_refuses_a_small_buffer() {
  LedFrame f;
  uint8_t out[dash::kLedBytes - 1];
  TEST_ASSERT_EQUAL_UINT32(0, dash::packGrb(f, out, sizeof(out)));
  TEST_ASSERT_EQUAL_UINT32(0, dash::packGrb(f, nullptr, 48));
}

void test_screen_brightness_is_clamped() {
  TEST_ASSERT_EQUAL_UINT8(10, dash::clampScreenPct(0));
  TEST_ASSERT_EQUAL_UINT8(10, dash::clampScreenPct(-5));
  TEST_ASSERT_EQUAL_UINT8(55, dash::clampScreenPct(55));
  TEST_ASSERT_EQUAL_UINT8(100, dash::clampScreenPct(250));
  TEST_ASSERT_EQUAL_UINT8(80, dash::LightSettings{}.screen_pct);
}

void test_flashing_alert_is_not_dimmed() {
  TEST_ASSERT_EQUAL_UINT8(10, dash::backlightPct(10, false));
  TEST_ASSERT_EQUAL_UINT8(80, dash::backlightPct(10, true));
  TEST_ASSERT_EQUAL_UINT8(100, dash::backlightPct(100, true));
}

void test_startup_check_time_is_clamped() {
  TEST_ASSERT_EQUAL_UINT8(3, dash::clampStartupCheckS(0));
  TEST_ASSERT_EQUAL_UINT8(3, dash::clampStartupCheckS(-5));
  TEST_ASSERT_EQUAL_UINT8(5, dash::clampStartupCheckS(5));
  TEST_ASSERT_EQUAL_UINT8(20, dash::clampStartupCheckS(20));
  TEST_ASSERT_EQUAL_UINT8(20, dash::clampStartupCheckS(200));
  TEST_ASSERT_EQUAL_UINT8(5, dash::LightSettings{}.startup_check_s);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_startup_check_time_is_clamped);
  RUN_TEST(test_screen_brightness_is_clamped);
  RUN_TEST(test_flashing_alert_is_not_dimmed);
  RUN_TEST(test_off_below_fill_start);
  RUN_TEST(test_one_pair_per_464_rpm);
  RUN_TEST(test_next_pair_fades_in);
  RUN_TEST(test_fill_grows_from_both_ends_inwards);
  RUN_TEST(test_fill_colours_green_yellow_red);
  RUN_TEST(test_no_flash_and_no_jump_at_6500);
  RUN_TEST(test_switched_off_shows_nothing);
  RUN_TEST(test_invalid_rpm_is_off);
  RUN_TEST(test_remote_is_dark_until_something_arrives);
  RUN_TEST(test_remote_follows_rpm_and_goes_dark_when_it_stops);
  RUN_TEST(test_remote_sweeps_when_the_dash_starts_talking);
  RUN_TEST(test_remote_switched_off_still_flashes_alerts);
  RUN_TEST(test_remote_drops_the_alert_when_the_dash_goes_silent);
  RUN_TEST(test_remote_follows_the_dash_alert_engine);
  RUN_TEST(test_boot_sweep);
  RUN_TEST(test_current_estimate_and_cap);
  RUN_TEST(test_brightness_percent_to_level);
  RUN_TEST(test_pack_grb_order_for_the_ws2812b);
  RUN_TEST(test_pack_grb_refuses_a_small_buffer);
  return UNITY_END();
}
