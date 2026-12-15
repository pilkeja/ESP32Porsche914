// ota_image.h - Which firmware an update file holds, and whether a node may
// install it (docs/wifi_service.md "Firmware updates", build step 2).
//
// Every node firmware that may be installed over the air carries one 64-byte
// image record in its flash data: a 16-byte marker, the node name, the chip
// and a build number (the build time in Unix seconds, so a newer build always
// has a higher number). While an update file arrives, ImageScanner finds that
// record in the stream; checkImage() then decides. The record sits inside
// the signed part of the file, so it can be trusted once the signature has
// been checked.
//
// The marker is kept here only XOR-scrambled, so the scanner's own copy of it
// is never mistaken for an image record.
//
// No Arduino or ESP-IDF headers: built and unit tested on the native
// platform.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace ota {

constexpr size_t kRecordLen = 64;
constexpr size_t kMarkerLen = 16;
constexpr size_t kNameLen = 24;  // node name field, NUL-padded
constexpr size_t kChipLen = 12;  // chip field, NUL-padded
constexpr uint8_t kFormat = 1;
// Byte offsets inside a record.
constexpr size_t kOffName = kMarkerLen;            // 16
constexpr size_t kOffChip = kOffName + kNameLen;   // 40
constexpr size_t kOffBuild = kOffChip + kChipLen;  // 52, u32 little-endian
constexpr size_t kOffFormat = kOffBuild + 4;       // 56
// 57..63 reserved, 0.

// The marker "P914-IMAGE-REC.\x01" XOR 0x5A. 'P' occurs only once in it, so
// a simple streaming match never misses an occurrence.
constexpr uint8_t kMarkerXor = 0x5A;
constexpr uint8_t kMarkerScrambled[kMarkerLen] = {
    'P' ^ 0x5A, '9' ^ 0x5A, '1' ^ 0x5A, '4' ^ 0x5A, '-' ^ 0x5A, 'I' ^ 0x5A, 'M' ^ 0x5A, 'A' ^ 0x5A,
    'G' ^ 0x5A, 'E' ^ 0x5A, '-' ^ 0x5A, 'R' ^ 0x5A, 'E' ^ 0x5A, 'C' ^ 0x5A, '.' ^ 0x5A, 0x01 ^ 0x5A};

struct Record {
  uint8_t bytes[kRecordLen];
};

// Build a record at compile time, e.g.
//   constexpr ota::Record kImage = ota::makeRecord("p914-node-a", "esp32s3", stamp);
// Names longer than their field are cut.
constexpr Record makeRecord(const char* name, const char* chip, uint32_t build) {
  Record r{};
  for (size_t i = 0; i < kMarkerLen; ++i) r.bytes[i] = static_cast<uint8_t>(kMarkerScrambled[i] ^ kMarkerXor);
  for (size_t i = 0; i + 1 < kNameLen && name[i] != '\0'; ++i) r.bytes[kOffName + i] = static_cast<uint8_t>(name[i]);
  for (size_t i = 0; i + 1 < kChipLen && chip[i] != '\0'; ++i) r.bytes[kOffChip + i] = static_cast<uint8_t>(chip[i]);
  r.bytes[kOffBuild] = static_cast<uint8_t>(build);
  r.bytes[kOffBuild + 1] = static_cast<uint8_t>(build >> 8);
  r.bytes[kOffBuild + 2] = static_cast<uint8_t>(build >> 16);
  r.bytes[kOffBuild + 3] = static_cast<uint8_t>(build >> 24);
  r.bytes[kOffFormat] = kFormat;
  return r;
}

// A record read back into fields.
struct ImageInfo {
  char name[kNameLen + 1] = {};
  char chip[kChipLen + 1] = {};
  uint32_t build = 0;
  uint8_t format = 0;
};

// False if `bytes` is not a record (wrong marker, unterminated names, unknown
// format).
bool parseRecord(const uint8_t* bytes, ImageInfo& out);

// Finds the image record in a firmware file fed piece by piece. Only the
// first `limit` bytes are searched (the firmware; the signature that follows
// is not).
class ImageScanner {
 public:
  explicit ImageScanner(size_t limit = SIZE_MAX) : limit_(limit) {}
  void feed(const uint8_t* data, size_t len);
  size_t found() const { return found_; }       // complete records seen
  bool partial() const { return have_ > 0; }    // a record cut off at the end
  const uint8_t* record() const { return first_; }  // valid when found() >= 1

 private:
  size_t limit_;
  size_t seen_ = 0;
  size_t have_ = 0;  // bytes of the record being collected
  uint8_t current_[kRecordLen] = {};
  uint8_t first_[kRecordLen] = {};
  size_t found_ = 0;
};

enum class Verdict : uint8_t {
  kOk = 0,
  kNoRecord,    // not a P914 node firmware (or one without an image record)
  kSeveral,     // more than one record: refuse rather than guess
  kBadRecord,   // record damaged or of an unknown format
  kWrongNode,   // built for another node
  kWrongChip,
  kNotNewer,    // same or older build, and downgrade not allowed
};

// Decide whether this node may install the file the scanner has seen.
// `running` is this firmware's own record. `allow_downgrade` (set over USB)
// accepts any build number, including the same one.
Verdict checkImage(const ImageScanner& scan, const ImageInfo& running, bool allow_downgrade,
                   ImageInfo& candidate);

const char* verdictName(Verdict v);

// "2026-12-15 14:02 UTC" from a build number (Unix seconds). `cap` >= 21.
bool formatBuild(uint32_t build, char* out, size_t cap);

}  // namespace ota
