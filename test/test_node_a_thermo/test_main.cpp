// Native unit tests for lib/p914_thermo: MAX31855 decode, chip and bus
// faults, cold-junction range, calibration, debounce and filtering.
// No hardware calls.
//
// Run with: pio test -e native
#include <math.h>
#include <unity.h>

#include <thermo_math.h>

using p914::SignalState;
namespace fault = p914::fault;
namespace cf = thermo::chip_fault;

namespace {

// Same values as src/node_a/config.h (the test cannot include it: it pulls in the
// board-side headers).
constexpr thermo::ChannelConfig kCht = {-40.0f, 350.0f, 0.5f, 3};
constexpr thermo::ChannelConfig kEgt = {-40.0f, 1100.0f, 0.3f, 3};
constexpr thermo::Calibration kNoCal{};

thermo::Result settle(thermo::Processor& p, uint32_t raw, const thermo::Calibration& cal = kNoCal) {
  thermo::Result r;
  for (int i = 0; i < 60; ++i) r = p.update(raw, cal);
  return r;
}

}  // namespace

void setUp() {}
void tearDown() {}

// ---------------------------------------------------------------------------
// Decode, using the worked examples from the MAX31855 data sheet
// ---------------------------------------------------------------------------
void test_decode_datasheet_examples() {
  // +1600.00 C = 0b0110 0100 0000 00 -> 0x6400 << 18 >> 2
  thermo::Decoded d = thermo::decodeMax31855(0x64000000u);
  TEST_ASSERT_TRUE(d.valid);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 1600.0f, d.tc_c);
  // +100.75 C
  d = thermo::decodeMax31855(0x064C0000u);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 100.75f, d.tc_c);
  // -0.25 C
  d = thermo::decodeMax31855(0xFFFC0000u);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, -0.25f, d.tc_c);
  // -250.00 C
  d = thermo::decodeMax31855(0xF0600000u);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, -250.0f, d.tc_c);
  // Cold junction +25.0000 C = 0x190 in D15..D4
  d = thermo::decodeMax31855(0x00001900u);
  TEST_ASSERT_FLOAT_WITHIN(0.0001f, 25.0f, d.cj_c);
  // Cold junction -0.0625 C
  d = thermo::decodeMax31855(0x0000FFF0u);
  TEST_ASSERT_FLOAT_WITHIN(0.0001f, -0.0625f, d.cj_c);
  TEST_ASSERT_EQUAL_HEX8(cf::kNone, d.chip_faults);
}

void test_encode_round_trip() {
  const float tcs[] = {-200.0f, -0.25f, 0.0f, 25.5f, 210.25f, 845.75f, 1350.0f};
  const float cjs[] = {-40.0f, -0.0625f, 0.0f, 23.5625f, 85.0f, 125.0f};
  for (float tc : tcs) {
    for (float cj : cjs) {
      const thermo::Decoded d = thermo::decodeMax31855(thermo::encodeMax31855(tc, cj, 0));
      TEST_ASSERT_TRUE(d.valid);
      TEST_ASSERT_FLOAT_WITHIN(0.001f, tc, d.tc_c);
      TEST_ASSERT_FLOAT_WITHIN(0.0001f, cj, d.cj_c);
      TEST_ASSERT_EQUAL_HEX8(cf::kNone, d.chip_faults);
    }
  }
}

void test_decode_chip_faults() {
  const uint8_t codes[] = {cf::kOpen, cf::kShortGnd, cf::kShortVcc};
  for (uint8_t c : codes) {
    const uint32_t w = thermo::encodeMax31855(0.0f, 25.0f, c);
    TEST_ASSERT_TRUE((w & thermo::max31855::kFault) != 0);
    const thermo::Decoded d = thermo::decodeMax31855(w);
    TEST_ASSERT_TRUE(d.valid);
    TEST_ASSERT_EQUAL_HEX8(c, d.chip_faults);
  }
}

void test_decode_rejects_impossible_words() {
  // No chip, MISO pulled up.
  TEST_ASSERT_FALSE(thermo::decodeMax31855(0xFFFFFFFFu).valid);
  // Reserved bits.
  TEST_ASSERT_FALSE(thermo::decodeMax31855(0x00020000u).valid);
  TEST_ASSERT_FALSE(thermo::decodeMax31855(0x00000008u).valid);
  // Fault flag without a fault bit, and a fault bit without the flag.
  TEST_ASSERT_FALSE(thermo::decodeMax31855(0x00010000u).valid);
  TEST_ASSERT_FALSE(thermo::decodeMax31855(0x00000001u).valid);
}

// ---------------------------------------------------------------------------
// Processor
// ---------------------------------------------------------------------------
void test_ok_reading_and_filter() {
  thermo::Processor p(kCht);
  thermo::Result r = p.update(thermo::encodeMax31855(180.0f, 40.0f, 0), kNoCal);
  TEST_ASSERT_TRUE(r.publish);
  TEST_ASSERT_EQUAL(SignalState::kOk, r.state);
  TEST_ASSERT_EQUAL_HEX8(fault::kNone, r.faults);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 180.0f, r.value);  // first value: no lag
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 40.0f, r.cj_c);
  r = p.update(thermo::encodeMax31855(200.0f, 40.0f, 0), kNoCal);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 190.0f, r.value);  // alpha 0.5
  r = settle(p, thermo::encodeMax31855(200.0f, 40.0f, 0));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 200.0f, r.value);
}

void test_open_probe_is_fault_after_debounce() {
  thermo::Processor p(kCht);
  settle(p, thermo::encodeMax31855(150.0f, 30.0f, 0));
  const uint32_t open = thermo::encodeMax31855(0.0f, 30.0f, cf::kOpen);
  // First two bad reads are held (could be ignition noise).
  for (int i = 0; i < 2; ++i) {
    const thermo::Result r = p.update(open, kNoCal);
    TEST_ASSERT_FALSE(r.publish);
    TEST_ASSERT_EQUAL(SignalState::kOk, r.state);
  }
  const thermo::Result r = p.update(open, kNoCal);
  TEST_ASSERT_TRUE(r.publish);
  TEST_ASSERT_EQUAL(SignalState::kFault, r.state);
  TEST_ASSERT_EQUAL_HEX8(fault::kOpenCircuit, r.faults);
  TEST_ASSERT_EQUAL_HEX8(cf::kOpen, r.chip_faults);
  TEST_ASSERT_TRUE(isnan(r.value));  // no garbage temperature
  TEST_ASSERT_EQUAL_UINT16(3, p.badReads());
}

void test_shorts_are_short_circuit_faults() {
  const uint8_t codes[] = {cf::kShortGnd, cf::kShortVcc};
  for (uint8_t c : codes) {
    thermo::Processor p(kEgt);
    const thermo::Result r = settle(p, thermo::encodeMax31855(0.0f, 30.0f, c));
    TEST_ASSERT_EQUAL(SignalState::kFault, r.state);
    TEST_ASSERT_EQUAL_HEX8(fault::kShortCircuit, r.faults);
    TEST_ASSERT_EQUAL_HEX8(c, r.chip_faults);
    TEST_ASSERT_TRUE(isnan(r.value));
  }
}

void test_spike_is_rejected_and_counted() {
  thermo::Processor p(kCht);
  settle(p, thermo::encodeMax31855(200.0f, 30.0f, 0));
  // One glitched read (short to VCC) then good again: never reported.
  thermo::Result r = p.update(thermo::encodeMax31855(0.0f, 30.0f, cf::kShortVcc), kNoCal);
  TEST_ASSERT_FALSE(r.publish);
  r = p.update(thermo::encodeMax31855(200.0f, 30.0f, 0), kNoCal);
  TEST_ASSERT_TRUE(r.publish);
  TEST_ASSERT_EQUAL(SignalState::kOk, r.state);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 200.0f, r.value);
  TEST_ASSERT_EQUAL_UINT16(1, p.badReads());
  // A wild one-off value is held too.
  r = p.update(thermo::encodeMax31855(1500.0f, 30.0f, 0), kNoCal);
  TEST_ASSERT_FALSE(r.publish);
  TEST_ASSERT_EQUAL_UINT16(2, p.badReads());
}

void test_no_chip_is_comm_error() {
  thermo::Processor p(kCht);
  const thermo::Result r = settle(p, 0xFFFFFFFFu);
  TEST_ASSERT_EQUAL(SignalState::kFault, r.state);
  TEST_ASSERT_EQUAL_HEX8(fault::kCommError, r.faults);
  TEST_ASSERT_EQUAL_HEX8(cf::kNoResponse, r.chip_faults);
  thermo::Processor q(kCht);
  for (int i = 0; i < 3; ++i) q.updateNoResponse();
  TEST_ASSERT_EQUAL(SignalState::kFault, q.updateNoResponse().state);
}

void test_before_first_value_bad_reads_are_stale() {
  thermo::Processor p(kCht);
  const thermo::Result r = p.update(0xFFFFFFFFu, kNoCal);
  TEST_ASSERT_FALSE(r.publish);
  TEST_ASSERT_EQUAL(SignalState::kStale, r.state);
}

void test_stuck_low_miso_becomes_comm_error() {
  thermo::Processor p(kCht);
  thermo::Result r;
  for (uint16_t i = 1; i < thermo::kZeroReadsForNoResponse; ++i) {
    r = p.update(0u, kNoCal);
    TEST_ASSERT_EQUAL(SignalState::kOk, r.state);  // 0 C is a real temperature
  }
  r = p.update(0u, kNoCal);
  TEST_ASSERT_TRUE(r.publish);
  TEST_ASSERT_EQUAL(SignalState::kFault, r.state);
  TEST_ASSERT_EQUAL_HEX8(fault::kCommError, r.faults);
  // Any other word clears it.
  r = settle(p, thermo::encodeMax31855(0.25f, 0.0f, 0));
  TEST_ASSERT_EQUAL(SignalState::kOk, r.state);
}

void test_out_of_range_keeps_value() {
  thermo::Processor p(kCht);
  const thermo::Result r = settle(p, thermo::encodeMax31855(400.0f, 40.0f, 0));
  TEST_ASSERT_EQUAL(SignalState::kFault, r.state);
  TEST_ASSERT_EQUAL_HEX8(fault::kOutOfRange, r.faults);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 400.0f, r.value);
  // EGT allows it.
  thermo::Processor e(kEgt);
  TEST_ASSERT_EQUAL(SignalState::kOk, settle(e, thermo::encodeMax31855(400.0f, 40.0f, 0)).state);
}

void test_cold_junction_out_of_range() {
  thermo::Processor p(kCht);
  const thermo::Result r = settle(p, thermo::encodeMax31855(200.0f, 126.0f, 0));
  TEST_ASSERT_EQUAL(SignalState::kFault, r.state);
  TEST_ASSERT_EQUAL_HEX8(fault::kOutOfRange, r.faults);
  TEST_ASSERT_EQUAL_HEX8(cf::kColdJunction, r.chip_faults);
  TEST_ASSERT_TRUE(isnan(r.value));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 126.0f, r.cj_c);
}

void test_recovery_reads_true_value_at_once() {
  thermo::Processor p(kEgt);
  settle(p, thermo::encodeMax31855(300.0f, 30.0f, 0));
  settle(p, thermo::encodeMax31855(0.0f, 30.0f, cf::kOpen));
  const thermo::Result r = p.update(thermo::encodeMax31855(700.0f, 30.0f, 0), kNoCal);
  TEST_ASSERT_EQUAL(SignalState::kOk, r.state);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 700.0f, r.value);
}

void test_reset_forgets_debounce() {
  thermo::Processor p(kCht);
  settle(p, thermo::encodeMax31855(100.0f, 30.0f, 0));
  p.update(0xFFFFFFFFu, kNoCal);
  p.update(0xFFFFFFFFu, kNoCal);
  p.reset();
  TEST_ASSERT_FALSE(p.hasValue());
  TEST_ASSERT_FALSE(p.update(0xFFFFFFFFu, kNoCal).publish);
}

// ---------------------------------------------------------------------------
// Calibration
// ---------------------------------------------------------------------------
void test_calibration_applied() {
  thermo::Processor p(kCht);
  const thermo::Calibration cal{-5.0f, 1.02f};
  const thermo::Result r = settle(p, thermo::encodeMax31855(200.0f, 30.0f, 0), cal);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 199.0f, r.value);
}

void test_calibration_limits() {
  TEST_ASSERT_TRUE(thermo::calibrationValid({0.0f, 1.0f}));
  TEST_ASSERT_TRUE(thermo::calibrationValid({-50.0f, 0.8f}));
  TEST_ASSERT_TRUE(thermo::calibrationValid({50.0f, 1.2f}));
  TEST_ASSERT_FALSE(thermo::calibrationValid({50.5f, 1.0f}));
  TEST_ASSERT_FALSE(thermo::calibrationValid({0.0f, 0.79f}));
  TEST_ASSERT_FALSE(thermo::calibrationValid({0.0f, 1.21f}));
  TEST_ASSERT_FALSE(thermo::calibrationValid({NAN, 1.0f}));
  TEST_ASSERT_FALSE(thermo::calibrationValid({0.0f, INFINITY}));
  // An invalid calibration is ignored, not applied.
  thermo::Processor p(kCht);
  const thermo::Result r =
      settle(p, thermo::encodeMax31855(200.0f, 30.0f, 0), thermo::Calibration{0.0f, 5.0f});
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 200.0f, r.value);
}

void test_fault_flags_mapping() {
  TEST_ASSERT_EQUAL_HEX8(fault::kNone, thermo::faultFlags(cf::kNone));
  TEST_ASSERT_EQUAL_HEX8(fault::kOpenCircuit, thermo::faultFlags(cf::kOpen));
  TEST_ASSERT_EQUAL_HEX8(fault::kShortCircuit, thermo::faultFlags(cf::kShortGnd));
  TEST_ASSERT_EQUAL_HEX8(fault::kShortCircuit, thermo::faultFlags(cf::kShortVcc));
  TEST_ASSERT_EQUAL_HEX8(fault::kCommError, thermo::faultFlags(cf::kNoResponse));
  TEST_ASSERT_EQUAL_HEX8(fault::kOutOfRange, thermo::faultFlags(cf::kColdJunction));
  // The chip reports open over a short when both bits are set.
  TEST_ASSERT_EQUAL_HEX8(fault::kOpenCircuit, thermo::faultFlags(cf::kOpen | cf::kShortGnd));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_decode_datasheet_examples);
  RUN_TEST(test_encode_round_trip);
  RUN_TEST(test_decode_chip_faults);
  RUN_TEST(test_decode_rejects_impossible_words);
  RUN_TEST(test_ok_reading_and_filter);
  RUN_TEST(test_open_probe_is_fault_after_debounce);
  RUN_TEST(test_shorts_are_short_circuit_faults);
  RUN_TEST(test_spike_is_rejected_and_counted);
  RUN_TEST(test_no_chip_is_comm_error);
  RUN_TEST(test_before_first_value_bad_reads_are_stale);
  RUN_TEST(test_stuck_low_miso_becomes_comm_error);
  RUN_TEST(test_out_of_range_keeps_value);
  RUN_TEST(test_cold_junction_out_of_range);
  RUN_TEST(test_recovery_reads_true_value_at_once);
  RUN_TEST(test_reset_forgets_debounce);
  RUN_TEST(test_fault_flags_mapping);
  RUN_TEST(test_calibration_applied);
  RUN_TEST(test_calibration_limits);
  return UNITY_END();
}
