// sms_gate.h - Who may do what by text message (docs/node_c.md
// "Authentication" and "SMS commands").
//
// The gate takes one incoming text and says what to do with it. It checks the
// sender against the allowed numbers, the passphrase against its salted
// hash, asks for a YES confirmation before anything changes, and locks out
// after 3 bad tries. It sends nothing and drives nothing itself.
//
// Two lockouts, counted apart:
// - wrong passphrases: only wrong ones are ignored until it ends. The right
//   passphrase, STATUS and a waiting confirmation go on working.
// - wrong YES numbers, counted only while a confirmation is waiting: every
//   text is ignored until it ends.
//
// Sender numbers can be faked; that is why a change needs the YES reply,
// which only the real phone receives.
//
// No Arduino or ESP-IDF headers: built and unit tested on the native platform.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "auth.h"

namespace sms {

constexpr size_t kNumberCap = 20;  // "+" and up to 15 digits, with room
constexpr uint8_t kMaxNumbers = 3;
constexpr size_t kPassphraseMin = 6;
constexpr size_t kTextCap = 161;  // one SMS and its terminator

// The allowed numbers, as kept in NVS.
struct NumberList {
  uint8_t count = 0;
  char number[kMaxNumbers][kNumberCap] = {};
};

// "+44 7700 900-123" -> "+447700900123". False unless it is a "+", then 8 to
// 15 digits (spaces, dashes and brackets are ignored).
bool normalizeNumber(const char* in, char out[kNumberCap]);
// Index of a sender in the list, or -1.
int findNumber(const NumberList& list, const char* from);

// Lower case, single spaces, no space at either end. Returns the length, or 0
// when it does not fit.
size_t normalizePassphrase(const char* in, char* out, size_t cap);

enum class Verb : uint8_t { kStatus, kLocate, kArm, kDisarm, kKill, kRelease, kTrack, kStop };
const char* verbName(Verb v);

enum class Action : uint8_t {
  kIgnore,        // unknown number, or refused by a lockout: no reply
  kHelp,          // allowed number, not a command
  kNoPassphrase,  // no passphrase has been set on the board yet
  kWrong,         // wrong passphrase or YES number
  kPassLocked,    // third wrong passphrase: tell every allowed number
  kConfirmLocked, // third wrong YES number: tell every allowed number
  kNotWaiting,    // YES with no confirmation waiting for this number
  kExpired,       // YES came after the 5 minutes
  kConfirm,       // ask for YES `code`
  kStatus,        // report the status
  kLocate,        // report the position
  kExecute,       // carry out `verb`
};

// Answers that were given without a right passphrase or YES number. They get
// only a part of the hourly texts (modem::SendCap).
bool isRoutine(Action a);

struct Decision {
  Action action = Action::kIgnore;
  Verb verb = Verb::kStatus;
  int sender = -1;    // index in the number list
  uint16_t code = 0;  // kConfirm only
};

struct GateConfig {
  uint8_t max_strikes = 3;
  uint32_t lock_ms = 3600u * 1000u;
  uint32_t confirm_ms = 300u * 1000u;
};

class Gate {
 public:
  explicit Gate(const GateConfig& cfg = GateConfig())
      : cfg_(cfg), pass_(cfg.max_strikes, cfg.lock_ms), yes_(cfg.max_strikes, cfg.lock_ms) {}

  // `random` supplies the confirmation number (esp_random on the board).
  Decision handle(const NumberList& list, const auth::SecretRecord& secret, const char* from,
                  const char* text, uint32_t now_ms, uint32_t random);

  // Drop every waiting confirmation (the numbers or passphrase changed).
  void forget();

  bool passLocked(uint32_t now_ms) const { return pass_.locked(now_ms); }
  bool confirmLocked(uint32_t now_ms) const { return yes_.locked(now_ms); }
  uint32_t ignored() const { return ignored_; }
  uint32_t badTries() const { return bad_; }

 private:
  struct Pending {
    bool active = false;
    Verb verb = Verb::kStatus;
    uint16_t code = 0;
    uint32_t since_ms = 0;
  };
  GateConfig cfg_;
  // Two counters: a right passphrase must not reset the wrong YES numbers,
  // or the YES number could be guessed by sending the command again.
  auth::Lockout pass_;
  auth::Lockout yes_;
  Pending pending_[kMaxNumbers];
  uint32_t ignored_ = 0;
  uint32_t bad_ = 0;
};

}  // namespace sms
