#include "ota_image.h"

#include <stdio.h>
#include <string.h>

namespace ota {

namespace {

uint8_t markerByte(size_t i) { return static_cast<uint8_t>(kMarkerScrambled[i] ^ kMarkerXor); }

// Copy a NUL-padded field; false if it is empty, has no NUL inside the field,
// or has bytes after the first NUL (padding must be zero).
bool copyField(const uint8_t* src, size_t len, char* out) {
  size_t n = 0;
  while (n < len && src[n] != 0) {
    if (src[n] < 0x20 || src[n] > 0x7E) return false;
    out[n] = static_cast<char>(src[n]);
    ++n;
  }
  if (n == 0 || n == len) return false;
  for (size_t i = n; i < len; ++i) {
    if (src[i] != 0) return false;
  }
  out[n] = '\0';
  return true;
}

// Days since 1970-01-01 to a civil date (H. Hinnant's algorithm).
void civilFromDays(int64_t z, int& y, unsigned& m, unsigned& d) {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = static_cast<unsigned>(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int64_t yy = static_cast<int64_t>(yoe) + era * 400;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  d = doy - (153 * mp + 2) / 5 + 1;
  m = mp < 10 ? mp + 3 : mp - 9;
  y = static_cast<int>(yy + (m <= 2 ? 1 : 0));
}

}  // namespace

bool parseRecord(const uint8_t* bytes, ImageInfo& out) {
  if (bytes == nullptr) return false;
  for (size_t i = 0; i < kMarkerLen; ++i) {
    if (bytes[i] != markerByte(i)) return false;
  }
  ImageInfo info;
  if (!copyField(bytes + kOffName, kNameLen, info.name)) return false;
  if (!copyField(bytes + kOffChip, kChipLen, info.chip)) return false;
  info.build = static_cast<uint32_t>(bytes[kOffBuild]) |
               (static_cast<uint32_t>(bytes[kOffBuild + 1]) << 8) |
               (static_cast<uint32_t>(bytes[kOffBuild + 2]) << 16) |
               (static_cast<uint32_t>(bytes[kOffBuild + 3]) << 24);
  info.format = bytes[kOffFormat];
  if (info.format != kFormat) return false;
  for (size_t i = kOffFormat + 1; i < kRecordLen; ++i) {
    if (bytes[i] != 0) return false;
  }
  out = info;
  return true;
}

void ImageScanner::feed(const uint8_t* data, size_t len) {
  for (size_t i = 0; i < len && seen_ < limit_; ++i, ++seen_) {
    const uint8_t b = data[i];
    if (have_ >= kMarkerLen) {
      // Inside a record after its marker: collect the rest.
      current_[have_++] = b;
      if (have_ == kRecordLen) {
        if (found_ == 0) memcpy(first_, current_, kRecordLen);
        ++found_;
        have_ = 0;
      }
      continue;
    }
    if (b == markerByte(have_)) {
      current_[have_++] = b;
    } else {
      // The marker's first byte occurs nowhere else in it, so a mismatch can
      // only restart a match at this byte.
      have_ = 0;
      if (b == markerByte(0)) current_[have_++] = b;
    }
  }
}

Verdict checkImage(const ImageScanner& scan, const ImageInfo& running, bool allow_downgrade,
                   ImageInfo& candidate) {
  candidate = ImageInfo();
  if (scan.found() == 0) return Verdict::kNoRecord;
  if (scan.found() > 1) return Verdict::kSeveral;
  if (!parseRecord(scan.record(), candidate)) return Verdict::kBadRecord;
  if (strcmp(candidate.name, running.name) != 0) return Verdict::kWrongNode;
  if (strcmp(candidate.chip, running.chip) != 0) return Verdict::kWrongChip;
  if (!allow_downgrade && candidate.build <= running.build) return Verdict::kNotNewer;
  return Verdict::kOk;
}

const char* verdictName(Verdict v) {
  switch (v) {
    case Verdict::kOk: return "ok";
    case Verdict::kNoRecord: return "that is not a board update file";
    case Verdict::kSeveral: return "the file is damaged (more than one image record)";
    case Verdict::kBadRecord: return "the file is damaged (bad image record)";
    case Verdict::kWrongNode: return "the file is for a different board";
    case Verdict::kWrongChip: return "the file is for a different chip";
    case Verdict::kNotNewer: return "the board already runs this build or a newer one. Build again, then choose the new file";
  }
  return "?";
}

bool formatBuild(uint32_t build, char* out, size_t cap) {
  if (out == nullptr || cap < 21) return false;
  const int64_t days = static_cast<int64_t>(build / 86400u);
  const uint32_t secs = build % 86400u;
  int y = 0;
  unsigned m = 0;
  unsigned d = 0;
  civilFromDays(days, y, m, d);
  snprintf(out, cap, "%04d-%02u-%02u %02lu:%02lu UTC", y, m, d,
           static_cast<unsigned long>(secs / 3600u), static_cast<unsigned long>((secs / 60u) % 60u));
  return true;
}

}  // namespace ota
