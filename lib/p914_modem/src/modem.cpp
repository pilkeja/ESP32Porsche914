#include "modem.h"

#include <stdio.h>
#include <string.h>

namespace modem {

namespace {

bool digit(char c) { return c >= '0' && c <= '9'; }

// The text after `prefix`, or nullptr.
const char* after(const char* line, const char* prefix) {
  const size_t n = strlen(prefix);
  return strncmp(line, prefix, n) == 0 ? line + n : nullptr;
}

bool readUint(const char*& p, uint32_t& out) {
  if (!digit(*p)) return false;
  out = 0;
  for (int i = 0; digit(*p) && i < 9; ++p, ++i) out = out * 10 + static_cast<uint32_t>(*p - '0');
  return true;
}

// Degrees as text ("-1.654321") to millionths, without floating point (no
// heap use in printf or strtod).
bool readMicroDegrees(const char*& p, int32_t limit_deg, int32_t& out) {
  const bool neg = *p == '-';
  if (neg || *p == '+') ++p;
  uint32_t whole = 0;
  if (!readUint(p, whole) || whole > static_cast<uint32_t>(limit_deg)) return false;
  uint32_t frac = 0;
  uint32_t scale = 100000;
  if (*p == '.') {
    for (++p; digit(*p); ++p, scale /= 10) frac += static_cast<uint32_t>(*p - '0') * scale;
  }
  const int32_t v = static_cast<int32_t>(whole * 1000000u + frac);
  if (v > limit_deg * 1000000) return false;
  out = neg ? -v : v;
  return true;
}

// "54.37" -> 543 (tenths). An empty field gives 0.
uint32_t readTenths(const char* p) {
  uint32_t whole = 0;
  if (!readUint(p, whole)) return 0;
  uint32_t tenths = whole * 10;
  if (*p == '.' && digit(p[1])) tenths += static_cast<uint32_t>(p[1] - '0');
  return tenths;
}

bool nextField(const char*& p) {
  while (*p != '\0' && *p != ',') ++p;
  if (*p != ',') return false;
  ++p;
  return true;
}

}  // namespace

int parseCsq(const char* line) {
  const char* p = after(line, "+CSQ: ");
  uint32_t v = 0;
  if (p == nullptr || !readUint(p, v) || v > 31) return -1;
  return static_cast<int>(v);
}

bool parseCeregRegistered(const char* line) {
  const char* p = after(line, "+CEREG: ");
  if (p == nullptr || !nextField(p)) return false;
  uint32_t stat = 0;
  return readUint(p, stat) && (stat == 1 || stat == 5);
}

bool parseSimReady(const char* line) { return strcmp(line, "+CPIN: READY") == 0; }

int parseCmglIndex(const char* line) {
  const char* p = after(line, "+CMGL: ");
  uint32_t v = 0;
  if (p == nullptr || !readUint(p, v) || *p != ',' || v > 999) return -1;
  return static_cast<int>(v);
}

bool parseCmgrSender(const char* line, char* out, size_t cap) {
  const char* p = after(line, "+CMGR: \"");
  if (p == nullptr) return false;
  p = strchr(p, '"');  // end of the status field
  if (p == nullptr || p[1] != ',' || p[2] != '"') return false;
  p += 3;
  const char* end = strchr(p, '"');
  if (end == nullptr || static_cast<size_t>(end - p) >= cap) return false;
  memcpy(out, p, static_cast<size_t>(end - p));
  out[end - p] = '\0';
  return true;
}

bool parseCgnsinf(const char* line, Position& out) {
  const char* p = after(line, "+CGNSINF: ");
  if (p == nullptr) return false;
  uint32_t run = 0;
  uint32_t fix = 0;
  if (!readUint(p, run) || !nextField(p) || !readUint(p, fix) || fix != 1 || !nextField(p)) {
    return false;
  }
  for (int i = 0; i < 12; ++i) {
    if (!digit(p[i])) return false;
  }
  Position pos;
  snprintf(pos.utc, sizeof(pos.utc), "%.4s-%.2s-%.2s %.2s:%.2s", p, p + 4, p + 6, p + 8, p + 10);
  if (!nextField(p) || !readMicroDegrees(p, 90, pos.lat_udeg) || !nextField(p) ||
      !readMicroDegrees(p, 180, pos.lon_udeg)) {
    return false;
  }
  if (pos.lat_udeg == 0 && pos.lon_udeg == 0) return false;
  if (nextField(p) && nextField(p)) {  // over the altitude
    const uint32_t speed = readTenths(p);
    if (speed <= 9999) pos.speed_kmh_x10 = static_cast<uint16_t>(speed);
    if (nextField(p)) pos.heading_deg = static_cast<uint16_t>(readTenths(p) / 10 % 360);
  }
  pos.valid = true;
  out = pos;
  return true;
}

void formatMapLink(const Position& p, char* out, size_t cap) {
  const uint32_t lat = static_cast<uint32_t>(p.lat_udeg < 0 ? -p.lat_udeg : p.lat_udeg);
  const uint32_t lon = static_cast<uint32_t>(p.lon_udeg < 0 ? -p.lon_udeg : p.lon_udeg);
  snprintf(out, cap, "https://maps.google.com/?q=%s%lu.%06lu,%s%lu.%06lu",
           p.lat_udeg < 0 ? "-" : "", static_cast<unsigned long>(lat / 1000000u),
           static_cast<unsigned long>(lat % 1000000u), p.lon_udeg < 0 ? "-" : "",
           static_cast<unsigned long>(lon / 1000000u),
           static_cast<unsigned long>(lon % 1000000u));
}

void formatReport(const Position& p, ReportKind kind, char* out, size_t cap) {
  const char* what = kind == ReportKind::kLast ? "P914 last position before switching off"
                                               : "P914 position";
  if (!p.valid) {
    snprintf(out, cap, "%s: none yet.", what);
    return;
  }
  char link[80];
  formatMapLink(p, link, sizeof(link));
  if (kind == ReportKind::kMoving) {
    snprintf(out, cap, "%s: %s %u km/h, heading %u (%s UTC)", what, link,
             static_cast<unsigned>((p.speed_kmh_x10 + 5) / 10),
             static_cast<unsigned>(p.heading_deg), p.utc);
  } else {
    snprintf(out, cap, "%s: %s stopped (%s UTC)", what, link, p.utc);
  }
}

bool LowBattery::update(uint32_t mv, bool key_on, uint32_t now_ms) {
  if (mv < kImplausibleMv) {
    below_ = false;
    return low_;
  }
  if (mv > kOnMv) low_ = false;
  if (key_on || mv >= kOffMv) {
    below_ = false;
    return low_;
  }
  if (!below_) {
    below_ = true;
    below_since_ms_ = now_ms;
  }
  if (static_cast<uint32_t>(now_ms - below_since_ms_) >= kHoldMs) low_ = true;
  return low_;
}

bool SendCap::ready(uint32_t now_ms) const {
  return used_ < max_ || static_cast<uint32_t>(now_ms - start_ms_) >= window_ms_;
}

bool SendCap::take(uint32_t now_ms, bool routine) {
  if (used_ == 0 || static_cast<uint32_t>(now_ms - start_ms_) >= window_ms_) {
    start_ms_ = now_ms;
    used_ = 0;
    used_routine_ = 0;
  }
  if (used_ >= max_ || (routine && used_routine_ >= max_routine_)) return false;
  if (routine) ++used_routine_;
  ++used_;
  return true;
}

}  // namespace modem
