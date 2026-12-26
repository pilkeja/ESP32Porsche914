#include "sms_gate.h"

#include <string.h>

namespace sms {

namespace {

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }
bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
bool digit(char c) { return c >= '0' && c <= '9'; }

// Takes the next word off `p` if it is `word` (any case).
bool takeWord(const char*& p, const char* word) {
  const char* q = p;
  while (space(*q)) ++q;
  for (; *word != '\0'; ++word, ++q) {
    if (lower(*q) != lower(*word)) return false;
  }
  if (*q != '\0' && !space(*q)) return false;
  p = q;
  return true;
}

}  // namespace

bool normalizeNumber(const char* in, char out[kNumberCap]) {
  if (in == nullptr) return false;
  size_t n = 0;
  for (; *in != '\0'; ++in) {
    const char c = *in;
    if (c == '+' && n == 0) {
      out[n++] = c;
    } else if (digit(c) && n > 0 && n <= 15) {
      out[n++] = c;
    } else if (c != ' ' && c != '-' && c != '(' && c != ')') {
      return false;
    }
  }
  out[n] = '\0';
  return n >= 9;  // "+" and at least 8 digits
}

int findNumber(const NumberList& list, const char* from) {
  char n[kNumberCap];
  if (!normalizeNumber(from, n)) return -1;
  for (uint8_t i = 0; i < list.count && i < kMaxNumbers; ++i) {
    if (strncmp(list.number[i], n, kNumberCap) == 0) return i;
  }
  return -1;
}

size_t normalizePassphrase(const char* in, char* out, size_t cap) {
  size_t n = 0;
  bool gap = false;
  for (; *in != '\0'; ++in) {
    if (space(*in)) {
      gap = n > 0;
      continue;
    }
    if (n + (gap ? 2 : 1) >= cap) return 0;
    if (gap) out[n++] = ' ';
    gap = false;
    out[n++] = lower(*in);
  }
  out[n] = '\0';
  return n;
}

const char* verbName(Verb v) {
  switch (v) {
    case Verb::kStatus: return "STATUS";
    case Verb::kLocate: return "LOCATE";
    case Verb::kArm: return "ARM";
    case Verb::kDisarm: return "DISARM";
    case Verb::kKill: return "KILL";
    case Verb::kRelease: return "RELEASE";
    case Verb::kTrack: return "TRACK";
    case Verb::kStop: return "STOP";
  }
  return "?";
}

bool isRoutine(Action a) {
  switch (a) {
    case Action::kHelp:
    case Action::kNoPassphrase:
    case Action::kWrong:
    case Action::kNotWaiting:
    case Action::kExpired:
    case Action::kStatus: return true;
    case Action::kIgnore:
    case Action::kPassLocked:
    case Action::kConfirmLocked:
    case Action::kConfirm:
    case Action::kLocate:
    case Action::kExecute: return false;
  }
  return true;
}

void Gate::forget() {
  for (Pending& p : pending_) p = Pending();
}

Decision Gate::handle(const NumberList& list, const auth::SecretRecord& secret, const char* from,
                      const char* text, uint32_t now_ms, uint32_t random) {
  Decision d;
  d.sender = findNumber(list, from);
  if (d.sender < 0 || confirmLocked(now_ms)) {
    ++ignored_;
    return d;
  }
  Pending& pend = pending_[d.sender];
  const char* p = text;

  if (takeWord(p, "STATUS")) {  // allowed numbers only, no passphrase (C8)
    d.action = Action::kStatus;
    return d;
  }

  if (takeWord(p, "YES")) {
    if (!pend.active) {
      d.action = Action::kNotWaiting;
      return d;
    }
    if (static_cast<uint32_t>(now_ms - pend.since_ms) >= cfg_.confirm_ms) {
      pend.active = false;
      d.action = Action::kExpired;
      return d;
    }
    while (space(*p)) ++p;
    uint32_t code = 0;
    int digits = 0;
    for (; digit(*p) && digits < 6; ++p, ++digits) code = code * 10 + static_cast<uint32_t>(*p - '0');
    while (space(*p)) ++p;
    if (digits != 4 || *p != '\0' || code != pend.code) {
      ++bad_;
      d.action = Action::kWrong;
      if (yes_.fail(now_ms)) {
        forget();
        d.action = Action::kConfirmLocked;
      }
      return d;
    }
    pend.active = false;
    d.verb = pend.verb;
    yes_.succeed();
    d.action = Action::kExecute;
    return d;
  }

  static constexpr Verb kVerbs[] = {Verb::kLocate, Verb::kArm, Verb::kDisarm, Verb::kKill,
                                    Verb::kRelease, Verb::kTrack, Verb::kStop};
  bool found = false;
  for (Verb v : kVerbs) {
    if (takeWord(p, verbName(v))) {
      d.verb = v;
      found = true;
      break;
    }
  }
  if (!found) {
    d.action = Action::kHelp;
    return d;
  }
  if (!auth::isSet(secret)) {
    d.action = Action::kNoPassphrase;
    return d;
  }
  char pass[kTextCap];
  const size_t len = normalizePassphrase(p, pass, sizeof(pass));
  const bool ok = len > 0 && auth::verify(secret, pass, len);
  auth::wipe(pass, sizeof(pass));
  if (!ok) {
    if (passLocked(now_ms)) {
      ++ignored_;
      return d;
    }
    ++bad_;
    // Waiting confirmations are kept: each had the right passphrase.
    d.action = pass_.fail(now_ms) ? Action::kPassLocked : Action::kWrong;
    return d;
  }
  pass_.succeed();
  if (d.verb == Verb::kLocate) {
    d.action = Action::kLocate;
    return d;
  }
  pend.active = true;
  pend.verb = d.verb;
  pend.code = static_cast<uint16_t>(1000 + random % 9000);
  pend.since_ms = now_ms;
  d.code = pend.code;
  d.action = Action::kConfirm;
  return d;
}

}  // namespace sms
