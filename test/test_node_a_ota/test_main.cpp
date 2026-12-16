// Native tests for lib/p914_ota: image records, the streaming scanner, the
// install decision and the build-time text.
#include <string.h>

#include <ota_image.h>
#include <unity.h>

void setUp() {}
void tearDown() {}

namespace {

constexpr uint32_t kBuild = 1797343320u;  // 2026-12-15 14:02 UTC
constexpr ota::Record kNodeA = ota::makeRecord("p914-node-a", "esp32s3", kBuild);

ota::ImageInfo running() {
  ota::ImageInfo info;
  TEST_ASSERT_TRUE(ota::parseRecord(kNodeA.bytes, info));
  return info;
}

// A fake firmware: filler, then the record at `at`, then more filler.
void makeImage(uint8_t* buf, size_t len, size_t at, const ota::Record& r) {
  for (size_t i = 0; i < len; ++i) buf[i] = static_cast<uint8_t>((i * 37u + 11u) & 0x7F);
  memcpy(buf + at, r.bytes, ota::kRecordLen);
}

ota::Verdict scanAndCheck(const uint8_t* buf, size_t len, size_t piece, bool downgrade,
                          ota::ImageInfo& cand, size_t limit = SIZE_MAX) {
  ota::ImageScanner s(limit);
  for (size_t off = 0; off < len; off += piece) s.feed(buf + off, len - off < piece ? len - off : piece);
  return ota::checkImage(s, running(), downgrade, cand);
}

}  // namespace

void test_record_round_trip() {
  ota::ImageInfo info;
  TEST_ASSERT_TRUE(ota::parseRecord(kNodeA.bytes, info));
  TEST_ASSERT_EQUAL_STRING("p914-node-a", info.name);
  TEST_ASSERT_EQUAL_STRING("esp32s3", info.chip);
  TEST_ASSERT_EQUAL_UINT32(kBuild, info.build);
  TEST_ASSERT_EQUAL_UINT8(ota::kFormat, info.format);
  TEST_ASSERT_EQUAL_MEMORY("P914-IMAGE-REC.\x01", kNodeA.bytes, ota::kMarkerLen);
}

void test_bad_records() {
  ota::ImageInfo info;
  ota::Record r = kNodeA;
  r.bytes[3] ^= 1;  // marker
  TEST_ASSERT_FALSE(ota::parseRecord(r.bytes, info));
  r = kNodeA;
  r.bytes[ota::kOffFormat] = 2;  // unknown format
  TEST_ASSERT_FALSE(ota::parseRecord(r.bytes, info));
  r = kNodeA;
  r.bytes[ota::kRecordLen - 1] = 1;  // reserved byte
  TEST_ASSERT_FALSE(ota::parseRecord(r.bytes, info));
  r = kNodeA;
  memset(r.bytes + ota::kOffName, 'x', ota::kNameLen);  // no NUL in the field
  TEST_ASSERT_FALSE(ota::parseRecord(r.bytes, info));
  r = ota::makeRecord("", "esp32s3", 1);  // empty name
  TEST_ASSERT_FALSE(ota::parseRecord(r.bytes, info));
  TEST_ASSERT_FALSE(ota::parseRecord(nullptr, info));
}

void test_scanner_finds_record_in_any_piece_size() {
  static uint8_t img[20000];
  const ota::Record newer = ota::makeRecord("p914-node-a", "esp32s3", kBuild + 60);
  const size_t positions[] = {0, 1, 4093, 4096 - 16, 4096 - 64, 19000};
  const size_t pieces[] = {1, 7, 512, 4096, sizeof(img)};
  for (size_t at : positions) {
    makeImage(img, sizeof(img), at, newer);
    for (size_t piece : pieces) {
      ota::ImageInfo cand;
      TEST_ASSERT_EQUAL(ota::Verdict::kOk, scanAndCheck(img, sizeof(img), piece, false, cand));
      TEST_ASSERT_EQUAL_UINT32(kBuild + 60, cand.build);
    }
  }
}

void test_scanner_handles_false_starts() {
  static uint8_t img[4096];
  const ota::Record newer = ota::makeRecord("p914-node-a", "esp32s3", kBuild + 1);
  makeImage(img, sizeof(img), 2000, newer);
  // Partial markers just before the real one.
  memcpy(img + 1900, "P914-IMAGE-", 11);
  memcpy(img + 1980, "P914-IMAGE-REC.", 15);
  img[1995] = 'P';  // right before the record
  ota::ImageInfo cand;
  TEST_ASSERT_EQUAL(ota::Verdict::kOk, scanAndCheck(img, sizeof(img), 3, false, cand));
}

void test_no_record_and_several() {
  static uint8_t img[8192];
  for (size_t i = 0; i < sizeof(img); ++i) img[i] = static_cast<uint8_t>(i);
  ota::ImageInfo cand;
  TEST_ASSERT_EQUAL(ota::Verdict::kNoRecord, scanAndCheck(img, sizeof(img), 512, false, cand));
  const ota::Record newer = ota::makeRecord("p914-node-a", "esp32s3", kBuild + 1);
  memcpy(img + 100, newer.bytes, ota::kRecordLen);
  memcpy(img + 5000, newer.bytes, ota::kRecordLen);
  TEST_ASSERT_EQUAL(ota::Verdict::kSeveral, scanAndCheck(img, sizeof(img), 512, false, cand));
}

void test_record_in_signature_is_ignored() {
  // The scanner stops at the firmware end; a record in the signature area
  // does not count.
  static uint8_t img[4096];
  const ota::Record newer = ota::makeRecord("p914-node-a", "esp32s3", kBuild + 1);
  makeImage(img, sizeof(img), 4096 - 512 + 10, newer);
  ota::ImageInfo cand;
  TEST_ASSERT_EQUAL(ota::Verdict::kNoRecord, scanAndCheck(img, sizeof(img), 700, false, cand, 4096 - 512));
}

void test_wrong_node_chip_and_damage() {
  static uint8_t img[2048];
  ota::ImageInfo cand;
  makeImage(img, sizeof(img), 300, ota::makeRecord("p914-node-e", "esp32s3", kBuild + 1));
  TEST_ASSERT_EQUAL(ota::Verdict::kWrongNode, scanAndCheck(img, sizeof(img), 64, false, cand));
  TEST_ASSERT_EQUAL_STRING("p914-node-e", cand.name);
  makeImage(img, sizeof(img), 300, ota::makeRecord("p914-node-a", "esp32", kBuild + 1));
  TEST_ASSERT_EQUAL(ota::Verdict::kWrongChip, scanAndCheck(img, sizeof(img), 64, false, cand));
  ota::Record bad = ota::makeRecord("p914-node-a", "esp32s3", kBuild + 1);
  bad.bytes[ota::kOffFormat] = 9;
  makeImage(img, sizeof(img), 300, bad);
  TEST_ASSERT_EQUAL(ota::Verdict::kBadRecord, scanAndCheck(img, sizeof(img), 64, false, cand));
}

void test_version_rule_and_downgrade() {
  static uint8_t img[2048];
  ota::ImageInfo cand;
  makeImage(img, sizeof(img), 10, kNodeA);  // same build
  TEST_ASSERT_EQUAL(ota::Verdict::kNotNewer, scanAndCheck(img, sizeof(img), 128, false, cand));
  TEST_ASSERT_EQUAL(ota::Verdict::kOk, scanAndCheck(img, sizeof(img), 128, true, cand));
  makeImage(img, sizeof(img), 10, ota::makeRecord("p914-node-a", "esp32s3", kBuild - 3600));
  TEST_ASSERT_EQUAL(ota::Verdict::kNotNewer, scanAndCheck(img, sizeof(img), 128, false, cand));
  TEST_ASSERT_EQUAL(ota::Verdict::kOk, scanAndCheck(img, sizeof(img), 128, true, cand));
  // Downgrade never overrides the node or chip check.
  makeImage(img, sizeof(img), 10, ota::makeRecord("p914-node-b", "esp32s3", kBuild + 1));
  TEST_ASSERT_EQUAL(ota::Verdict::kWrongNode, scanAndCheck(img, sizeof(img), 128, true, cand));
}

void test_marker_not_in_scanner_constant() {
  // The scrambled copy must not itself look like a marker.
  TEST_ASSERT_TRUE(memcmp(ota::kMarkerScrambled, "P914-IMAGE-REC.", 15) != 0);
}

void test_format_build() {
  char s[32];
  TEST_ASSERT_TRUE(ota::formatBuild(kBuild, s, sizeof(s)));
  TEST_ASSERT_EQUAL_STRING("2026-12-15 14:02 UTC", s);
  TEST_ASSERT_TRUE(ota::formatBuild(0, s, sizeof(s)));
  TEST_ASSERT_EQUAL_STRING("1970-01-01 00:00 UTC", s);
  TEST_ASSERT_TRUE(ota::formatBuild(951782400u, s, sizeof(s)));  // leap day 2000
  TEST_ASSERT_EQUAL_STRING("2000-02-29 00:00 UTC", s);
  char small[20];
  TEST_ASSERT_FALSE(ota::formatBuild(kBuild, small, sizeof(small)));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_record_round_trip);
  RUN_TEST(test_bad_records);
  RUN_TEST(test_scanner_finds_record_in_any_piece_size);
  RUN_TEST(test_scanner_handles_false_starts);
  RUN_TEST(test_no_record_and_several);
  RUN_TEST(test_record_in_signature_is_ignored);
  RUN_TEST(test_wrong_node_chip_and_damage);
  RUN_TEST(test_version_rule_and_downgrade);
  RUN_TEST(test_marker_not_in_scanner_constant);
  RUN_TEST(test_format_build);
  return UNITY_END();
}
