// Native tests for the SMS gate (lib/p914_auth/sms_gate): allowed numbers,
// passphrase, YES confirmation and lockout. Numbers and passphrase here are
// made up (the numbers are from Ofcom's range reserved for fiction).
#include <stdio.h>
#include <string.h>

#include <sms_gate.h>
#include <unity.h>

using sms::Action;
using sms::Verb;

void setUp() {}
void tearDown() {}

namespace {

const char* const kOwner = "+447700900001";
const char* const kSecond = "+447700900002";
const char* const kStranger = "+447700900999";
const uint8_t kSalt[auth::kSaltLen] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};

struct Rig {
  sms::Gate gate;
  sms::NumberList list;
  auth::SecretRecord secret;
  uint32_t now = 1000;

  Rig() {
    list.count = 2;
    strcpy(list.number[0], kOwner);
    strcpy(list.number[1], kSecond);
    secret = auth::makeRecord(kSalt, "green apple", strlen("green apple"));
  }
  sms::Decision send(const char* from, const char* text, uint32_t random = 0) {
    now += 1000;
    return gate.handle(list, secret, from, text, now, random);
  }
  sms::Decision yes(const char* from, uint16_t code) {
    char t[16];
    snprintf(t, sizeof(t), "YES %u", code);
    return send(from, t);
  }
};

}  // namespace

void test_numbers_are_normalised() {
  char out[sms::kNumberCap];
  TEST_ASSERT_TRUE(sms::normalizeNumber("+44 (7700) 900-001", out));
  TEST_ASSERT_EQUAL_STRING(kOwner, out);
  TEST_ASSERT_FALSE(sms::normalizeNumber("07700900001", out));  // needs the +country form
  TEST_ASSERT_FALSE(sms::normalizeNumber("+1234", out));
  TEST_ASSERT_FALSE(sms::normalizeNumber("+4477009000011234567", out));
  TEST_ASSERT_FALSE(sms::normalizeNumber("BANKNAME", out));
}

void test_passphrase_ignores_case_and_extra_spaces() {
  char out[32];
  TEST_ASSERT_EQUAL(11, sms::normalizePassphrase("  Green \t  APPLE  ", out, sizeof(out)));
  TEST_ASSERT_EQUAL_STRING("green apple", out);
  TEST_ASSERT_EQUAL(0, sms::normalizePassphrase("abcdef", out, 4));
}

void test_stranger_is_ignored() {
  Rig r;
  TEST_ASSERT_EQUAL(Action::kIgnore, r.send(kStranger, "STATUS").action);
  TEST_ASSERT_EQUAL(Action::kIgnore, r.send(kStranger, "KILL green apple").action);
  TEST_ASSERT_EQUAL_UINT32(2, r.gate.ignored());
  TEST_ASSERT_EQUAL_UINT32(0, r.gate.badTries());
}

void test_status_needs_no_passphrase() {
  Rig r;
  TEST_ASSERT_EQUAL(Action::kStatus, r.send(kOwner, " status ").action);
}

void test_kill_needs_passphrase_then_yes() {
  Rig r;
  const sms::Decision c = r.send(kOwner, "Kill  Green Apple", 3821);
  TEST_ASSERT_EQUAL(Action::kConfirm, c.action);
  TEST_ASSERT_EQUAL(4821, c.code);
  const sms::Decision d = r.yes(kOwner, c.code);
  TEST_ASSERT_EQUAL(Action::kExecute, d.action);
  TEST_ASSERT_EQUAL(Verb::kKill, d.verb);
  TEST_ASSERT_EQUAL(Action::kWrong, r.yes(kOwner, c.code).action);  // used once only
}

void test_yes_must_come_from_the_same_number() {
  Rig r;
  const sms::Decision c = r.send(kOwner, "release green apple", 1);
  TEST_ASSERT_EQUAL(Action::kWrong, r.yes(kSecond, c.code).action);
  TEST_ASSERT_EQUAL(Action::kExecute, r.yes(kOwner, c.code).action);
}

void test_yes_after_five_minutes_is_expired() {
  Rig r;
  const sms::Decision c = r.send(kOwner, "arm green apple", 1);
  r.now += 300000;
  TEST_ASSERT_EQUAL(Action::kExpired, r.yes(kOwner, c.code).action);
}

void test_locate_needs_passphrase_but_no_yes() {
  Rig r;
  TEST_ASSERT_EQUAL(Action::kWrong, r.send(kOwner, "LOCATE").action);
  TEST_ASSERT_EQUAL(Action::kLocate, r.send(kOwner, "LOCATE green apple").action);
}

void test_three_wrong_passphrases_lock_for_an_hour() {
  Rig r;
  TEST_ASSERT_EQUAL(Action::kWrong, r.send(kOwner, "kill red apple").action);
  TEST_ASSERT_EQUAL(Action::kWrong, r.send(kOwner, "kill red pear").action);
  TEST_ASSERT_EQUAL(Action::kLockedNow, r.send(kOwner, "kill red plum").action);
  TEST_ASSERT_EQUAL(Action::kIgnore, r.send(kOwner, "kill green apple").action);
  TEST_ASSERT_EQUAL(Action::kIgnore, r.send(kOwner, "STATUS").action);
  r.now += 3600000;
  TEST_ASSERT_EQUAL(Action::kConfirm, r.send(kOwner, "kill green apple").action);
}

void test_repeating_the_command_does_not_reset_yes_guesses() {
  Rig r;
  r.send(kOwner, "release green apple", 0);  // code 1000
  TEST_ASSERT_EQUAL(Action::kWrong, r.yes(kOwner, 2000).action);
  r.send(kOwner, "release green apple", 0);
  TEST_ASSERT_EQUAL(Action::kWrong, r.yes(kOwner, 2001).action);
  r.send(kOwner, "release green apple", 0);
  TEST_ASSERT_EQUAL(Action::kLockedNow, r.yes(kOwner, 2002).action);
}

void test_right_passphrase_resets_wrong_passphrases() {
  Rig r;
  r.send(kOwner, "kill nope");
  r.send(kOwner, "kill nope");
  r.send(kOwner, "locate green apple");
  TEST_ASSERT_EQUAL(Action::kWrong, r.send(kOwner, "kill nope").action);
}

void test_no_passphrase_set_and_unknown_words() {
  Rig r;
  TEST_ASSERT_EQUAL(Action::kHelp, r.send(kOwner, "hello").action);
  TEST_ASSERT_EQUAL(Action::kHelp, r.send(kOwner, "killer green apple").action);
  r.secret = auth::SecretRecord();
  TEST_ASSERT_EQUAL(Action::kNoPassphrase, r.send(kOwner, "kill green apple").action);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_numbers_are_normalised);
  RUN_TEST(test_passphrase_ignores_case_and_extra_spaces);
  RUN_TEST(test_stranger_is_ignored);
  RUN_TEST(test_status_needs_no_passphrase);
  RUN_TEST(test_kill_needs_passphrase_then_yes);
  RUN_TEST(test_yes_must_come_from_the_same_number);
  RUN_TEST(test_yes_after_five_minutes_is_expired);
  RUN_TEST(test_locate_needs_passphrase_but_no_yes);
  RUN_TEST(test_three_wrong_passphrases_lock_for_an_hour);
  RUN_TEST(test_repeating_the_command_does_not_reset_yes_guesses);
  RUN_TEST(test_right_passphrase_resets_wrong_passphrases);
  RUN_TEST(test_no_passphrase_set_and_unknown_words);
  return UNITY_END();
}
