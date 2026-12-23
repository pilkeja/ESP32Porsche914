// Native unit tests for lib/p914_resistive: divider maths, sender tables
// (VDO oil temperature NTC, VDO fuel float), calibration limits, fault
// detection and debounce, filtering, the ADS1115 register maths, and the
// sender presets (240-33 and 0-90 ohm fuel, Bosch NTC, beta-model NTC).
// No hardware calls.
//
// Run with: pio test -e native
#include <math.h>
#include <unity.h>

#include <resistive_math.h>

using p914::SignalState;
namespace fault = p914::fault;

namespace {

// Same values as src/node_a/config.h (the test cannot include it: it pulls in the
// board-side headers).
constexpr float kPullUp = 1000.0f;
constexpr float kRef = 3300.0f;

constexpr resistive::Point kOilTable[] = {
    {11.4f, 150.0f}, {22.4f, 120.0f}, {38.5f, 100.0f}, {70.1f, 80.0f},
    {134.0f, 60.0f}, {291.5f, 40.0f}, {700.0f, 20.0f}, {1900.0f, 0.0f},
};
constexpr resistive::Point kFuelTable[] = {{10.0f, 0.0f}, {180.0f, 100.0f}};

constexpr resistive::ChannelConfig kOil = {
    kOilTable, 8, true, kPullUp, 20000.0f, 3.0f, -30.0f, 160.0f, -30.0f, 160.0f, 0.3f, 3};
constexpr resistive::ChannelConfig kFuel = {
    kFuelTable, 2, false, kPullUp, 400.0f, 3.0f, -10.0f, 110.0f, 0.0f, 100.0f, 0.03f, 3};

constexpr resistive::Point kFuel240Table[] = {{33.0f, 100.0f}, {240.0f, 0.0f}};
constexpr resistive::ChannelConfig kFuel240 = {
    kFuel240Table, 2, false, kPullUp, 400.0f, 10.0f, -10.0f, 110.0f, 0.0f, 100.0f, 0.03f, 3};
constexpr resistive::Point kFuel090Table[] = {{0.0f, 0.0f}, {90.0f, 100.0f}};
constexpr resistive::ChannelConfig kFuel090 = {
    kFuel090Table, 2, false, kPullUp, 200.0f, 0.0f, -10.0f, 110.0f, 0.0f, 100.0f, 0.03f, 3};
constexpr resistive::Point kBoschTable[] = {
    {57.7f, 150.0f},  {89.3f, 130.0f},  {113.0f, 120.0f}, {186.0f, 100.0f},
    {323.0f, 80.0f},  {596.0f, 60.0f},  {1175.0f, 40.0f}, {2500.0f, 20.0f},
    {5896.0f, 0.0f},  {15462.0f, -20.0f}, {45313.0f, -40.0f},
};
constexpr resistive::ChannelConfig kBosch = {
    kBoschTable, 11, true, kPullUp, 100000.0f, 10.0f, -30.0f, 160.0f, -30.0f, 160.0f, 0.3f, 3};
// GM-style coolant sender, used for the oil temperature preset "gm" and the
// transmission temperature (config.h kTransGmSender).
constexpr resistive::Point kGmTable[] = {
    {50.0f, 150.0f},   {100.0f, 120.0f},  {177.0f, 100.0f},  {332.0f, 80.0f},
    {667.0f, 60.0f},   {1459.0f, 40.0f},  {3520.0f, 20.0f},  {9420.0f, 0.0f},
    {28680.0f, -20.0f}, {100700.0f, -40.0f},
};
constexpr resistive::ChannelConfig kTransGm = {
    kGmTable, 10, true, kPullUp, 150000.0f, 10.0f, -30.0f, 160.0f, -30.0f, 160.0f, 0.3f, 3};
constexpr resistive::ChannelConfig kBetaBase = {
    nullptr, 0, true, kPullUp, 0.0f, 0.0f, -30.0f, 160.0f, -30.0f, 160.0f, 0.3f, 3};

constexpr resistive::Calibration kNoCal{};

// Sender voltage for a sender resistance on the 1 k pull-up.
float mvFor(float ohms, float ref = kRef) { return ref * ohms / (ohms + kPullUp); }

resistive::Result settle(resistive::Processor& p, float ohms,
                         const resistive::Calibration& cal = kNoCal) {
  resistive::Result r;
  for (int i = 0; i < 400; ++i) r = p.update(mvFor(ohms), kRef, cal);
  return r;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_sender_ohms_from_divider() {
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 1000.0f, resistive::senderOhms(1650.0f, 3300.0f, kPullUp));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, resistive::senderOhms(300.0f, 3300.0f, kPullUp));
  // Ratiometric: the same ohms whatever the rail.
  TEST_ASSERT_FLOAT_WITHIN(0.05f, 70.1f, resistive::senderOhms(mvFor(70.1f, 3100.0f), 3100.0f, kPullUp));
  TEST_ASSERT_EQUAL_FLOAT(0.0f, resistive::senderOhms(-2.0f, 3300.0f, kPullUp));
  TEST_ASSERT_TRUE(isinf(resistive::senderOhms(3300.0f, 3300.0f, kPullUp)));
  TEST_ASSERT_TRUE(isnan(resistive::senderOhms(NAN, 3300.0f, kPullUp)));
  TEST_ASSERT_TRUE(isnan(resistive::senderOhms(100.0f, 0.0f, kPullUp)));
}

void test_table_valid() {
  TEST_ASSERT_TRUE(resistive::tableValid(kOil));
  TEST_ASSERT_TRUE(resistive::tableValid(kFuel));
  static constexpr resistive::Point kBad[] = {{10.0f, 0.0f}, {10.0f, 100.0f}};
  const resistive::ChannelConfig bad = {kBad, 2, false, kPullUp, 400.0f, 3.0f,
                                        0.0f, 100.0f, 0.0f, 100.0f, 0.1f, 3};
  TEST_ASSERT_FALSE(resistive::tableValid(bad));
  TEST_ASSERT_TRUE(isnan(resistive::tableValue(50.0f, bad)));
  static constexpr resistive::Point kZero[] = {{0.0f, 0.0f}, {10.0f, 100.0f}};
  const resistive::ChannelConfig zero_log = {kZero, 2, true, kPullUp, 400.0f, 3.0f,
                                             0.0f, 100.0f, 0.0f, 100.0f, 0.1f, 3};
  TEST_ASSERT_FALSE(resistive::tableValid(zero_log));
}

void test_oil_table_points_and_log_interpolation() {
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, resistive::tableValue(38.5f, kOil));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 40.0f, resistive::tableValue(291.5f, kOil));
  // Geometric mean of 38.5 and 70.1 ohms sits half way in log(ohms): 90 C.
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 90.0f, resistive::tableValue(sqrtf(38.5f * 70.1f), kOil));
  // Hotter than the table: extrapolated past 150 C, not stuck at 150.
  TEST_ASSERT_TRUE(resistive::tableValue(8.0f, kOil) > 155.0f);
  // Colder than the table: below 0 C.
  TEST_ASSERT_TRUE(resistive::tableValue(3000.0f, kOil) < 0.0f);
}

void test_fuel_table_linear() {
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, resistive::tableValue(10.0f, kFuel));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 50.0f, resistive::tableValue(95.0f, kFuel));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, resistive::tableValue(180.0f, kFuel));
}

void test_calibration_limits() {
  TEST_ASSERT_TRUE(resistive::calibrationValid(kNoCal, kOil));
  TEST_ASSERT_TRUE(resistive::calibrationValid({-5.0f, 1.0f}, kOil));
  TEST_ASSERT_FALSE(resistive::calibrationValid({0.0f, 0.4f}, kOil));
  TEST_ASSERT_FALSE(resistive::calibrationValid({0.0f, 2.5f}, kOil));
  // Oil span 150 C: offset up to 37.5 C. Fuel span 100 %: up to 25 %.
  TEST_ASSERT_TRUE(resistive::calibrationValid({37.0f, 1.0f}, kOil));
  TEST_ASSERT_FALSE(resistive::calibrationValid({26.0f, 1.0f}, kFuel));
  TEST_ASSERT_FALSE(resistive::calibrationValid({NAN, 1.0f}, kFuel));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 150.0f, resistive::tableSpan(kOil));
}

void test_oil_temperature_reading() {
  resistive::Processor p(kOil);
  const resistive::Result r = settle(p, 51.0f);  // about 90 C
  TEST_ASSERT_EQUAL(SignalState::kOk, r.state);
  TEST_ASSERT_TRUE(r.publish);
  TEST_ASSERT_EQUAL_HEX8(fault::kNone, r.faults);
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 90.0f, r.value);
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 51.0f, r.ohms);
}

void test_fuel_level_reading_and_calibration() {
  resistive::Processor p(kFuel);
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 50.0f, settle(p, 95.0f).value);
  resistive::Processor q(kFuel);
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 45.0f, settle(q, 95.0f, {-5.0f, 1.0f}).value);
  // Clamped into 0-100 % while still plausible.
  resistive::Processor e(kFuel);
  const resistive::Result r = settle(e, 8.0f);
  TEST_ASSERT_EQUAL(SignalState::kOk, r.state);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, r.value);
}

void test_open_circuit_debounced() {
  resistive::Processor p(kOil);
  settle(p, 51.0f);
  // Wire off: the pin sits at the reference.
  resistive::Result r = p.update(kRef, kRef, kNoCal);
  TEST_ASSERT_FALSE(r.publish);
  r = p.update(kRef, kRef, kNoCal);
  TEST_ASSERT_FALSE(r.publish);
  r = p.update(kRef, kRef, kNoCal);
  TEST_ASSERT_TRUE(r.publish);
  TEST_ASSERT_EQUAL(SignalState::kFault, r.state);
  TEST_ASSERT_EQUAL_HEX8(fault::kOpenCircuit, r.faults);
  TEST_ASSERT_TRUE(isnan(r.value));
}

void test_single_glitch_is_ignored() {
  resistive::Processor p(kFuel);
  settle(p, 95.0f);
  resistive::Result r = p.update(0.0f, kRef, kNoCal);  // one bad read
  TEST_ASSERT_FALSE(r.publish);
  r = p.update(mvFor(95.0f), kRef, kNoCal);
  TEST_ASSERT_TRUE(r.publish);
  TEST_ASSERT_EQUAL(SignalState::kOk, r.state);
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 50.0f, r.value);
}

void test_short_to_ground() {
  resistive::Processor p(kFuel);
  resistive::Result r;
  for (int i = 0; i < 3; ++i) r = p.update(mvFor(1.0f), kRef, kNoCal);
  TEST_ASSERT_EQUAL(SignalState::kFault, r.state);
  TEST_ASSERT_EQUAL_HEX8(fault::kShortCircuit, r.faults);
}

void test_out_of_range_keeps_value() {
  resistive::Processor p(kOil);
  resistive::Result r;
  for (int i = 0; i < 3; ++i) r = p.update(mvFor(5.0f), kRef, kNoCal);  // over 160 C
  TEST_ASSERT_EQUAL(SignalState::kFault, r.state);
  TEST_ASSERT_EQUAL_HEX8(fault::kOutOfRange, r.faults);
  TEST_ASSERT_TRUE(r.value > 160.0f);
}

void test_comm_error_debounced_and_recovery_is_instant() {
  resistive::Processor p(kOil);
  settle(p, 51.0f);
  resistive::Result r;
  for (int i = 0; i < 3; ++i) r = p.updateBad(fault::kCommError);
  TEST_ASSERT_EQUAL(SignalState::kFault, r.state);
  TEST_ASSERT_EQUAL_HEX8(fault::kCommError, r.faults);
  TEST_ASSERT_FALSE(p.hasValue());
  // Back: the true value at once, not filtered up from the old one.
  r = p.update(mvFor(291.5f), kRef, kNoCal);
  TEST_ASSERT_EQUAL(SignalState::kOk, r.state);
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 40.0f, r.value);
}

void test_fuel_filter_is_slow() {
  resistive::Processor p(kFuel);
  settle(p, 95.0f);  // 50 %
  const resistive::Result r = p.update(mvFor(180.0f), kRef, kNoCal);  // slosh to full
  TEST_ASSERT_TRUE(r.value < 52.0f);
}

void test_ads1115_start_word() {
  // AIN0, +-4.096 V, single shot, 128 SPS, comparator off: 0xC383.
  TEST_ASSERT_EQUAL_HEX16(0xC383, ads1115::startWord(0, ads1115::Pga::k4096mV, ads1115::Rate::k128));
  TEST_ASSERT_EQUAL_HEX16(0xE383, ads1115::startWord(2, ads1115::Pga::k4096mV, ads1115::Rate::k128));
  TEST_ASSERT_EQUAL_HEX16(0xD583, ads1115::startWord(1, ads1115::Pga::k2048mV, ads1115::Rate::k128));
}

void test_ads1115_conversion_done() {
  const uint16_t start = ads1115::startWord(1, ads1115::Pga::k4096mV, ads1115::Rate::k128);
  TEST_ASSERT_TRUE(ads1115::conversionDone(start, start));
  TEST_ASSERT_FALSE(ads1115::conversionDone(start & 0x7FFF, start));  // still converting
  // Power-on default (chip reset): AIN0-AIN1 differential, 2.048 V.
  TEST_ASSERT_FALSE(ads1115::conversionDone(0x8583, start));
  // Another input.
  TEST_ASSERT_FALSE(ads1115::conversionDone(ads1115::startWord(0, ads1115::Pga::k4096mV,
                                                               ads1115::Rate::k128),
                                            start));
}

void test_ads1115_counts_to_mv() {
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.125f, ads1115::countsToMv(1, ads1115::Pga::k4096mV));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 3300.0f, ads1115::countsToMv(26400, ads1115::Pga::k4096mV));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, -4096.0f, ads1115::countsToMv(-32768, ads1115::Pga::k4096mV));
  TEST_ASSERT_EQUAL_UINT32(8594, ads1115::conversionUs(ads1115::Rate::k128));
}

void test_fuel_240_33_preset() {
  TEST_ASSERT_TRUE(resistive::tableValid(kFuel240));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, resistive::tableValue(240.0f, kFuel240));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, resistive::tableValue(33.0f, kFuel240));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 50.0f, resistive::tableValue(136.5f, kFuel240));
  // Range check on the ADS1115: 33-240 ohm on 1 k from 3.3 V = 105-639 mV.
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 105.4f, mvFor(33.0f));
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 638.7f, mvFor(240.0f));
  resistive::Processor p(kFuel240);
  TEST_ASSERT_FLOAT_WITHIN(0.2f, 50.0f, settle(p, 136.5f).value);
  resistive::Processor s(kFuel240);
  resistive::Result r;
  for (int i = 0; i < 3; ++i) r = s.update(mvFor(2.0f), kRef, kNoCal);
  TEST_ASSERT_EQUAL_HEX8(fault::kShortCircuit, r.faults);
}

void test_fuel_0_90_preset_has_no_short_fault() {
  TEST_ASSERT_TRUE(resistive::tableValid(kFuel090));
  // 0-90 ohm = 0-272 mV: still about 2200 ADS1115 counts from empty to full.
  TEST_ASSERT_TRUE(mvFor(90.0f) / 0.125f > 2000.0f);
  resistive::Processor p(kFuel090);
  resistive::Result r = settle(p, 0.0f);  // empty tank is a dead short
  TEST_ASSERT_EQUAL(SignalState::kOk, r.state);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, r.value);
  resistive::Processor f(kFuel090);
  TEST_ASSERT_FLOAT_WITHIN(0.2f, 100.0f, settle(f, 90.0f).value);
  resistive::Processor o(kFuel090);
  for (int i = 0; i < 3; ++i) r = o.update(kRef, kRef, kNoCal);
  TEST_ASSERT_EQUAL_HEX8(fault::kOpenCircuit, r.faults);
}

void test_bosch_ntc_preset() {
  TEST_ASSERT_TRUE(resistive::tableValid(kBosch));
  resistive::Processor p(kBosch);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 100.0f, settle(p, 186.0f).value);
  resistive::Processor c(kBosch);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 20.0f, settle(c, 2500.0f).value);
  // -30 C (about 26 k) is still a reading, not an open wire.
  resistive::Processor cold(kBosch);
  const resistive::Result r = settle(cold, 26000.0f);
  TEST_ASSERT_EQUAL(SignalState::kOk, r.state);
  TEST_ASSERT_FLOAT_WITHIN(2.0f, -30.0f, r.value);
}

void test_transmission_temp_gm_sender() {
  TEST_ASSERT_TRUE(resistive::tableValid(kTransGm));
  // Gear oil range: cold start, warm, hot.
  resistive::Processor p(kTransGm);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 100.0f, settle(p, 177.0f).value);
  resistive::Processor warm(kTransGm);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 60.0f, settle(warm, 667.0f).value);
  resistive::Processor cold(kTransGm);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 20.0f, settle(cold, 3520.0f).value);
  // 130 C (about 75 ohm) is a reading; the sender voltage there is still far
  // from the rail, so the ADS1115 sees a usable 0.2 V.
  resistive::Processor hot(kTransGm);
  const resistive::Result r = settle(hot, 75.0f);
  TEST_ASSERT_EQUAL(SignalState::kOk, r.state);
  TEST_ASSERT_FLOAT_WITHIN(4.0f, 135.0f, r.value);
  TEST_ASSERT_TRUE(mvFor(75.0f) > 200.0f);
  // About 70 ADS1115 counts per degree at 100 C (0.125 mV per count).
  const float per_deg = (mvFor(177.0f) - mvFor(173.2f)) / 0.125f;  // 3.8 ohm per degree here
  TEST_ASSERT_TRUE(per_deg > 60.0f);
  // A wire off the sender is an open circuit, not a temperature.
  resistive::Processor open(kTransGm);
  resistive::Result o;
  for (int i = 0; i < 10; ++i) o = open.update(3290.0f, kRef, kNoCal);
  TEST_ASSERT_EQUAL(SignalState::kFault, o.state);
}

void test_beta_model() {
  TEST_ASSERT_TRUE(resistive::betaValid(2000.0f, 3500.0f));
  TEST_ASSERT_FALSE(resistive::betaValid(50.0f, 3500.0f));
  TEST_ASSERT_FALSE(resistive::betaValid(2000.0f, 9000.0f));
  TEST_ASSERT_FALSE(resistive::betaValid(NAN, 3500.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 2000.0f, resistive::betaOhms(2000.0f, 3500.0f, 25.0f));
  // 10k B3950 thermistor at 100 C: 10000 x exp(3950 x (1/373.15 - 1/298.15)) = 697.5 ohm.
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 697.5f, resistive::betaOhms(10000.0f, 3950.0f, 100.0f));
  resistive::Point t[resistive::kBetaPoints];
  TEST_ASSERT_TRUE(resistive::fillBetaTable(2000.0f, 3500.0f, -40.0f, 200.0f, t,
                                            resistive::kBetaPoints));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 200.0f, t[0].value);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, -40.0f, t[resistive::kBetaPoints - 1].value);
  for (size_t i = 1; i < resistive::kBetaPoints; ++i) TEST_ASSERT_TRUE(t[i].ohms > t[i - 1].ohms);
  TEST_ASSERT_FALSE(resistive::fillBetaTable(10.0f, 3500.0f, -40.0f, 200.0f, t, 13));
}

void test_beta_config_reads_back_its_curve() {
  resistive::Point buf[resistive::kBetaPoints];
  resistive::ChannelConfig c{};
  TEST_ASSERT_TRUE(resistive::betaConfig(2000.0f, 3500.0f, kBetaBase, buf, c));
  TEST_ASSERT_TRUE(resistive::tableValid(c));
  TEST_ASSERT_TRUE(c.open_above_ohms > resistive::betaOhms(2000.0f, 3500.0f, -40.0f));
  TEST_ASSERT_TRUE(c.short_below_ohms < resistive::betaOhms(2000.0f, 3500.0f, 200.0f));
  // Between table points (log interpolation of a beta curve): within 1 C.
  for (float t = -30.0f; t <= 150.0f; t += 7.0f) {
    const float ohms = resistive::betaOhms(2000.0f, 3500.0f, t);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, t, resistive::tableValue(ohms, c));
  }
  resistive::Processor p(c);
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 90.0f, settle(p, resistive::betaOhms(2000.0f, 3500.0f, 90.0f)).value);
  TEST_ASSERT_FALSE(resistive::betaConfig(2000.0f, 100.0f, kBetaBase, buf, c));
}

void test_configure_switches_sender() {
  resistive::Processor p(kFuel240);
  settle(p, 136.5f);  // 50 % on 240-33
  p.configure(kFuel090);
  TEST_ASSERT_FALSE(p.hasValue());
  const resistive::Result r = p.update(mvFor(45.0f), kRef, kNoCal);
  TEST_ASSERT_FLOAT_WITHIN(0.2f, 50.0f, r.value);  // no filtering from the old sender
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_sender_ohms_from_divider);
  RUN_TEST(test_table_valid);
  RUN_TEST(test_oil_table_points_and_log_interpolation);
  RUN_TEST(test_fuel_table_linear);
  RUN_TEST(test_calibration_limits);
  RUN_TEST(test_oil_temperature_reading);
  RUN_TEST(test_fuel_level_reading_and_calibration);
  RUN_TEST(test_open_circuit_debounced);
  RUN_TEST(test_single_glitch_is_ignored);
  RUN_TEST(test_short_to_ground);
  RUN_TEST(test_out_of_range_keeps_value);
  RUN_TEST(test_comm_error_debounced_and_recovery_is_instant);
  RUN_TEST(test_fuel_filter_is_slow);
  RUN_TEST(test_ads1115_start_word);
  RUN_TEST(test_ads1115_conversion_done);
  RUN_TEST(test_ads1115_counts_to_mv);
  RUN_TEST(test_fuel_240_33_preset);
  RUN_TEST(test_fuel_0_90_preset_has_no_short_fault);
  RUN_TEST(test_bosch_ntc_preset);
  RUN_TEST(test_transmission_temp_gm_sender);
  RUN_TEST(test_beta_model);
  RUN_TEST(test_beta_config_reads_back_its_curve);
  RUN_TEST(test_configure_switches_sender);
  return UNITY_END();
}
