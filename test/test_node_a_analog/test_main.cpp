// Native unit tests for lib/p914_analog: divider, ratiometric correction,
// sender curves, calibration limits, fault detection, warm-up and filtering.
// No hardware calls.
//
// Run with: pio test -e native
#include <math.h>
#include <unity.h>

#include <analog_math.h>

using p914::SignalState;
namespace fault = p914::fault;

namespace {

// Same values as src/node_a/config.h (the test cannot include it: it pulls in the
// board-side headers).
constexpr float kDivider = 21.0f / 11.0f;

constexpr analog::ChannelConfig kOil = {
    kDivider, {500.0f, 4500.0f, 0.0f, 100.0f}, true, 250.0f, 4800.0f,
    -5.0f, 110.0f, 0.0f, 100.0f, 0.3f, false};
constexpr analog::ChannelConfig kFuel = {
    kDivider, {500.0f, 4500.0f, 0.0f, 15.0f}, true, 250.0f, 4800.0f,
    -1.0f, 16.5f, 0.0f, 15.0f, 0.3f, false};
constexpr analog::ChannelConfig kAfr = {
    kDivider, {0.0f, 5000.0f, 10.0f, 20.0f}, false, 50.0f, 5200.0f,
    9.5f, 20.5f, 10.0f, 20.0f, 0.3f, true};
constexpr analog::ChannelConfig kBattery = {
    6.0f, {0.0f, 1000.0f, 0.0f, 1000.0f}, false, 900.0f, 18000.0f,
    0.0f, 18000.0f, 0.0f, 18000.0f, 0.2f, false};

constexpr analog::Calibration kNoCal{};

// Pin voltage that gives `sender_mv` through the divider.
float pinFor(float sender_mv, float ratio = kDivider) { return sender_mv / ratio; }

// Run enough samples for the filter to settle.
analog::Result settle(analog::Processor& p, float pin_mv, float supply_mv = 0.0f,
                      const analog::Calibration& cal = kNoCal, bool warm = false) {
  analog::Result r;
  for (int i = 0; i < 60; ++i) r = p.update(pin_mv, supply_mv, cal, warm);
  return r;
}

}  // namespace

void setUp() {}
void tearDown() {}

// ---------------------------------------------------------------------------
// Building blocks
// ---------------------------------------------------------------------------
void test_sender_from_pin() {
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 5000.0f, analog::senderMv(2619.05f, kDivider));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 12000.0f, analog::senderMv(2000.0f, 6.0f));
}

void test_ratiometric_correction() {
  // A 5.2 V supply makes the sender read 4 % high; correction removes it.
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 2500.0f, analog::ratiometricMv(2600.0f, 5200.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 2500.0f, analog::ratiometricMv(2400.0f, 4800.0f));
  // Unknown supply: unchanged (nominal 5.000 V assumed).
  TEST_ASSERT_EQUAL_FLOAT(2600.0f, analog::ratiometricMv(2600.0f, 0.0f));
  TEST_ASSERT_EQUAL_FLOAT(2600.0f, analog::ratiometricMv(2600.0f, -1.0f));
  TEST_ASSERT_EQUAL_FLOAT(2600.0f, analog::ratiometricMv(2600.0f, NAN));
}

void test_curve_points_and_extrapolation() {
  const analog::Curve c = kOil.curve;
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, analog::curveValue(500.0f, c));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 100.0f, analog::curveValue(4500.0f, c));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 50.0f, analog::curveValue(2500.0f, c));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, -6.25f, analog::curveValue(250.0f, c));
  // Flat curve: no divide by zero.
  const analog::Curve flat = {1000.0f, 1000.0f, 7.0f, 9.0f};
  TEST_ASSERT_EQUAL_FLOAT(7.0f, analog::curveValue(3000.0f, flat));
}

void test_calibration_limits() {
  TEST_ASSERT_TRUE(analog::calibrationValid({0.0f, 1.0f}, kOil));
  TEST_ASSERT_TRUE(analog::calibrationValid({25.0f, 0.5f}, kOil));   // 25 % of 100 psi
  TEST_ASSERT_TRUE(analog::calibrationValid({-25.0f, 2.0f}, kOil));
  TEST_ASSERT_FALSE(analog::calibrationValid({25.1f, 1.0f}, kOil));
  TEST_ASSERT_FALSE(analog::calibrationValid({0.0f, 0.49f}, kOil));
  TEST_ASSERT_FALSE(analog::calibrationValid({0.0f, 2.01f}, kOil));
  TEST_ASSERT_FALSE(analog::calibrationValid({NAN, 1.0f}, kOil));
  TEST_ASSERT_FALSE(analog::calibrationValid({0.0f, INFINITY}, kOil));
  // Fuel: 15 psi span, so at most 3.75 psi offset.
  TEST_ASSERT_TRUE(analog::calibrationValid({3.75f, 1.0f}, kFuel));
  TEST_ASSERT_FALSE(analog::calibrationValid({3.8f, 1.0f}, kFuel));
}

// ---------------------------------------------------------------------------
// Processor
// ---------------------------------------------------------------------------
void test_oil_pressure_reading() {
  analog::Processor p(kOil);
  const analog::Result r = settle(p, pinFor(2100.0f));  // 2.1 V = 40 psi
  TEST_ASSERT_EQUAL(SignalState::kOk, r.state);
  TEST_ASSERT_EQUAL_HEX8(fault::kNone, r.faults);
  TEST_ASSERT_FLOAT_WITHIN(0.05f, 40.0f, r.value);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 2100.0f, r.sender_mv);
}

void test_carb_fuel_pressure_reading() {
  analog::Processor p(kFuel);
  // 2.7 psi on a 0-15 psi sender = 0.5 + 4.0 x 2.7 / 15 = 1.22 V.
  const analog::Result r = settle(p, pinFor(1220.0f));
  TEST_ASSERT_EQUAL(SignalState::kOk, r.state);
  TEST_ASSERT_FLOAT_WITHIN(0.02f, 2.7f, r.value);
}

void test_ratiometric_sender_follows_supply() {
  analog::Processor p(kOil);
  // Supply 5.2 V: a 40 psi sender outputs 2.1 x 1.04 = 2.184 V.
  const analog::Result r = settle(p, pinFor(2184.0f), 5200.0f);
  TEST_ASSERT_FLOAT_WITHIN(0.05f, 40.0f, r.value);
  // Same pin, unknown supply: reads high, as expected without correction.
  analog::Processor q(kOil);
  TEST_ASSERT_FLOAT_WITHIN(0.05f, 42.1f, settle(q, pinFor(2184.0f), 0.0f).value);
}

void test_non_ratiometric_ignores_supply() {
  analog::Processor p(kAfr);
  // 2.35 V = 14.7 AFR whatever the 5 V supply reads.
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 14.7f, settle(p, pinFor(2350.0f), 5200.0f).value);
}

void test_open_circuit_is_fault() {
  analog::Processor p(kOil);
  const analog::Result r = p.update(pinFor(100.0f), 0.0f, kNoCal, false);
  TEST_ASSERT_EQUAL(SignalState::kFault, r.state);
  TEST_ASSERT_EQUAL_HEX8(fault::kOpenCircuit, r.faults);
  // Wire on the pin pulled to ground: same.
  TEST_ASSERT_EQUAL_HEX8(fault::kOpenCircuit, p.update(0.0f, 0.0f, kNoCal, false).faults);
}

void test_short_to_supply_is_fault() {
  analog::Processor p(kOil);
  const analog::Result r = p.update(pinFor(5000.0f), 0.0f, kNoCal, false);
  TEST_ASSERT_EQUAL(SignalState::kFault, r.state);
  TEST_ASSERT_EQUAL_HEX8(fault::kShortCircuit, r.faults);
}

void test_out_of_range_after_calibration() {
  analog::Processor p(kOil);
  // 4.6 V = 102.5 psi, inside the 110 psi limit: OK, clamped to 100.
  analog::Result r = settle(p, pinFor(4600.0f));
  TEST_ASSERT_EQUAL(SignalState::kOk, r.state);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, r.value);
  // Scale 1.2 pushes it to 123 psi: out of range, value kept for diagnostics.
  r = p.update(pinFor(4600.0f), 0.0f, {0.0f, 1.2f}, false);
  TEST_ASSERT_EQUAL(SignalState::kFault, r.state);
  TEST_ASSERT_EQUAL_HEX8(fault::kOutOfRange, r.faults);
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 123.0f, r.value);
}

void test_calibration_offset_and_scale() {
  analog::Processor p(kOil);
  // 40 psi x 1.05 + 1.5 = 43.5 psi.
  const analog::Result r = settle(p, pinFor(2100.0f), 0.0f, {1.5f, 1.05f});
  TEST_ASSERT_FLOAT_WITHIN(0.05f, 43.5f, r.value);
}

void test_afr_warmup_reads_not_ready_then_fault() {
  analog::Processor p(kAfr);
  analog::Result r = p.update(0.0f, 0.0f, kNoCal, true);
  TEST_ASSERT_EQUAL(SignalState::kStale, r.state);
  TEST_ASSERT_EQUAL_HEX8(fault::kNone, r.faults);
  r = p.update(0.0f, 0.0f, kNoCal, false);
  TEST_ASSERT_EQUAL(SignalState::kFault, r.state);
  TEST_ASSERT_EQUAL_HEX8(fault::kOpenCircuit, r.faults);
  // Warm-up only excuses a low output for channels that ask for it.
  analog::Processor q(kOil);
  TEST_ASSERT_EQUAL(SignalState::kFault, q.update(0.0f, 0.0f, kNoCal, true).state);
}

void test_battery_voltage() {
  analog::Processor p(kBattery);
  const analog::Result r = settle(p, 2300.0f);  // pin 2.3 V x 6 = 13.8 V
  TEST_ASSERT_EQUAL(SignalState::kOk, r.state);
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 13800.0f, r.value);
  // Divider open: pin near 0 V.
  TEST_ASSERT_EQUAL_HEX8(fault::kOpenCircuit, p.update(50.0f, 0.0f, kNoCal, false).faults);
}

void test_filter_smooths_and_resets_after_fault() {
  analog::Processor p(kOil);
  settle(p, pinFor(2100.0f));  // 40 psi
  // One step to 60 psi moves 30 % of the way.
  analog::Result r = p.update(pinFor(2900.0f), 0.0f, kNoCal, false);
  TEST_ASSERT_FLOAT_WITHIN(0.05f, 46.0f, r.value);
  // A fault resets the filter: the next good reading is taken as is.
  p.update(0.0f, 0.0f, kNoCal, false);
  r = p.update(pinFor(2900.0f), 0.0f, kNoCal, false);
  TEST_ASSERT_FLOAT_WITHIN(0.05f, 60.0f, r.value);
}

void test_non_finite_pin_is_comm_error() {
  analog::Processor p(kOil);
  const analog::Result r = p.update(NAN, 0.0f, kNoCal, false);
  TEST_ASSERT_EQUAL(SignalState::kFault, r.state);
  TEST_ASSERT_EQUAL_HEX8(fault::kCommError, r.faults);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_sender_from_pin);
  RUN_TEST(test_ratiometric_correction);
  RUN_TEST(test_curve_points_and_extrapolation);
  RUN_TEST(test_calibration_limits);
  RUN_TEST(test_oil_pressure_reading);
  RUN_TEST(test_carb_fuel_pressure_reading);
  RUN_TEST(test_ratiometric_sender_follows_supply);
  RUN_TEST(test_non_ratiometric_ignores_supply);
  RUN_TEST(test_open_circuit_is_fault);
  RUN_TEST(test_short_to_supply_is_fault);
  RUN_TEST(test_out_of_range_after_calibration);
  RUN_TEST(test_calibration_offset_and_scale);
  RUN_TEST(test_afr_warmup_reads_not_ready_then_fault);
  RUN_TEST(test_battery_voltage);
  RUN_TEST(test_filter_smooths_and_resets_after_fault);
  RUN_TEST(test_non_finite_pin_is_comm_error);
  return UNITY_END();
}
