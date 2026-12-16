// Native unit tests for lib/p914_knock: TPIC8101 commands, tables and
// read-back, listening window timing, background learning, knock detection,
// the knock level and the monitor's bank alternation and fault states.
// No hardware calls.
//
// Run with: pio test -e native
#include <math.h>
#include <unity.h>

#include <knock_logic.h>
#include <tpic8101.h>

using p914::KnockLevel;
using p914::SignalState;

namespace {

// Same defaults as src/node_e/knock_config.h (the test cannot include it: it
// pulls in the board-side headers).
knock::Settings defaults() {
  knock::Settings s;
  s.installed[0] = true;
  s.installed[1] = true;
  s.window_start_deg = 20.0f;
  s.window_end_deg = 80.0f;
  s.band_hz = 5480.0f;
  s.gain = 1.0f;
  s.threshold_ratio = 2.0f;
  s.min_rpm = 1500.0f;
  s.max_rpm = 7000.0f;
  return s;
}

constexpr uint32_t k3000RpmPeriodUs = 10000;  // 2 sparks per rev

// Run the monitor for `sparks` sparks at 3000 rpm, feeding `raw(bank, i)`.
template <typename F>
int64_t run(knock::Monitor& m, int64_t t_us, int sparks, F raw) {
  for (int i = 0; i < sparks; ++i) {
    t_us += k3000RpmPeriodUs;
    const knock::SparkPlan p = m.planSpark(k3000RpmPeriodUs, t_us);
    if (p.open) m.onReading(p.bank, raw(p.bank, i), t_us + 5000);
    m.tick(t_us + 5000);
  }
  return t_us;
}

knock::Monitor readyMonitor() {
  knock::Monitor m;
  m.setSettings(defaults());
  m.setChipOk(true);
  return m;
}

}  // namespace

void setUp() {}
void tearDown() {}

// ---------------------------------------------------------------------------
// TPIC8101
// ---------------------------------------------------------------------------
void test_command_bytes() {
  TEST_ASSERT_EQUAL_HEX8(0x23, tpic8101::bandPass(35));
  TEST_ASSERT_EQUAL_HEX8(0x8E, tpic8101::gain(14));
  TEST_ASSERT_EQUAL_HEX8(0xCA, tpic8101::integrator(10));
  TEST_ASSERT_EQUAL_HEX8(0xE0, tpic8101::channel(0));
  TEST_ASSERT_EQUAL_HEX8(0xE1, tpic8101::channel(1));
  TEST_ASSERT_EQUAL_HEX8(0x46, tpic8101::prescaler(3));  // 8 MHz
  TEST_ASSERT_EQUAL_HEX8(0x71, tpic8101::kAdvancedMode);
  TEST_ASSERT_EQUAL_HEX8(0x8E, tpic8101::kAdvancedModeReply);
}

void test_prescaler_codes() {
  TEST_ASSERT_EQUAL_INT(0, tpic8101::prescalerCode(4000000));
  TEST_ASSERT_EQUAL_INT(3, tpic8101::prescalerCode(8000000));
  TEST_ASSERT_EQUAL_INT(8, tpic8101::prescalerCode(24000000));
  TEST_ASSERT_EQUAL_INT(-1, tpic8101::prescalerCode(7000000));
}

void test_tables_and_lookups() {
  TEST_ASSERT_EQUAL_UINT16(1220, tpic8101::kBandHz[0]);
  TEST_ASSERT_EQUAL_UINT16(19980, tpic8101::kBandHz[63]);
  TEST_ASSERT_EQUAL_UINT16(2000, tpic8101::kGainX1000[0]);
  TEST_ASSERT_EQUAL_UINT16(1000, tpic8101::kGainX1000[14]);
  TEST_ASSERT_EQUAL_UINT16(111, tpic8101::kGainX1000[63]);
  TEST_ASSERT_EQUAL_UINT16(40, tpic8101::kIntegratorUs[0]);
  TEST_ASSERT_EQUAL_UINT16(600, tpic8101::kIntegratorUs[31]);
  // Tables are monotonic, so nearest-value lookups make sense.
  for (size_t i = 1; i < tpic8101::kBandCount; ++i) {
    TEST_ASSERT_TRUE(tpic8101::kBandHz[i] > tpic8101::kBandHz[i - 1]);
  }
  for (size_t i = 1; i < tpic8101::kGainCount; ++i) {
    TEST_ASSERT_TRUE(tpic8101::kGainX1000[i] < tpic8101::kGainX1000[i - 1]);
  }
  for (size_t i = 1; i < tpic8101::kIntegratorCount; ++i) {
    TEST_ASSERT_TRUE(tpic8101::kIntegratorUs[i] > tpic8101::kIntegratorUs[i - 1]);
  }
  TEST_ASSERT_EQUAL_UINT8(35, tpic8101::bandIndexForHz(5480.0f));
  TEST_ASSERT_EQUAL_UINT8(35, tpic8101::bandIndexForHz(5420.0f));
  TEST_ASSERT_EQUAL_UINT8(0, tpic8101::bandIndexForHz(100.0f));
  TEST_ASSERT_EQUAL_UINT8(63, tpic8101::bandIndexForHz(50000.0f));
  TEST_ASSERT_EQUAL_UINT8(14, tpic8101::gainIndexFor(1.0f));
  TEST_ASSERT_EQUAL_UINT8(0, tpic8101::gainIndexFor(2.0f));
  TEST_ASSERT_EQUAL_UINT8(10, tpic8101::integratorIndexForUs(102.0f));
}

void test_integrator_decode() {
  TEST_ASSERT_EQUAL_INT(0, tpic8101::decodeIntegrator(0x00, 0x00));
  TEST_ASSERT_EQUAL_INT(0x2A5, tpic8101::decodeIntegrator(0xA5, 0x80));
  TEST_ASSERT_EQUAL_INT(1023, tpic8101::decodeIntegrator(0xFF, 0xC0));
  // A missing chip on a pulled-up line reads all ones; stray low bits too.
  TEST_ASSERT_EQUAL_INT(-1, tpic8101::decodeIntegrator(0xFF, 0xFF));
  TEST_ASSERT_EQUAL_INT(-1, tpic8101::decodeIntegrator(0x10, 0x01));
}

void test_knock_frequency_for_bore() {
  // James's 103 mm bore: about 5.4 kHz, nearest chip setting 5.48 kHz.
  const float f = tpic8101::knockFrequencyHz(103.0f);
  TEST_ASSERT_FLOAT_WITHIN(60.0f, 5405.0f, f);
  TEST_ASSERT_EQUAL_UINT8(35, tpic8101::bandIndexForHz(f));
  TEST_ASSERT_EQUAL_FLOAT(0.0f, tpic8101::knockFrequencyHz(0.0f));
  // 60 degree window at 3000 rpm (10 ms between sparks): 3.33 ms -> ~106 us.
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 106.1f, tpic8101::integratorUsForWindow(3333.3f));
}

// ---------------------------------------------------------------------------
// Window and settings
// ---------------------------------------------------------------------------
void test_window_timing() {
  // 3000 rpm: 10 ms between sparks, 180 degrees.
  knock::Window w = knock::windowFor(10000, 20.0f, 80.0f, 180.0f);
  TEST_ASSERT_EQUAL_UINT32(1111, w.open_after_spark_us);
  TEST_ASSERT_EQUAL_UINT32(3333, w.length_us);
  // 6000 rpm halves both.
  w = knock::windowFor(5000, 20.0f, 80.0f, 180.0f);
  TEST_ASSERT_EQUAL_UINT32(556, w.open_after_spark_us);
  TEST_ASSERT_EQUAL_UINT32(1667, w.length_us);
  // Nonsense gives an empty window.
  w = knock::windowFor(0, 20.0f, 80.0f, 180.0f);
  TEST_ASSERT_EQUAL_UINT32(0, w.length_us);
  w = knock::windowFor(10000, 80.0f, 20.0f, 180.0f);
  TEST_ASSERT_EQUAL_UINT32(0, w.length_us);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 3000.0f, knock::rpmFromSparkPeriod(10000, 2.0f));
  TEST_ASSERT_EQUAL_FLOAT(0.0f, knock::rpmFromSparkPeriod(0, 2.0f));
}

void test_settings_validation() {
  const char* why = nullptr;
  knock::Settings s = defaults();
  TEST_ASSERT_TRUE(knock::validSettings(s, 180.0f, &why));
  TEST_ASSERT_NULL(why);
  s.window_end_deg = 175.0f;  // too close to the next spark
  TEST_ASSERT_FALSE(knock::validSettings(s, 180.0f, &why));
  TEST_ASSERT_NOT_NULL(why);
  s = defaults();
  s.window_end_deg = 25.0f;  // too short
  TEST_ASSERT_FALSE(knock::validSettings(s, 180.0f, nullptr));
  s = defaults();
  s.threshold_ratio = 1.0f;
  TEST_ASSERT_FALSE(knock::validSettings(s, 180.0f, nullptr));
  s = defaults();
  s.min_rpm = 8000.0f;
  TEST_ASSERT_FALSE(knock::validSettings(s, 180.0f, nullptr));
  s = defaults();
  s.gain = 3.0f;
  TEST_ASSERT_FALSE(knock::validSettings(s, 180.0f, nullptr));
  s = defaults();
  s.band_hz = 500.0f;
  TEST_ASSERT_FALSE(knock::validSettings(s, 180.0f, nullptr));
}

// ---------------------------------------------------------------------------
// Detector
// ---------------------------------------------------------------------------
void test_detector_learns_then_flags_knock() {
  knock::BankDetector d;
  for (int i = 0; i < 8; ++i) {
    TEST_ASSERT_TRUE(d.learning());
    const knock::Detection r = d.update(100, 3000.0f, 2.0f);
    TEST_ASSERT_FALSE(r.knock);  // never while learning
  }
  TEST_ASSERT_FALSE(d.learning());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, d.background());

  knock::Detection r = d.update(150, 3000.0f, 2.0f);
  TEST_ASSERT_FALSE(r.knock);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.5f, r.ratio);
  r = d.update(250, 3000.0f, 2.0f);
  TEST_ASSERT_TRUE(r.knock);
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 2.48f, r.ratio);
}

void test_detector_steady_knock_does_not_raise_background() {
  knock::BankDetector d;
  for (int i = 0; i < 8; ++i) d.update(100, 3000.0f, 2.0f);
  const float bg = d.background();
  for (int i = 0; i < 500; ++i) TEST_ASSERT_TRUE(d.update(400, 3000.0f, 2.0f).knock);
  TEST_ASSERT_EQUAL_FLOAT(bg, d.background());
}

void test_detector_rpm_bins_learn_separately() {
  knock::BankDetector d;
  for (int i = 0; i < 8; ++i) d.update(100, 2000.0f, 2.0f);
  TEST_ASSERT_FALSE(d.learning());
  // A new speed range is louder; it learns first instead of flagging knock.
  for (int i = 0; i < 8; ++i) {
    const knock::Detection r = d.update(300, 5200.0f, 2.0f);
    TEST_ASSERT_FALSE(r.knock);
  }
  TEST_ASSERT_FALSE(d.learning());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 300.0f, d.background());
  // Back at 2000 rpm the quiet background is still there.
  TEST_ASSERT_TRUE(d.update(300, 2000.0f, 2.0f).knock);
}

void test_detector_no_signal() {
  knock::BankDetector d;
  for (int i = 0; i < 99; ++i) d.update(1, 3000.0f, 2.0f);
  TEST_ASSERT_FALSE(d.noSignal());
  d.update(0, 3000.0f, 2.0f);
  TEST_ASSERT_TRUE(d.noSignal());
  // A quiet sensor never flags knock, even on a spike.
  TEST_ASSERT_FALSE(d.update(3, 3000.0f, 2.0f).knock);
  d.update(50, 3000.0f, 2.0f);  // signal back
  TEST_ASSERT_FALSE(d.noSignal());
}

// ---------------------------------------------------------------------------
// Level
// ---------------------------------------------------------------------------
void test_level_single_knock_then_none() {
  knock::LevelTracker l;
  TEST_ASSERT_EQUAL(KnockLevel::kNone, l.update(0));
  l.onEvent(1000);
  TEST_ASSERT_EQUAL(KnockLevel::kKnock, l.update(2000));
  TEST_ASSERT_EQUAL(KnockLevel::kKnock, l.update(900000));
  TEST_ASSERT_EQUAL(KnockLevel::kNone, l.update(1200000));
}

void test_level_heavy_after_hold_and_clears() {
  knock::LevelTracker l;
  int64_t t = 0;
  // 5 events a second, every 200 ms.
  for (; t < 1900000; t += 200000) {
    l.onEvent(t);
    TEST_ASSERT_NOT_EQUAL(KnockLevel::kHeavy, l.update(t));
  }
  for (; t < 3400000; t += 200000) {
    l.onEvent(t);
    l.update(t);
  }
  TEST_ASSERT_EQUAL(KnockLevel::kHeavy, l.update(t));
  // Knock stops: heavy holds for the clear time after the rate drops, then
  // goes back to none once the last second is quiet.
  t += 900000;
  TEST_ASSERT_EQUAL(KnockLevel::kHeavy, l.update(t));
  t += 1200000;
  TEST_ASSERT_EQUAL(KnockLevel::kNone, l.update(t));
  TEST_ASSERT_EQUAL_UINT32(0, l.eventsLastSecond());
}

void test_level_short_burst_is_not_heavy() {
  knock::LevelTracker l;
  for (int64_t t = 0; t < 1000000; t += 100000) {
    l.onEvent(t);
    TEST_ASSERT_NOT_EQUAL(KnockLevel::kHeavy, l.update(t));
  }
  TEST_ASSERT_EQUAL(KnockLevel::kNone, l.update(3000000));
}

// ---------------------------------------------------------------------------
// Monitor
// ---------------------------------------------------------------------------
void test_monitor_alternates_banks() {
  knock::Monitor m = readyMonitor();
  knock::SparkPlan a = m.planSpark(k3000RpmPeriodUs, 10000);
  knock::SparkPlan b = m.planSpark(k3000RpmPeriodUs, 20000);
  knock::SparkPlan c = m.planSpark(k3000RpmPeriodUs, 30000);
  TEST_ASSERT_TRUE(a.open && b.open && c.open);
  TEST_ASSERT_EQUAL_UINT8(0, a.bank);
  TEST_ASSERT_EQUAL_UINT8(1, b.bank);
  TEST_ASSERT_EQUAL_UINT8(0, c.bank);
  TEST_ASSERT_EQUAL_UINT32(1111, a.window.open_after_spark_us);
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 3000.0f, a.rpm);

  // Only bank 2 fitted: every window listens to it.
  knock::Settings s = defaults();
  s.installed[0] = false;
  m.setSettings(s);
  TEST_ASSERT_EQUAL_UINT8(1, m.planSpark(k3000RpmPeriodUs, 40000).bank);
  TEST_ASSERT_EQUAL_UINT8(1, m.planSpark(k3000RpmPeriodUs, 50000).bank);
  TEST_ASSERT_EQUAL(SignalState::kNotFitted, m.bank(0).state);
}

void test_monitor_rpm_range_and_stop() {
  knock::Monitor m = readyMonitor();
  // 1000 rpm: below the range, no window.
  TEST_ASSERT_FALSE(m.planSpark(30000, 30000).open);
  TEST_ASSERT_FALSE(m.monitoring());
  // 7500 rpm: above.
  TEST_ASSERT_FALSE(m.planSpark(4000, 34000).open);
  // First spark after a stop has no period.
  TEST_ASSERT_FALSE(m.planSpark(0, 40000).open);
  TEST_ASSERT_TRUE(m.planSpark(k3000RpmPeriodUs, 50000).open);
  TEST_ASSERT_TRUE(m.monitoring());
  m.tick(50000 + 300000);  // no spark for 300 ms
  TEST_ASSERT_FALSE(m.monitoring());
  TEST_ASSERT_EQUAL_FLOAT(0.0f, m.rpm());
  TEST_ASSERT_EQUAL(SignalState::kStale, m.bank(0).state);
  TEST_ASSERT_TRUE(m.diagBits(false) & p914::knock_diag::kOutsideRpm);
}

void test_monitor_states_learning_ok_knock() {
  knock::Monitor m = readyMonitor();
  TEST_ASSERT_EQUAL(SignalState::kStale, m.bank(0).state);
  int64_t t = run(m, 0, 20, [](uint8_t, int) { return 100; });
  TEST_ASSERT_EQUAL(SignalState::kOk, m.bank(0).state);
  TEST_ASSERT_EQUAL(SignalState::kOk, m.bank(1).state);
  TEST_ASSERT_EQUAL(KnockLevel::kNone, m.level());
  TEST_ASSERT_EQUAL_UINT8(0, m.events(0));
  TEST_ASSERT_EQUAL_HEX8(0, m.diagBits(false));

  // Bank 2 knocks on every one of its windows for 3 s: heavy.
  t = run(m, t, 600, [](uint8_t bank, int) { return bank == 1 ? 400 : 100; });
  TEST_ASSERT_EQUAL_UINT8(0, m.events(0));
  TEST_ASSERT_EQUAL_UINT8(300 % 256, m.events(1));  // wraps
  TEST_ASSERT_EQUAL(KnockLevel::kHeavy, m.level());
}

void test_monitor_chip_faults() {
  knock::Monitor m;
  m.setSettings(defaults());
  // Chip never answered at boot: no windows, both banks fault.
  TEST_ASSERT_FALSE(m.planSpark(k3000RpmPeriodUs, 10000).open);
  TEST_ASSERT_EQUAL(SignalState::kFault, m.bank(0).state);
  TEST_ASSERT_TRUE(m.diagBits(false) & p914::knock_diag::kChipNoAnswer);

  m.setChipOk(true);
  TEST_ASSERT_TRUE(m.planSpark(k3000RpmPeriodUs, 20000).open);
  // Three bad reads in a row take it out again.
  m.onReading(0, -1, 21000);
  m.onReading(1, -1, 22000);
  TEST_ASSERT_TRUE(m.chipOk());
  m.onReading(0, -1, 23000);
  TEST_ASSERT_FALSE(m.chipOk());
  TEST_ASSERT_EQUAL(SignalState::kFault, m.bank(1).state);
}

void test_monitor_no_signal_bank() {
  knock::Monitor m = readyMonitor();
  run(m, 0, 400, [](uint8_t bank, int) { return bank == 0 ? 0 : 100; });
  TEST_ASSERT_EQUAL(SignalState::kFault, m.bank(0).state);
  TEST_ASSERT_EQUAL(SignalState::kOk, m.bank(1).state);
  const uint8_t bits = m.diagBits(true);
  TEST_ASSERT_TRUE(bits & p914::knock_diag::kBank1NoSignal);
  TEST_ASSERT_FALSE(bits & p914::knock_diag::kBank2NoSignal);
  TEST_ASSERT_TRUE(bits & p914::knock_diag::kWindowMissed);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_command_bytes);
  RUN_TEST(test_prescaler_codes);
  RUN_TEST(test_tables_and_lookups);
  RUN_TEST(test_integrator_decode);
  RUN_TEST(test_knock_frequency_for_bore);
  RUN_TEST(test_window_timing);
  RUN_TEST(test_settings_validation);
  RUN_TEST(test_detector_learns_then_flags_knock);
  RUN_TEST(test_detector_steady_knock_does_not_raise_background);
  RUN_TEST(test_detector_rpm_bins_learn_separately);
  RUN_TEST(test_detector_no_signal);
  RUN_TEST(test_level_single_knock_then_none);
  RUN_TEST(test_level_heavy_after_hold_and_clears);
  RUN_TEST(test_level_short_burst_is_not_heavy);
  RUN_TEST(test_monitor_alternates_banks);
  RUN_TEST(test_monitor_rpm_range_and_stop);
  RUN_TEST(test_monitor_states_learning_ok_knock);
  RUN_TEST(test_monitor_chip_faults);
  RUN_TEST(test_monitor_no_signal_bank);
  return UNITY_END();
}
