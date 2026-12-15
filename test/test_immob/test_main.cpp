// Native tests for lib/p914_immob: the immobilizer mode machine, the relay
// rule (fresh key-on + stationary, never a running engine), relay feedback
// faults and the hidden button tap code. Time runs in 10 ms steps like the
// Node C task.
#include <string.h>

#include <immobilizer.h>
#include <unity.h>

using immob::Command;
using immob::Fault;
using immob::Mode;
using immob::Result;
using immob::TapEvent;
namespace event = immob::event;

void setUp() {}
void tearDown() {}

namespace {

constexpr uint32_t kStep = 10;
constexpr uint32_t kStill = 0;        // mm/s
constexpr uint32_t kMoving = 13889;   // 50 km/h

// A car: ignition, GPS and a relay whose feedback follows the physics
// (circuit live = key on and relay off), unless a fault is injected.
struct Car {
  immob::Immobilizer im;
  immob::Inputs in;
  uint16_t events = 0;  // OR of every update() since the last clearEvents()
  bool relay = false;
  bool welded = false;  // relay contact stuck closed
  bool fuse_blown = false;

  explicit Car(Mode m = Mode::kArmed, bool key_on = false, const immob::Config& c = immob::Config())
      : im(c) {
    in.key_on = key_on;
    im.begin(m, key_on, 0);
  }

  void run(uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += kStep) {
      in.now_ms += kStep;
      in.feedback_live = in.key_on && !fuse_blown && (!relay || welded);
      const immob::Output o = im.update(in);
      relay = o.relay_on;
      events |= o.events;
    }
  }
  void gps(bool trusted, uint32_t speed) {
    in.gps_trusted = trusted;
    in.gps_speed_mms = speed;
  }
  void key(bool on) { in.key_on = on; }
  void clearEvents() { events = 0; }
  Result cmd(Command c) { return im.command(c, in.now_ms); }
};

// Armed car parked with a fresh stationary fix for 11 s, key off.
Car parked(Mode m = Mode::kArmed) {
  Car c(m, false);
  c.gps(true, kStill);
  c.run(11000);
  c.clearEvents();
  return c;
}

}  // namespace

// --- modes and commands ------------------------------------------------------

void test_mode_from_byte_defaults_to_disarmed() {
  TEST_ASSERT_EQUAL(Mode::kArmed, immob::modeFromByte(1));
  TEST_ASSERT_EQUAL(Mode::kImmobilized, immob::modeFromByte(2));
  TEST_ASSERT_EQUAL(Mode::kBlockPending, immob::modeFromByte(4));
  TEST_ASSERT_EQUAL(Mode::kDisarmed, immob::modeFromByte(0));
  TEST_ASSERT_EQUAL(Mode::kDisarmed, immob::modeFromByte(3));
  TEST_ASSERT_EQUAL(Mode::kDisarmed, immob::modeFromByte(0xFF));  // empty NVS
}

void test_disarmed_refuses_kill_and_never_energizes() {
  Car c = parked(Mode::kDisarmed);
  TEST_ASSERT_EQUAL(Result::kRefused, c.cmd(Command::kKill));
  c.key(true);
  c.run(1000);
  TEST_ASSERT_FALSE(c.relay);
  TEST_ASSERT_EQUAL(0, c.im.canMode());
}

void test_arm_disarm() {
  Car c(Mode::kDisarmed);
  TEST_ASSERT_EQUAL(Result::kDone, c.cmd(Command::kArm));
  TEST_ASSERT_EQUAL(Mode::kArmed, c.im.mode());
  TEST_ASSERT_EQUAL(Result::kAlready, c.cmd(Command::kArm));
  c.run(kStep);
  TEST_ASSERT_TRUE(c.events & event::kModeChanged);
  TEST_ASSERT_EQUAL(Result::kDone, c.cmd(Command::kDisarm));
  TEST_ASSERT_EQUAL(Mode::kDisarmed, c.im.mode());
}

// --- the relay rule ----------------------------------------------------------

void test_kill_parked_with_fresh_stationary_fix_is_immobilized() {
  Car c = parked();
  TEST_ASSERT_EQUAL(Result::kImmobilized, c.cmd(Command::kKill));
  TEST_ASSERT_EQUAL(Mode::kImmobilized, c.im.mode());
  TEST_ASSERT_FALSE(c.relay);  // nothing happens with the key off
  c.key(true);
  c.run(60);  // debounce 20 ms + a step: well inside 100 ms
  TEST_ASSERT_TRUE(c.relay);
  TEST_ASSERT_TRUE(c.events & event::kRestartBlocked);
  TEST_ASSERT_EQUAL(2, c.im.canMode());
  c.run(5000);
  TEST_ASSERT_TRUE(c.relay);  // holds while the key stays on
  c.key(false);
  c.run(100);
  TEST_ASSERT_FALSE(c.relay);  // drops at key off
  c.key(true);
  c.run(100);
  TEST_ASSERT_TRUE(c.relay);  // and blocks again at the next key-on
  TEST_ASSERT_EQUAL_UINT32(2, c.im.restartsBlocked());
}

void test_kill_while_running_never_cuts_engine() {
  Car c(Mode::kArmed, true);  // key on, engine running
  c.gps(true, kStill);         // even stopped at a light
  c.run(20000);
  TEST_ASSERT_EQUAL(Result::kPending, c.cmd(Command::kKill));
  TEST_ASSERT_EQUAL(Mode::kBlockPending, c.im.mode());
  c.run(60000);
  TEST_ASSERT_FALSE(c.relay);
  TEST_ASSERT_EQUAL(4, c.im.canMode());
  // Driving on: still nothing.
  c.gps(true, kMoving);
  c.run(60000);
  TEST_ASSERT_FALSE(c.relay);
  // Parked, key off, stationary 10 s: the block becomes real.
  c.gps(true, kStill);
  c.key(false);
  c.run(9000);
  TEST_ASSERT_EQUAL(Mode::kBlockPending, c.im.mode());
  c.run(2000);
  TEST_ASSERT_EQUAL(Mode::kImmobilized, c.im.mode());
  c.key(true);
  c.run(100);
  TEST_ASSERT_TRUE(c.relay);
}

void test_key_already_on_at_boot_is_not_fresh() {
  // Node C reset while the car is running, mode Immobilized saved.
  Car c(Mode::kImmobilized, true);
  c.gps(true, kStill);
  c.run(30000);
  TEST_ASSERT_FALSE(c.relay);
  c.key(false);
  c.run(1000);
  c.key(true);
  c.run(100);
  TEST_ASSERT_TRUE(c.relay);  // the next fresh key-on blocks
}

void test_boot_glitch_reading_key_off_is_not_a_fresh_key_on() {
  // The first read at boot says off, but the key is really on (running).
  Car c(Mode::kImmobilized, false);
  c.gps(true, kStill);
  c.key(true);
  c.run(30000);
  TEST_ASSERT_FALSE(c.relay);
  TEST_ASSERT_EQUAL_UINT32(0, c.im.restartsBlocked());
}

void test_key_off_at_boot_then_on_blocks() {
  Car c(Mode::kImmobilized, false);
  c.run(100);  // steady off after boot
  c.key(true);
  c.run(100);
  TEST_ASSERT_TRUE(c.relay);
}

void test_key_off_while_coasting_does_not_block() {
  Car c(Mode::kArmed, true);
  c.gps(true, kMoving);
  c.run(5000);
  c.cmd(Command::kKill);
  c.key(false);  // key bumped off while rolling
  c.run(3000);
  c.key(true);
  c.run(200);
  TEST_ASSERT_FALSE(c.relay);
  TEST_ASSERT_TRUE(c.events & event::kBlockWaiting);
  TEST_ASSERT_EQUAL(Mode::kBlockPending, c.im.mode());
}

void test_coasting_into_tunnel_without_fix_does_not_block() {
  Car c(Mode::kArmed, true);
  c.gps(true, kMoving);
  c.run(5000);
  c.cmd(Command::kKill);
  c.gps(false, 0);  // fix lost
  c.key(false);
  c.run(30000);     // under 2 min
  c.key(true);
  c.run(200);
  TEST_ASSERT_FALSE(c.relay);
  TEST_ASSERT_EQUAL(Mode::kBlockPending, c.im.mode());
}

void test_no_fix_rule_needs_two_minutes_and_stationary_last_fix() {
  Car c(Mode::kArmed, true);
  c.gps(true, kStill);
  c.run(1000);
  c.cmd(Command::kKill);
  c.gps(false, 0);  // garage: fix lost
  c.key(false);
  c.run(119000);
  TEST_ASSERT_EQUAL(Mode::kBlockPending, c.im.mode());
  c.run(2000);
  TEST_ASSERT_EQUAL(Mode::kImmobilized, c.im.mode());
  c.key(true);
  c.run(100);
  TEST_ASSERT_TRUE(c.relay);
}

void test_no_fix_rule_refuses_when_last_fix_was_moving() {
  Car c(Mode::kArmed, true);
  c.gps(true, kMoving);
  c.run(1000);
  c.cmd(Command::kKill);
  c.gps(false, 0);
  c.key(false);
  c.run(300000);
  TEST_ASSERT_EQUAL(Mode::kBlockPending, c.im.mode());
  c.key(true);
  c.run(100);
  TEST_ASSERT_FALSE(c.relay);
}

void test_no_fix_ever_stays_pending() {
  Car c(Mode::kArmed, true);
  c.cmd(Command::kKill);
  c.key(false);
  c.run(600000);
  TEST_ASSERT_EQUAL(Mode::kBlockPending, c.im.mode());
}

void test_trusted_but_not_yet_ten_seconds_still() {
  Car c(Mode::kArmed, false);
  c.gps(true, kMoving);
  c.run(1000);
  c.gps(true, kStill);
  c.run(5000);
  TEST_ASSERT_EQUAL(Result::kPending, c.cmd(Command::kKill));
  c.key(true);
  c.run(100);
  TEST_ASSERT_FALSE(c.relay);
}

void test_immobilized_stays_blocked_without_gps() {
  Car c = parked();
  c.cmd(Command::kKill);
  c.gps(false, 0);
  c.run(1000);
  c.key(true);
  c.run(100);
  TEST_ASSERT_TRUE(c.relay);
}

void test_immobilized_but_moving_is_skipped() {
  Car c = parked();
  c.cmd(Command::kKill);
  c.gps(true, kMoving);  // being towed or rolling
  c.run(2000);
  c.key(true);
  c.run(100);
  TEST_ASSERT_FALSE(c.relay);
  TEST_ASSERT_TRUE(c.events & event::kBlockSkipped);
  TEST_ASSERT_EQUAL(Mode::kImmobilized, c.im.mode());
}

void test_key_bounce_is_debounced() {
  Car c = parked();
  c.cmd(Command::kKill);
  c.key(true);
  c.run(10);
  c.key(false);
  c.run(10);
  c.key(true);
  c.run(10);
  c.key(false);
  c.run(200);
  TEST_ASSERT_FALSE(c.relay);
  TEST_ASSERT_EQUAL_UINT32(0, c.im.restartsBlocked());
}

// --- release -----------------------------------------------------------------

void test_release_drops_relay_at_once() {
  Car c = parked();
  c.cmd(Command::kKill);
  c.key(true);
  c.run(100);
  TEST_ASSERT_TRUE(c.relay);
  TEST_ASSERT_EQUAL(Result::kDone, c.cmd(Command::kRelease));
  TEST_ASSERT_FALSE(c.im.relayOn());
  c.run(kStep);
  TEST_ASSERT_FALSE(c.relay);
  TEST_ASSERT_EQUAL(Mode::kArmed, c.im.mode());
  TEST_ASSERT_TRUE(c.events & event::kModeChanged);
  TEST_ASSERT_EQUAL(Result::kAlready, c.cmd(Command::kRelease));
}

void test_disarm_releases_a_block() {
  Car c = parked();
  c.cmd(Command::kKill);
  c.key(true);
  c.run(100);
  c.cmd(Command::kDisarm);
  c.run(kStep);
  TEST_ASSERT_FALSE(c.relay);
  TEST_ASSERT_EQUAL(Mode::kDisarmed, c.im.mode());
}

void test_release_cancels_pending() {
  Car c(Mode::kArmed, true);
  c.cmd(Command::kKill);
  TEST_ASSERT_EQUAL(Result::kDone, c.cmd(Command::kRelease));
  TEST_ASSERT_EQUAL(Mode::kArmed, c.im.mode());
}

// --- alerts ------------------------------------------------------------------

void test_key_on_while_armed_alert_is_rate_limited() {
  Car c = parked();
  c.key(true);
  c.run(100);
  TEST_ASSERT_TRUE(c.events & event::kKeyOnWhileArmed);
  TEST_ASSERT_FALSE(c.relay);
  c.clearEvents();
  c.key(false);
  c.run(100);
  c.key(true);
  c.run(100);
  TEST_ASSERT_FALSE(c.events & event::kKeyOnWhileArmed);
  c.key(false);
  c.run(600000);
  c.key(true);
  c.run(100);
  TEST_ASSERT_TRUE(c.events & event::kKeyOnWhileArmed);
}

// --- relay feedback ----------------------------------------------------------

void test_welded_relay_is_a_fault_and_relay_goes_off() {
  Car c = parked();
  c.cmd(Command::kKill);
  c.welded = true;
  c.key(true);
  c.run(100);
  TEST_ASSERT_TRUE(c.relay);
  c.run(1000);
  TEST_ASSERT_TRUE(c.events & event::kFault);
  TEST_ASSERT_EQUAL(Fault::kRelayNotCutting, c.im.fault());
  TEST_ASSERT_FALSE(c.relay);
  TEST_ASSERT_EQUAL(3, c.im.canMode());
  TEST_ASSERT_EQUAL(Mode::kImmobilized, c.im.mode());  // the mode itself is kept
}

void test_blown_fuse_is_a_fault() {
  Car c = parked();
  c.fuse_blown = true;
  c.key(true);
  c.run(1000);
  TEST_ASSERT_EQUAL(Fault::kCircuitDead, c.im.fault());
}

void test_live_with_key_off_is_a_fault() {
  Car c = parked();
  c.run(1000);
  immob::Inputs in = c.in;
  for (int i = 0; i < 100; ++i) {
    in.now_ms += kStep;
    in.feedback_live = true;  // ignition sense broken
    c.im.update(in);
  }
  TEST_ASSERT_EQUAL(Fault::kLiveWithKeyOff, c.im.fault());
}

void test_short_feedback_glitch_is_ignored() {
  Car c = parked();
  c.key(true);
  c.run(1000);
  immob::Inputs in = c.in;
  for (int i = 0; i < 30; ++i) {  // 300 ms disagreement
    in.now_ms += kStep;
    in.feedback_live = false;
    c.im.update(in);
  }
  TEST_ASSERT_EQUAL(Fault::kNone, c.im.fault());
}

void test_fault_blocks_and_clear_waits_for_next_key_on() {
  Car c = parked();
  c.cmd(Command::kKill);
  c.welded = true;
  c.key(true);
  c.run(1000);
  TEST_ASSERT_EQUAL(Fault::kRelayNotCutting, c.im.fault());
  c.welded = false;
  TEST_ASSERT_EQUAL(Result::kDone, c.cmd(Command::kClearFault));
  c.run(1000);
  TEST_ASSERT_FALSE(c.relay);  // not mid key cycle
  c.key(false);
  c.run(100);
  c.key(true);
  c.run(100);
  TEST_ASSERT_TRUE(c.relay);
}

void test_feedback_not_fitted_never_faults() {
  immob::Config cfg;
  cfg.feedback_fitted = false;
  Car c(Mode::kArmed, false, cfg);
  c.fuse_blown = true;
  c.key(true);
  c.run(2000);
  TEST_ASSERT_EQUAL(Fault::kNone, c.im.fault());
}

// --- tap code ----------------------------------------------------------------

namespace {
struct Button {
  immob::TapCode tc;
  uint32_t now = 0;
  TapEvent last = TapEvent::kNone;
  bool complete = false;
  void step(bool pressed, uint32_t ms, bool enabled = true) {
    for (uint32_t t = 0; t < ms; t += kStep) {
      now += kStep;
      const TapEvent e = tc.update(pressed, enabled, now);
      if (e != TapEvent::kNone) last = e;
      if (e == TapEvent::kComplete) complete = true;
    }
  }
  void taps(int n) {
    for (int i = 0; i < n; ++i) {
      step(true, 100);
      step(false, 200);
    }
    step(false, 1200);  // end the digit
  }
};
}  // namespace

void test_tap_code_entry() {
  Button b;
  b.taps(2);
  b.taps(7);
  b.taps(4);
  TEST_ASSERT_FALSE(b.complete);
  b.taps(1);
  TEST_ASSERT_TRUE(b.complete);
  TEST_ASSERT_EQUAL_STRING("2741", b.tc.code());
  b.tc.clear();
  TEST_ASSERT_EQUAL(0, b.tc.length());
}

void test_tap_code_bounce_counts_once() {
  Button b;
  for (int i = 0; i < 4; ++i) {
    // A bouncy press: 10 ms chatter, then held.
    b.step(true, 10);
    b.step(false, 10);
    b.step(true, 100);
    b.step(false, 200);
    b.step(false, 1200);
  }
  TEST_ASSERT_TRUE(b.complete);
  TEST_ASSERT_EQUAL_STRING("1111", b.tc.code());
}

void test_tap_code_too_many_taps_is_wrong_digit() {
  Button b;
  b.taps(10);
  b.taps(1);
  b.taps(1);
  b.taps(1);
  TEST_ASSERT_TRUE(b.complete);
  TEST_ASSERT_EQUAL_STRING("0111", b.tc.code());
  TEST_ASSERT_FALSE(immob::validTapCode(b.tc.code(), 4));
}

void test_tap_code_long_pause_aborts() {
  Button b;
  b.taps(3);
  b.step(false, 6000);
  TEST_ASSERT_EQUAL(TapEvent::kAborted, b.last);
  TEST_ASSERT_EQUAL(0, b.tc.length());
}

void test_tap_code_ignored_with_key_off() {
  Button b;
  b.taps(3);
  b.step(true, 100, false);
  TEST_ASSERT_EQUAL(TapEvent::kAborted, b.last);
  for (int i = 0; i < 4; ++i) {
    b.step(true, 100, false);
    b.step(false, 1500, false);
  }
  TEST_ASSERT_FALSE(b.complete);
}

void test_valid_tap_code() {
  TEST_ASSERT_TRUE(immob::validTapCode("2741", 4));
  TEST_ASSERT_FALSE(immob::validTapCode("274", 4));
  TEST_ASSERT_FALSE(immob::validTapCode("27410", 4));
  TEST_ASSERT_FALSE(immob::validTapCode("2701", 4));
  TEST_ASSERT_FALSE(immob::validTapCode("27a1", 4));
  TEST_ASSERT_FALSE(immob::validTapCode(nullptr, 4));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_mode_from_byte_defaults_to_disarmed);
  RUN_TEST(test_disarmed_refuses_kill_and_never_energizes);
  RUN_TEST(test_arm_disarm);
  RUN_TEST(test_kill_parked_with_fresh_stationary_fix_is_immobilized);
  RUN_TEST(test_kill_while_running_never_cuts_engine);
  RUN_TEST(test_key_already_on_at_boot_is_not_fresh);
  RUN_TEST(test_boot_glitch_reading_key_off_is_not_a_fresh_key_on);
  RUN_TEST(test_key_off_at_boot_then_on_blocks);
  RUN_TEST(test_key_off_while_coasting_does_not_block);
  RUN_TEST(test_coasting_into_tunnel_without_fix_does_not_block);
  RUN_TEST(test_no_fix_rule_needs_two_minutes_and_stationary_last_fix);
  RUN_TEST(test_no_fix_rule_refuses_when_last_fix_was_moving);
  RUN_TEST(test_no_fix_ever_stays_pending);
  RUN_TEST(test_trusted_but_not_yet_ten_seconds_still);
  RUN_TEST(test_immobilized_stays_blocked_without_gps);
  RUN_TEST(test_immobilized_but_moving_is_skipped);
  RUN_TEST(test_key_bounce_is_debounced);
  RUN_TEST(test_release_drops_relay_at_once);
  RUN_TEST(test_disarm_releases_a_block);
  RUN_TEST(test_release_cancels_pending);
  RUN_TEST(test_key_on_while_armed_alert_is_rate_limited);
  RUN_TEST(test_welded_relay_is_a_fault_and_relay_goes_off);
  RUN_TEST(test_blown_fuse_is_a_fault);
  RUN_TEST(test_live_with_key_off_is_a_fault);
  RUN_TEST(test_short_feedback_glitch_is_ignored);
  RUN_TEST(test_fault_blocks_and_clear_waits_for_next_key_on);
  RUN_TEST(test_feedback_not_fitted_never_faults);
  RUN_TEST(test_tap_code_entry);
  RUN_TEST(test_tap_code_bounce_counts_once);
  RUN_TEST(test_tap_code_too_many_taps_is_wrong_digit);
  RUN_TEST(test_tap_code_long_pause_aborts);
  RUN_TEST(test_tap_code_ignored_with_key_off);
  RUN_TEST(test_valid_tap_code);
  return UNITY_END();
}
