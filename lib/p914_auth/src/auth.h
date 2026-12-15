// auth.h - Secrets and lockout for Node C (docs/node_c.md "Authentication").
//
// - SHA-256 (FIPS 180-4), so secrets are stored only as a salted hash.
// - SecretRecord: random per-secret salt + SHA-256(salt || secret). The
//   secret itself is never stored, printed or sent anywhere.
// - Lockout: N wrong tries in a row lock the input for a while.
//
// Step 3 uses these for the hidden release button's tap code; step 4 adds
// the SMS passphrase, YES confirmation numbers and command parsing here.
//
// No Arduino or ESP-IDF headers: built and unit tested on the native
// platform. The caller supplies random salt bytes (esp_fill_random on the
// board).
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace auth {

constexpr size_t kHashLen = 32;
constexpr size_t kSaltLen = 16;

class Sha256 {
 public:
  Sha256() { reset(); }
  void reset();
  void update(const uint8_t* data, size_t len);
  void finish(uint8_t out[kHashLen]);

 private:
  void block(const uint8_t* p);
  uint32_t h_[8] = {};
  uint8_t buf_[64] = {};
  size_t buf_len_ = 0;
  uint64_t total_len_ = 0;
};

void sha256(const uint8_t* data, size_t len, uint8_t out[kHashLen]);

// What NVS keeps for one secret: salt and SHA-256(salt || secret).
struct SecretRecord {
  uint8_t salt[kSaltLen] = {};
  uint8_t hash[kHashLen] = {};
};

// Build a record from fresh random salt bytes and the secret.
SecretRecord makeRecord(const uint8_t salt[kSaltLen], const char* secret, size_t len);

// True when `secret` matches the record. The comparison takes the same time
// whatever the bytes are.
bool verify(const SecretRecord& rec, const char* secret, size_t len);

// An all-zero record means "no secret set".
bool isSet(const SecretRecord& rec);

bool constantTimeEqual(const uint8_t* a, const uint8_t* b, size_t len);

// Overwrite a buffer that held a secret (not optimised away).
void wipe(void* p, size_t len);

// N wrong tries in a row lock the input for `lock_ms`. A right try resets the
// count. Times are milliseconds from a free-running counter (wrap-safe).
class Lockout {
 public:
  Lockout(uint8_t max_strikes, uint32_t lock_ms) : max_strikes_(max_strikes), lock_ms_(lock_ms) {}

  bool locked(uint32_t now_ms) const;
  uint32_t remainingMs(uint32_t now_ms) const;
  // A wrong try. Returns true when this try started a lockout.
  bool fail(uint32_t now_ms);
  void succeed() { strikes_ = 0; }
  uint8_t strikes() const { return strikes_; }
  uint32_t lockouts() const { return lockouts_; }

 private:
  uint8_t max_strikes_;
  uint32_t lock_ms_;
  uint8_t strikes_ = 0;
  bool locked_ = false;
  uint32_t locked_at_ms_ = 0;
  uint32_t lockouts_ = 0;
};

}  // namespace auth
