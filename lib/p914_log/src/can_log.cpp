#include "can_log.h"

#include <string.h>

namespace canlog {
namespace {

constexpr char kHex[] = "0123456789ABCDEF";

// Write `v` as exactly `digits` decimal digits (zero padded) at `p`.
char* putDec(char* p, uint64_t v, int digits) {
  for (int i = digits - 1; i >= 0; --i) {
    p[i] = static_cast<char>('0' + (v % 10u));
    v /= 10u;
  }
  return p + digits;
}

char* putHex(char* p, uint32_t v, int digits) {
  for (int i = digits - 1; i >= 0; --i) {
    p[i] = kHex[v & 0xFu];
    v >>= 4;
  }
  return p + digits;
}

char upper(char c) { return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c; }

}  // namespace

size_t formatLine(char* out, size_t cap, int64_t t_us, const p914::CanFrame& frame,
                  Direction dir) {
  if (out == nullptr || cap < kMaxLineLen + 1 || t_us < 0) return 0;
  const uint64_t us = static_cast<uint64_t>(t_us);
  uint64_t secs = us / 1000000u;
  if (secs > 9999999999ull) secs = 9999999999ull;  // 317 years of uptime

  char* p = out;
  *p++ = '(';
  p = putDec(p, secs, 10);
  *p++ = '.';
  p = putDec(p, us % 1000000u, 6);
  *p++ = ')';
  *p++ = ' ';
  for (const char* i = kInterface; *i != '\0'; ++i) *p++ = *i;
  *p++ = ' ';
  if (frame.extended) {
    p = putHex(p, frame.id & 0x1FFFFFFFu, 8);
  } else {
    p = putHex(p, frame.id & 0x7FFu, 3);
  }
  *p++ = '#';
  const uint8_t dlc = frame.dlc > 8 ? 8 : frame.dlc;
  if (frame.rtr) {
    *p++ = 'R';
    if (dlc > 0) *p++ = static_cast<char>('0' + dlc);
  } else {
    for (uint8_t i = 0; i < dlc; ++i) p = putHex(p, frame.data[i], 2);
  }
  *p++ = ' ';
  *p++ = dir == Direction::kTx ? 'T' : 'R';
  *p++ = '\n';
  *p = '\0';
  return static_cast<size_t>(p - out);
}

bool formatLogName(uint32_t number, bool info_file, char* out, size_t cap) {
  if (out == nullptr || cap < kNameLen + 1 || number == 0 || number > kMaxLogNumber) return false;
  char* p = out;
  *p++ = 'L';
  *p++ = 'O';
  *p++ = 'G';
  p = putDec(p, number, 5);
  memcpy(p, info_file ? ".TXT" : ".LOG", 5);  // with the NUL
  return true;
}

bool parseLogName(const char* name, uint32_t& number) {
  if (name == nullptr) return false;
  const char* slash = strrchr(name, '/');
  if (slash != nullptr) name = slash + 1;
  if (strlen(name) != kNameLen) return false;
  if (upper(name[0]) != 'L' || upper(name[1]) != 'O' || upper(name[2]) != 'G') return false;
  uint32_t n = 0;
  for (int i = 3; i < 8; ++i) {
    if (name[i] < '0' || name[i] > '9') return false;
    n = n * 10u + static_cast<uint32_t>(name[i] - '0');
  }
  if (name[8] != '.' || upper(name[9]) != 'L' || upper(name[10]) != 'O' || upper(name[11]) != 'G') {
    return false;
  }
  if (n == 0) return false;
  number = n;
  return true;
}

void DirScan::add(const char* name) {
  uint32_t n = 0;
  if (!parseLogName(name, n)) return;
  ++count;
  if (lowest == 0 || n < lowest) lowest = n;
  if (n > highest) highest = n;
}

uint32_t nextLogNumber(uint32_t highest) {
  return (highest >= kMaxLogNumber) ? 1u : highest + 1u;
}

bool writeDue(size_t buffered, size_t chunk, int64_t now_us, int64_t last_write_us,
              int64_t max_wait_us) {
  if (buffered == 0) return false;
  if (buffered >= chunk) return true;
  return now_us - last_write_us >= max_wait_us;
}

bool rotateDue(uint64_t file_bytes, size_t next_write, uint64_t max_bytes) {
  return file_bytes > 0 && file_bytes + next_write > max_bytes;
}

SpaceAction spaceAction(uint64_t free_bytes, uint64_t reserve_bytes, uint32_t deletable) {
  if (free_bytes >= reserve_bytes) return SpaceAction::kOk;
  return deletable > 0 ? SpaceAction::kDeleteOldest : SpaceAction::kFull;
}

uint64_t reserveBytes(uint64_t card_bytes, uint64_t max_reserve) {
  const uint64_t eighth = card_bytes / 8u;
  return eighth < max_reserve ? eighth : max_reserve;
}

uint64_t maxFileBytes(uint64_t card_bytes, uint64_t max_file) {
  const uint64_t quarter = card_bytes / 4u;
  return quarter < max_file ? quarter : max_file;
}

uint32_t retryDelayMs(uint32_t attempt, uint32_t min_ms, uint32_t max_ms) {
  uint32_t d = min_ms;
  for (uint32_t i = 1; i < attempt && d < max_ms; ++i) d *= 2;
  return d > max_ms ? max_ms : d;
}

}  // namespace canlog
