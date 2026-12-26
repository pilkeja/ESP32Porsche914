// Native tests for lib/p914_standby: when Node C stays awake, sleeps or
// switches off on its own cell, and when it sends positions while tracking.
//
// Run with: pio test -e native
#include <string.h>

#include <unity.h>

#include <power_plan.h>
#include <tracker.h>

using standby::Motion;
using standby::PowerAction;
using standby::PowerDecision;
using standby::PowerInputs;
using standby::PowerPlan;
using standby::Tracker;

void setUp() {}
void tearDown() {}

namespace {

constexpr uint32_t kHour = 3600;

// A parked car on its cell, one update a second.
struct Park {
  PowerPlan plan;
  PowerInputs in;
  PowerDecision d;
  uint32_t t = 0;  // seconds awake and asleep

  Park() {
    in.known = true;
    in.car_power = false;
    in.cell_mv = 4000;
    in.key_rested = true;
  }
  // Up to `s` seconds, or until something other than staying awake.
  PowerAction run(uint32_t s) {
    d = PowerDecision();
    for (uint32_t i = 0; i < s && d.action == PowerAction::kStay; ++i) {
      d = plan.update(in, 1);
      ++t;
    }
    return d.action;
  }
  void sleep() {
    plan.wake(d.sleep_s);
    t += d.sleep_s;
  }
};

modem::Position at(int32_t lat_udeg, uint16_t kmh) {
  modem::Position p;
  p.valid = true;
  p.lat_udeg = lat_udeg;
  p.lon_udeg = 1000000;
  p.speed_kmh_x10 = static_cast<uint16_t>(kmh * 10);
  return p;
}

// A tracked car: takes a fix whenever one is due.
struct Trip {
  Tracker tr;
  bool car_power = false;
  bool may_drive = false;
  bool sky = true;
  int32_t lat = 10000000;
  uint16_t kmh = 0;
  int fixes = 0;
  int texts = 0;

  void run(uint32_t s) {
    for (uint32_t i = 0; i < s; ++i) {
      tr.tick(1);
      if (!tr.fixDue(car_power, may_drive)) continue;
      ++fixes;
      if (sky) {
        tr.onFix(at(lat, kmh), car_power);
      } else {
        tr.onNoFix(car_power);
      }
      if (tr.unsent()) {
        ++texts;
        tr.sent();
      }
    }
  }
};

}  // namespace

// --- power -------------------------------------------------------------------

void test_car_power_or_no_data_never_sleeps() {
  Park p;
  p.in.car_power = true;
  TEST_ASSERT_EQUAL(PowerAction::kStay, p.run(100 * kHour));
  p.in.car_power = false;
  p.in.known = false;
  p.in.cell_mv = 1000;
  TEST_ASSERT_EQUAL(PowerAction::kStay, p.run(100 * kHour));
  TEST_ASSERT_FALSE(p.plan.onCell());
}

void test_a_short_dip_is_not_a_loss() {
  Park p;
  for (int i = 0; i < 20; ++i) {
    p.in.car_power = false;
    p.run(9);
    TEST_ASSERT_FALSE(p.plan.onCell());
    p.in.car_power = true;
    p.run(1);
  }
  // One late sample does not count as ten seconds without power.
  p.in.car_power = false;
  p.plan.update(p.in, 180);
  TEST_ASSERT_FALSE(p.plan.onCell());
}

void test_awake_six_hours_then_wakes_every_three_then_off() {
  Park p;
  TEST_ASSERT_EQUAL(PowerAction::kSleep, p.run(7 * kHour));
  TEST_ASSERT_UINT32_WITHIN(15, 6 * kHour, p.t);
  int wakes = 0;
  while (p.d.action == PowerAction::kSleep && wakes < 20) {
    p.sleep();
    ++wakes;
    TEST_ASSERT_UINT32_WITHIN(20, (6 + 3 * wakes) * kHour, p.t);
    p.run(kHour);
    TEST_ASSERT_UINT32_WITHIN(20, (6 + 3 * wakes) * kHour + 300, p.t);  // 5 minutes awake
  }
  TEST_ASSERT_EQUAL(8, wakes);  // 24 hours
  TEST_ASSERT_EQUAL(PowerAction::kOff, p.d.action);
}

void test_car_power_resets_the_timers() {
  Park p;
  p.run(7 * kHour);
  p.sleep();
  p.in.car_power = true;
  TEST_ASSERT_EQUAL(PowerAction::kStay, p.run(kHour));
  TEST_ASSERT_FALSE(p.plan.onCell());
  p.in.car_power = false;
  const uint32_t start = p.t;
  TEST_ASSERT_EQUAL(PowerAction::kSleep, p.run(7 * kHour));
  TEST_ASSERT_UINT32_WITHIN(15, 6 * kHour, p.t - start);
}

void test_timers_go_on_after_a_restart() {
  Park p;
  p.run(5 * kHour);
  Park q;
  q.plan.restore(p.plan.state());
  TEST_ASSERT_EQUAL(PowerAction::kSleep, q.run(2 * kHour));
  TEST_ASSERT_UINT32_WITHIN(15, kHour, q.t);
}

void test_the_key_keeps_it_awake() {
  Park p;
  p.in.key_on = true;
  p.in.key_rested = false;
  p.in.cell_mv = 3000;  // not even a low cell switches it off
  TEST_ASSERT_EQUAL(PowerAction::kStay, p.run(100 * kHour));
  p.in.key_on = false;  // off, but not for 2 minutes yet
  TEST_ASSERT_EQUAL(PowerAction::kStay, p.run(kHour));
  p.in.key_rested = true;
  TEST_ASSERT_EQUAL(PowerAction::kOff, p.run(kHour));
}

void test_low_cell_switches_off_early() {
  Park p;
  p.run(kHour);
  p.in.cell_mv = 3590;
  TEST_ASSERT_EQUAL(PowerAction::kStay, p.run(59));
  p.in.cell_mv = 3700;  // it recovered
  TEST_ASSERT_EQUAL(PowerAction::kStay, p.run(kHour));
  p.in.cell_mv = 0;  // no reading
  TEST_ASSERT_EQUAL(PowerAction::kStay, p.run(kHour));
  p.in.cell_mv = 3590;
  TEST_ASSERT_EQUAL(PowerAction::kOff, p.run(61));
}

void test_a_text_keeps_it_awake_ten_minutes() {
  Park p;
  p.run(7 * kHour);
  p.sleep();
  p.run(290);
  p.plan.textReceived();
  const uint32_t start = p.t;
  TEST_ASSERT_EQUAL(PowerAction::kSleep, p.run(kHour));
  TEST_ASSERT_UINT32_WITHIN(2, 600, p.t - start);
}

void test_unfinished_work_delays_sleep_but_not_for_ever() {
  Park p;
  p.run(7 * kHour);
  p.sleep();
  p.in.busy = true;
  const uint32_t start = p.t;
  TEST_ASSERT_EQUAL(PowerAction::kSleep, p.run(5 * kHour));
  TEST_ASSERT_UINT32_WITHIN(5, 300 + kHour, p.t - start);
}

void test_tracking_overrides_the_24_hours_until_the_cut_off() {
  Park p;
  p.in.tracking = true;
  TEST_ASSERT_EQUAL(PowerAction::kStay, p.run(50 * kHour));  // moving: awake
  p.in.tracking_stopped = true;
  p.in.tracking_next_s = 10000;
  p.in.cell_mv = 3500;  // low for parking, not for tracking
  for (int i = 0; i < 40; ++i) {
    TEST_ASSERT_EQUAL(PowerAction::kSleep, p.run(kHour));
    TEST_ASSERT_EQUAL_UINT32(10000, p.d.sleep_s);
    p.sleep();
  }
  p.in.cell_mv = 3390;
  TEST_ASSERT_EQUAL(PowerAction::kOff, p.run(100));
}

void test_a_stopped_tracked_car_sleeps_before_six_hours() {
  Park p;
  p.in.tracking = true;
  p.in.tracking_stopped = true;
  p.in.tracking_next_s = 0;
  TEST_ASSERT_EQUAL(PowerAction::kSleep, p.run(400));
  TEST_ASSERT_EQUAL_UINT32(60, p.d.sleep_s);  // never a sleep of nothing
}

// --- tracking ------------------------------------------------------------------

void test_moving_car_is_sent_every_two_minutes() {
  Trip t;
  t.kmh = 50;
  t.tr.kill("+447700900001");
  t.run(kHour);
  TEST_ASSERT_INT_WITHIN(1, 30, t.texts);
  TEST_ASSERT_FALSE(t.tr.stopped());
  TEST_ASSERT_EQUAL_STRING("+447700900001", t.tr.to());
}

void test_stopped_after_ten_slow_minutes_then_every_three_hours() {
  Trip t;
  t.kmh = 50;
  t.tr.kill(nullptr);
  t.run(1200);
  t.kmh = 4;
  t.run(590);
  TEST_ASSERT_FALSE(t.tr.stopped());
  t.run(400);
  TEST_ASSERT_TRUE(t.tr.stopped());
  t.texts = 0;
  t.run(12 * kHour);
  TEST_ASSERT_EQUAL(4, t.texts);
  t.kmh = 30;  // and off again
  t.run(4 * kHour);
  TEST_ASSERT_FALSE(t.tr.stopped());
}

void test_a_traffic_light_is_not_a_stop() {
  Trip t;
  t.tr.track("+447700900001");
  for (int i = 0; i < 10; ++i) {
    t.kmh = 50;
    t.run(240);
    t.kmh = 0;
    t.run(480);
    TEST_ASSERT_FALSE(t.tr.stopped());
  }
}

void test_block_with_car_power_is_silent_until_it_moves() {
  Trip t;
  t.car_power = true;
  t.tr.kill(nullptr);
  t.run(12 * kHour);
  TEST_ASSERT_TRUE(t.tr.stopped());
  TEST_ASSERT_EQUAL(0, t.texts);
  t.fixes = 0;
  t.run(3 * kHour);
  TEST_ASSERT_INT_WITHIN(1, 12, t.fixes);  // a check every 15 minutes
  t.lat += 3000;  // about 330 m further, standing still at that moment
  t.run(900);
  TEST_ASSERT_FALSE(t.tr.stopped());
  TEST_ASSERT_GREATER_THAN(0, t.texts);
  t.run(kHour);  // it stays there: told once more, then silent
  t.texts = 0;
  t.run(12 * kHour);
  TEST_ASSERT_EQUAL(0, t.texts);
}

void test_block_then_car_power_lost_sends_at_once() {
  Trip t;
  t.car_power = true;
  t.tr.kill(nullptr);
  t.run(2 * kHour);
  TEST_ASSERT_EQUAL(0, t.texts);
  t.car_power = false;
  t.run(5);
  TEST_ASSERT_EQUAL(1, t.texts);
}

void test_track_sends_with_car_power_too() {
  Trip t;
  t.car_power = true;
  t.tr.track("+447700900001");
  t.run(1);
  TEST_ASSERT_EQUAL(1, t.texts);
  t.run(kHour);
  TEST_ASSERT_TRUE(t.tr.stopped());
  t.texts = 0;
  t.run(12 * kHour);
  TEST_ASSERT_INT_WITHIN(1, 4, t.texts);
}

void test_key_on_and_not_blocked_checks_every_two_minutes() {
  Trip t;
  t.car_power = true;
  t.tr.kill(nullptr);
  t.run(kHour);
  TEST_ASSERT_TRUE(t.tr.stopped());
  t.may_drive = true;
  t.fixes = 0;
  t.run(1200);
  TEST_ASSERT_INT_WITHIN(1, 10, t.fixes);
}

void test_no_sky_counts_as_stopped_and_sends_the_last_position() {
  Trip t;
  t.sky = false;
  t.tr.kill(nullptr);
  t.run(1700);
  TEST_ASSERT_FALSE(t.tr.stopped());
  TEST_ASSERT_EQUAL(0, t.texts);
  t.run(300);
  TEST_ASSERT_TRUE(t.tr.stopped());
  TEST_ASSERT_EQUAL(1, t.texts);
  t.run(6 * kHour);
  TEST_ASSERT_INT_WITHIN(1, 3, t.texts);
  t.sky = true;  // found again: becomes the place it is compared with
  t.run(3 * kHour);
  TEST_ASSERT_TRUE(t.tr.state().ref.valid);
}

void test_unsent_position_waits_and_survives() {
  Tracker a;
  a.track("+447700900001");
  a.onFix(at(1, 50), false);
  a.tick(120);
  a.onFix(at(2, 50), false);
  TEST_ASSERT_TRUE(a.unsent());
  Tracker b;
  b.restore(a.state());  // a sleep or a restart
  TEST_ASSERT_TRUE(b.active());
  TEST_ASSERT_TRUE(b.unsent());
  TEST_ASSERT_EQUAL_STRING("+447700900001", b.to());
  b.sent();
  TEST_ASSERT_FALSE(b.unsent());
}

void test_stop_ends_tracking_but_a_new_kill_starts_it_again() {
  Tracker t;
  t.kill("+447700900001");
  t.setBlocked(true);
  TEST_ASSERT_TRUE(t.stop());
  TEST_ASSERT_FALSE(t.stop());
  t.setBlocked(true);  // the block is still there, tracking stays off
  TEST_ASSERT_FALSE(t.active());
  Tracker after;  // also after a restart
  after.restore(t.state());
  after.setBlocked(true);
  TEST_ASSERT_FALSE(after.active());
  t.kill("+447700900002");
  TEST_ASSERT_TRUE(t.active());
}

void test_release_ends_both() {
  Tracker t;
  t.kill("+447700900001");
  t.setBlocked(true);
  t.track("+447700900001");
  t.setBlocked(false);
  TEST_ASSERT_FALSE(t.active());
  // A mode reading from just before the release does not start it again.
  t.kill("+447700900001");
  t.setBlocked(true);
  t.release();
  t.setBlocked(true);
  TEST_ASSERT_FALSE(t.active());
}

void test_track_without_a_block_is_not_ended_by_the_mode() {
  Tracker t;
  t.setBlocked(false);
  t.track("+447700900001");
  t.setBlocked(false);
  TEST_ASSERT_TRUE(t.active());
}

void test_console_kill_starts_tracking_to_the_first_number() {
  Tracker t;
  t.setBlocked(true);
  TEST_ASSERT_TRUE(t.active());
  TEST_ASSERT_EQUAL_STRING("", t.to());
}

void test_next_report_time() {
  Trip t;
  t.tr.kill(nullptr);
  t.run(900);
  TEST_ASSERT_TRUE(t.tr.stopped());
  const uint32_t next = t.tr.nextReportS();
  TEST_ASSERT_GREATER_THAN_UINT32(10000, next);
  t.tr.tick(next);  // the sleep
  TEST_ASSERT_TRUE(t.tr.fixDue(false, false));
}

void test_distance() {
  TEST_ASSERT_UINT32_WITHIN(5, 1113, standby::distanceM(at(10000000, 0), at(10010000, 0)));
  modem::Position a = at(60000000, 0);
  modem::Position b = a;
  b.lon_udeg += 10000;
  TEST_ASSERT_UINT32_WITHIN(5, 557, standby::distanceM(a, b));
  a.lat_udeg = b.lat_udeg = 0;
  a.lon_udeg = 179999000;
  b.lon_udeg = -179999000;
  TEST_ASSERT_UINT32_WITHIN(5, 223, standby::distanceM(a, b));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_car_power_or_no_data_never_sleeps);
  RUN_TEST(test_a_short_dip_is_not_a_loss);
  RUN_TEST(test_awake_six_hours_then_wakes_every_three_then_off);
  RUN_TEST(test_car_power_resets_the_timers);
  RUN_TEST(test_timers_go_on_after_a_restart);
  RUN_TEST(test_the_key_keeps_it_awake);
  RUN_TEST(test_low_cell_switches_off_early);
  RUN_TEST(test_a_text_keeps_it_awake_ten_minutes);
  RUN_TEST(test_unfinished_work_delays_sleep_but_not_for_ever);
  RUN_TEST(test_tracking_overrides_the_24_hours_until_the_cut_off);
  RUN_TEST(test_a_stopped_tracked_car_sleeps_before_six_hours);
  RUN_TEST(test_moving_car_is_sent_every_two_minutes);
  RUN_TEST(test_stopped_after_ten_slow_minutes_then_every_three_hours);
  RUN_TEST(test_a_traffic_light_is_not_a_stop);
  RUN_TEST(test_block_with_car_power_is_silent_until_it_moves);
  RUN_TEST(test_block_then_car_power_lost_sends_at_once);
  RUN_TEST(test_track_sends_with_car_power_too);
  RUN_TEST(test_key_on_and_not_blocked_checks_every_two_minutes);
  RUN_TEST(test_no_sky_counts_as_stopped_and_sends_the_last_position);
  RUN_TEST(test_unsent_position_waits_and_survives);
  RUN_TEST(test_stop_ends_tracking_but_a_new_kill_starts_it_again);
  RUN_TEST(test_release_ends_both);
  RUN_TEST(test_track_without_a_block_is_not_ended_by_the_mode);
  RUN_TEST(test_console_kill_starts_tracking_to_the_first_number);
  RUN_TEST(test_next_report_time);
  RUN_TEST(test_distance);
  return UNITY_END();
}
