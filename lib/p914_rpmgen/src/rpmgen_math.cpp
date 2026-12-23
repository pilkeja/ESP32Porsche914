#include "rpmgen_math.h"

#include <string.h>

namespace rpmgen {

namespace {

constexpr uint32_t kMaxPulsesPerRev = 12;

// Parse an unsigned decimal number that fills the whole string (after spaces).
bool parseUint(const char* s, uint32_t& out) {
  while (*s == ' ') ++s;
  if (*s == '\0') return false;
  uint32_t v = 0;
  for (; *s >= '0' && *s <= '9'; ++s) {
    v = v * 10 + static_cast<uint32_t>(*s - '0');
    if (v > 1000000) return false;
  }
  while (*s == ' ') ++s;
  if (*s != '\0') return false;
  out = v;
  return true;
}

// True when `line` starts with `word` followed by a space or the end.
bool startsWith(const char* line, const char* word, const char*& rest) {
  const size_t n = strlen(word);
  if (strncmp(line, word, n) != 0) return false;
  if (line[n] != '\0' && line[n] != ' ') return false;
  rest = line + n;
  return true;
}

}  // namespace

uint32_t rpmToHz(uint32_t rpm, uint32_t pulses_per_rev) {
  const uint64_t num = static_cast<uint64_t>(rpm) * pulses_per_rev;
  return static_cast<uint32_t>((num + 30) / 60);
}

uint32_t halfPeriodUs(uint32_t rpm, uint32_t pulses_per_rev) {
  const uint64_t pulses_per_min = static_cast<uint64_t>(rpm) * pulses_per_rev;
  if (pulses_per_min == 0) return 0;
  return static_cast<uint32_t>((30000000ull + pulses_per_min / 2) / pulses_per_min);
}

uint32_t sweepDurationMs(const SweepProfile& p) { return p.up_ms + p.hold_ms + p.down_ms; }

bool sweepRpm(const SweepProfile& p, uint32_t t_ms, uint32_t& rpm) {
  rpm = 0;
  if (t_ms >= sweepDurationMs(p)) return false;
  const int64_t lo = p.start_rpm;
  const int64_t hi = p.peak_rpm;
  if (t_ms < p.up_ms) {
    rpm = static_cast<uint32_t>(lo + (hi - lo) * t_ms / p.up_ms);
  } else if (t_ms < p.up_ms + p.hold_ms) {
    rpm = p.peak_rpm;
  } else {
    const int64_t d = t_ms - p.up_ms - p.hold_ms;
    rpm = static_cast<uint32_t>(hi - (hi - lo) * d / p.down_ms);
  }
  return true;
}

Command parseCommand(const char* line) {
  Command c;
  while (*line == ' ') ++line;
  if (*line == '\0') return c;
  const char* rest = nullptr;
  if (startsWith(line, "rpm", rest)) {
    uint32_t v = 0;
    if (parseUint(rest, v) && v <= kMaxRpm) {
      c.kind = CommandKind::kRpm;
      c.value = v;
    } else {
      c.kind = CommandKind::kBad;
    }
  } else if (startsWith(line, "pulses", rest)) {
    uint32_t v = 0;
    if (parseUint(rest, v) && v >= 1 && v <= kMaxPulsesPerRev) {
      c.kind = CommandKind::kPulses;
      c.value = v;
    } else {
      c.kind = CommandKind::kBad;
    }
  } else if (startsWith(line, "sweep", rest)) {
    c.kind = CommandKind::kSweep;
  } else if (startsWith(line, "stop", rest)) {
    c.kind = CommandKind::kStop;
  } else if (startsWith(line, "status", rest)) {
    c.kind = CommandKind::kStatus;
  } else if (startsWith(line, "help", rest) || strcmp(line, "?") == 0) {
    c.kind = CommandKind::kHelp;
  } else {
    c.kind = CommandKind::kBad;
  }
  return c;
}

}  // namespace rpmgen
