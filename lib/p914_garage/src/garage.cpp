#include "garage.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

namespace garage {

void Session::request(uint32_t now_ms) {
  if (state_ == State::kOn) return;
  state_ = State::kWaiting;
  reason_ = Reason::kNone;
  requested_at_ms_ = now_ms;
}

void Session::cancel() {
  if (state_ != State::kOff) end(Reason::kStoppedByUser);
}

void Session::end(Reason why) {
  state_ = State::kOff;
  reason_ = why;
}

bool Session::update(const Inputs& in) {
  const State before_state = state_;
  const Reason before_reason = reason_;
  const uint32_t now = in.now_ms;

  // Settle timers run all the time, so a key that has been off for an hour
  // counts at once when the request comes.
  const bool key_off = in.ignition_fitted && !in.key_on;
  if (!key_off) {
    key_off_seen_ = false;
  } else if (!key_off_seen_) {
    key_off_seen_ = true;
    key_off_since_ms_ = now;
  }
  const bool stopped = in.rpm_installed && !in.engine_turning;
  if (!stopped) {
    stopped_seen_ = false;
  } else if (!stopped_seen_) {
    stopped_seen_ = true;
    stopped_since_ms_ = now;
  }

  if (state_ == State::kOff) return false;

  // Things that cannot fix themselves while waiting: end at once.
  if (!in.board_ok) {
    end(Reason::kBoardFailed);
  } else if (!in.credentials_set) {
    end(Reason::kNoPasswords);
  } else if (in.live_mode && !in.ignition_fitted) {
    end(Reason::kIgnitionNotFitted);
  } else if (!in.rpm_installed) {
    end(Reason::kRpmNotInstalled);
  } else {
    // What stops the radio right now.
    Reason block = Reason::kNone;
    if (in.live_mode && in.key_on) {
      block = Reason::kKeyOn;
    } else if (in.engine_turning) {
      block = Reason::kEngineTurning;
    } else if (in.moving) {
      block = Reason::kMoving;
    }

    if (state_ == State::kOn) {
      if (in.devices > 0) last_device_ms_ = now;
      if (block != Reason::kNone) {
        end(block);
      } else if (now - on_since_ms_ >= limits_.max_ms) {
        end(Reason::kMaxTime);
      } else if (now - last_device_ms_ >= limits_.idle_ms) {
        end(Reason::kIdleTimeout);
      }
    } else {  // waiting
      if (block == Reason::kNone) {
        const bool key_settled =
            !in.live_mode || (key_off_seen_ && now - key_off_since_ms_ >= limits_.key_off_settle_ms);
        const bool engine_settled =
            stopped_seen_ && now - stopped_since_ms_ >= limits_.engine_stopped_ms;
        if (!key_settled || !engine_settled) block = Reason::kSettling;
      }
      if (block == Reason::kNone) {
        state_ = State::kOn;
        reason_ = Reason::kNone;
        on_since_ms_ = now;
        last_device_ms_ = now;
        ++sessions_;
      } else if (now - requested_at_ms_ >= limits_.request_ms) {
        end(Reason::kRequestExpired);
      } else {
        reason_ = block;
      }
    }
  }
  return state_ != before_state || reason_ != before_reason;
}

uint32_t Session::remainingMs(uint32_t now_ms) const {
  if (state_ != State::kOn) return 0;
  const uint32_t on_for = now_ms - on_since_ms_;
  const uint32_t idle_for = now_ms - last_device_ms_;
  const uint32_t max_left = on_for >= limits_.max_ms ? 0 : limits_.max_ms - on_for;
  const uint32_t idle_left = idle_for >= limits_.idle_ms ? 0 : limits_.idle_ms - idle_for;
  return max_left < idle_left ? max_left : idle_left;
}

const char* stateName(State s) {
  switch (s) {
    case State::kOff: return "off";
    case State::kWaiting: return "waiting";
    case State::kOn: return "on";
  }
  return "?";
}

const char* reasonName(Reason r) {
  switch (r) {
    case Reason::kNone: return "-";
    case Reason::kStoppedByUser: return "switched off";
    case Reason::kBoardFailed: return "board check failed";
    case Reason::kNoPasswords: return "passwords not set (wifi pass set / wifi webpass set)";
    case Reason::kIgnitionNotFitted: return "ignition sense not fitted yet (live mode needs it)";
    case Reason::kRpmNotInstalled: return "RPM not installed: cannot tell the engine is stopped";
    case Reason::kKeyOn: return "key on";
    case Reason::kEngineTurning: return "engine turning";
    case Reason::kMoving: return "car moving (GPS)";
    case Reason::kSettling: return "waiting for key off and engine stopped for 5 s";
    case Reason::kRequestExpired: return "request expired (conditions not met in 10 min)";
    case Reason::kIdleTimeout: return "no device for 15 min";
    case Reason::kMaxTime: return "60 min limit reached";
  }
  return "?";
}

namespace {

bool printableBetween(const char* s, size_t min_len, size_t max_len) {
  if (s == nullptr) return false;
  size_t n = 0;
  for (; s[n] != '\0'; ++n) {
    if (n >= max_len) return false;
    const unsigned char c = static_cast<unsigned char>(s[n]);
    if (c < 0x20 || c > 0x7E) return false;
  }
  return n >= min_len;
}

int hexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

}  // namespace

bool validWifiPassword(const char* s) { return printableBetween(s, kWifiPassMin, kWifiPassMax); }

bool validWebPassword(const char* s) { return printableBetween(s, kWebPassMin, kWebPassMax); }

bool formatSsid(const uint8_t mac[6], char* out, size_t cap) {
  if (mac == nullptr || out == nullptr || cap < kSsidLen + 1) return false;
  snprintf(out, cap, "P914-%02X%02X", mac[4], mac[5]);
  return true;
}

bool toHex(const uint8_t* data, size_t len, char* out, size_t cap) {
  if (out == nullptr || cap < 2 * len + 1) return false;
  static const char kDigits[] = "0123456789abcdef";
  for (size_t i = 0; i < len; ++i) {
    out[2 * i] = kDigits[data[i] >> 4];
    out[2 * i + 1] = kDigits[data[i] & 0x0F];
  }
  out[2 * len] = '\0';
  return true;
}

bool formValue(const char* body, const char* key, char* out, size_t cap) {
  if (body == nullptr || key == nullptr || out == nullptr || cap == 0) return false;
  const size_t key_len = strlen(key);
  const char* p = body;
  while (*p != '\0') {
    const char* field = p;
    while (*p != '\0' && *p != '&') ++p;
    const char* end = p;
    if (*p == '&') ++p;
    if (static_cast<size_t>(end - field) > key_len && strncmp(field, key, key_len) == 0 &&
        field[key_len] == '=') {
      size_t n = 0;
      for (const char* v = field + key_len + 1; v < end; ++v) {
        int c = static_cast<unsigned char>(*v);
        if (c == '+') {
          c = ' ';
        } else if (c == '%') {
          if (end - v < 3) return false;
          const int hi = hexValue(static_cast<char>(tolower(static_cast<unsigned char>(v[1]))));
          const int lo = hexValue(static_cast<char>(tolower(static_cast<unsigned char>(v[2]))));
          if (hi < 0 || lo < 0) return false;
          c = hi * 16 + lo;
          v += 2;
        }
        if (c < 0x20 || c == 0x7F) return false;
        if (n + 1 >= cap) return false;
        out[n++] = static_cast<char>(c);
      }
      out[n] = '\0';
      return true;
    }
  }
  return false;
}

bool tokenMatches(const char* presented, const char* token) {
  if (presented == nullptr || token == nullptr) return false;
  if (strlen(token) != kTokenHexLen || strlen(presented) != kTokenHexLen) return false;
  uint8_t diff = 0;
  for (size_t i = 0; i < kTokenHexLen; ++i) {
    diff |= static_cast<uint8_t>(presented[i] ^ token[i]);
    diff |= static_cast<uint8_t>(hexValue(token[i]) < 0 ? 1 : 0);
  }
  return diff == 0;
}

bool parseFileRequest(const char* name, uint32_t& number, bool& info_file) {
  // Exactly "LOG" + 5 digits + "." + "LOG" or "TXT".
  if (name == nullptr || strlen(name) != 12) return false;
  char up[13];
  for (size_t i = 0; i < 12; ++i) up[i] = static_cast<char>(toupper(static_cast<unsigned char>(name[i])));
  up[12] = '\0';
  if (strncmp(up, "LOG", 3) != 0 || up[8] != '.') return false;
  uint32_t n = 0;
  for (size_t i = 3; i < 8; ++i) {
    if (up[i] < '0' || up[i] > '9') return false;
    n = n * 10u + static_cast<uint32_t>(up[i] - '0');
  }
  if (n == 0) return false;
  if (strcmp(up + 9, "LOG") == 0) {
    info_file = false;
  } else if (strcmp(up + 9, "TXT") == 0) {
    info_file = true;
  } else {
    return false;
  }
  number = n;
  return true;
}

}  // namespace garage
