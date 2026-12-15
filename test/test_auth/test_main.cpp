// Native tests for lib/p914_auth: SHA-256 against the FIPS 180-4 / NIST
// vectors, salted secret records and the lockout counter.
#include <stdio.h>
#include <string.h>

#include <auth.h>
#include <unity.h>

void setUp() {}
void tearDown() {}

namespace {

void hex(const uint8_t* h, char* out) {
  for (size_t i = 0; i < auth::kHashLen; ++i) snprintf(out + 2 * i, 3, "%02x", h[i]);
}

void expectSha(const char* msg, const char* expected) {
  uint8_t h[auth::kHashLen];
  auth::sha256(reinterpret_cast<const uint8_t*>(msg), strlen(msg), h);
  char s[2 * auth::kHashLen + 1];
  hex(h, s);
  TEST_ASSERT_EQUAL_STRING(expected, s);
}

const uint8_t kSaltA[auth::kSaltLen] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
const uint8_t kSaltB[auth::kSaltLen] = {16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1};

}  // namespace

void test_sha256_vectors() {
  expectSha("", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  expectSha("abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  expectSha("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
            "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
}

void test_sha256_long_and_split_updates() {
  // One million 'a' (FIPS 180-4 test 3), fed in uneven pieces.
  auth::Sha256 s;
  uint8_t chunk[997];
  memset(chunk, 'a', sizeof(chunk));
  size_t left = 1000000;
  while (left > 0) {
    const size_t n = left < sizeof(chunk) ? left : sizeof(chunk);
    s.update(chunk, n);
    left -= n;
  }
  uint8_t h[auth::kHashLen];
  s.finish(h);
  char out[2 * auth::kHashLen + 1];
  hex(h, out);
  TEST_ASSERT_EQUAL_STRING("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", out);
}

void test_sha256_padding_boundaries() {
  // 55, 56 and 64 bytes cross the padding edge cases; compare split vs whole.
  const size_t lens[] = {55, 56, 63, 64, 65, 119, 120};
  for (size_t len : lens) {
    uint8_t msg[128];
    for (size_t i = 0; i < len; ++i) msg[i] = static_cast<uint8_t>(i * 7 + 3);
    uint8_t whole[auth::kHashLen], split[auth::kHashLen];
    auth::sha256(msg, len, whole);
    auth::Sha256 s;
    s.update(msg, 1);
    s.update(msg + 1, len - 1);
    s.finish(split);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(whole, split, auth::kHashLen);
  }
}

void test_record_verifies_only_the_right_secret() {
  const auth::SecretRecord rec = auth::makeRecord(kSaltA, "2741", 4);
  TEST_ASSERT_TRUE(auth::isSet(rec));
  TEST_ASSERT_TRUE(auth::verify(rec, "2741", 4));
  TEST_ASSERT_FALSE(auth::verify(rec, "2742", 4));
  TEST_ASSERT_FALSE(auth::verify(rec, "274", 3));
  TEST_ASSERT_FALSE(auth::verify(rec, "27411", 5));
}

void test_record_hash_depends_on_salt_and_hides_secret() {
  const auth::SecretRecord a = auth::makeRecord(kSaltA, "2741", 4);
  const auth::SecretRecord b = auth::makeRecord(kSaltB, "2741", 4);
  TEST_ASSERT_FALSE(memcmp(a.hash, b.hash, auth::kHashLen) == 0);
  // The stored hash is not the plain hash of the secret.
  uint8_t plain[auth::kHashLen];
  auth::sha256(reinterpret_cast<const uint8_t*>("2741"), 4, plain);
  TEST_ASSERT_FALSE(memcmp(a.hash, plain, auth::kHashLen) == 0);
  // The secret's text appears nowhere in the record.
  const uint8_t* raw = reinterpret_cast<const uint8_t*>(&a);
  for (size_t i = 0; i + 4 <= sizeof(a); ++i) TEST_ASSERT_FALSE(memcmp(raw + i, "2741", 4) == 0);
}

void test_empty_record_never_verifies() {
  const auth::SecretRecord empty;
  TEST_ASSERT_FALSE(auth::isSet(empty));
  TEST_ASSERT_FALSE(auth::verify(empty, "", 0));
  TEST_ASSERT_FALSE(auth::verify(empty, "1111", 4));
}

void test_constant_time_equal() {
  const uint8_t a[4] = {1, 2, 3, 4};
  const uint8_t b[4] = {1, 2, 3, 5};
  TEST_ASSERT_TRUE(auth::constantTimeEqual(a, a, 4));
  TEST_ASSERT_FALSE(auth::constantTimeEqual(a, b, 4));
  TEST_ASSERT_TRUE(auth::constantTimeEqual(a, b, 3));
}

void test_wipe() {
  char buf[8] = "secret";
  auth::wipe(buf, sizeof(buf));
  for (char c : buf) TEST_ASSERT_EQUAL(0, c);
}

void test_lockout_after_three_strikes() {
  auth::Lockout l(3, 1000);
  TEST_ASSERT_FALSE(l.fail(0));
  TEST_ASSERT_FALSE(l.fail(10));
  TEST_ASSERT_FALSE(l.locked(10));
  TEST_ASSERT_TRUE(l.fail(20));
  TEST_ASSERT_TRUE(l.locked(20));
  TEST_ASSERT_EQUAL_UINT32(500, l.remainingMs(520));
  TEST_ASSERT_FALSE(l.fail(500));  // tries while locked do not extend it
  TEST_ASSERT_TRUE(l.locked(1019));
  TEST_ASSERT_FALSE(l.locked(1020));
  TEST_ASSERT_EQUAL_UINT32(1, l.lockouts());
  // Three fresh tries after the lockout ends.
  TEST_ASSERT_FALSE(l.fail(1100));
  TEST_ASSERT_FALSE(l.fail(1200));
  TEST_ASSERT_TRUE(l.fail(1300));
}

void test_lockout_success_resets_count() {
  auth::Lockout l(3, 1000);
  l.fail(0);
  l.fail(1);
  l.succeed();
  TEST_ASSERT_FALSE(l.fail(2));
  TEST_ASSERT_FALSE(l.fail(3));
  TEST_ASSERT_TRUE(l.fail(4));
}

void test_lockout_survives_timer_wrap() {
  auth::Lockout l(1, 1000);
  TEST_ASSERT_TRUE(l.fail(0xFFFFFF00u));
  TEST_ASSERT_TRUE(l.locked(0x00000100u));   // 512 ms later, across the wrap
  TEST_ASSERT_FALSE(l.locked(0x00000300u));  // 1024 ms later
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_sha256_vectors);
  RUN_TEST(test_sha256_long_and_split_updates);
  RUN_TEST(test_sha256_padding_boundaries);
  RUN_TEST(test_record_verifies_only_the_right_secret);
  RUN_TEST(test_record_hash_depends_on_salt_and_hides_secret);
  RUN_TEST(test_empty_record_never_verifies);
  RUN_TEST(test_constant_time_equal);
  RUN_TEST(test_wipe);
  RUN_TEST(test_lockout_after_three_strikes);
  RUN_TEST(test_lockout_success_resets_count);
  RUN_TEST(test_lockout_survives_timer_wrap);
  return UNITY_END();
}
