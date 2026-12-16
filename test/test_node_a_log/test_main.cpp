// Native unit tests for lib/p914_log: candump line format, log file names,
// directory scan and the logger's write / rotate / free-space / retry
// decisions. No hardware calls.
//
// Run with: pio test -e native
#include <string.h>
#include <unity.h>

#include <can_log.h>

using canlog::Direction;

namespace {

p914::CanFrame frame(uint32_t id, uint8_t dlc, bool extended = false) {
  p914::CanFrame f;
  f.id = id;
  f.dlc = dlc;
  f.extended = extended;
  for (uint8_t i = 0; i < 8; ++i) f.data[i] = static_cast<uint8_t>(0x11 * i);
  return f;
}

}  // namespace

void setUp() {}
void tearDown() {}

// ---------------------------------------------------------------------------
// candump log lines
// ---------------------------------------------------------------------------
void test_line_standard_tx() {
  char buf[64];
  const size_t n = canlog::formatLine(buf, sizeof(buf), 12345678, frame(0x100, 8), Direction::kTx);
  TEST_ASSERT_EQUAL_STRING("(0000000012.345678) can0 100#0011223344556677 T\n", buf);
  TEST_ASSERT_EQUAL(strlen(buf), n);
}

void test_line_rx_short_dlc_and_zero_time() {
  char buf[64];
  canlog::formatLine(buf, sizeof(buf), 0, frame(0x701, 3), Direction::kRx);
  TEST_ASSERT_EQUAL_STRING("(0000000000.000000) can0 701#001122 R\n", buf);
  canlog::formatLine(buf, sizeof(buf), 1000000, frame(0x050, 0), Direction::kRx);
  TEST_ASSERT_EQUAL_STRING("(0000000001.000000) can0 050# R\n", buf);
}

void test_line_extended_and_longest() {
  char buf[64];
  const size_t n = canlog::formatLine(buf, sizeof(buf), 4294967295999999LL,
                                      frame(0x1FFFFFFF, 8, true), Direction::kTx);
  TEST_ASSERT_EQUAL_STRING("(4294967295.999999) can0 1FFFFFFF#0011223344556677 T\n", buf);
  TEST_ASSERT_EQUAL(canlog::kMaxLineLen, n);
}

void test_line_masks_id_and_clamps_dlc() {
  char buf[64];
  canlog::formatLine(buf, sizeof(buf), 0, frame(0xF123, 12), Direction::kTx);
  TEST_ASSERT_EQUAL_STRING("(0000000000.000000) can0 123#0011223344556677 T\n", buf);
}

void test_line_remote_frame() {
  char buf[64];
  p914::CanFrame f = frame(0x600, 2);
  f.rtr = true;
  canlog::formatLine(buf, sizeof(buf), 0, f, Direction::kRx);
  TEST_ASSERT_EQUAL_STRING("(0000000000.000000) can0 600#R2 R\n", buf);
}

void test_line_rejects_small_buffer_and_negative_time() {
  char buf[64];
  TEST_ASSERT_EQUAL(0, canlog::formatLine(buf, canlog::kMaxLineLen, 0, frame(1, 1), Direction::kTx));
  TEST_ASSERT_EQUAL(0, canlog::formatLine(buf, sizeof(buf), -1, frame(1, 1), Direction::kTx));
  TEST_ASSERT_EQUAL(0, canlog::formatLine(nullptr, 64, 0, frame(1, 1), Direction::kTx));
}

// ---------------------------------------------------------------------------
// File names and directory scan
// ---------------------------------------------------------------------------
void test_log_names() {
  char buf[16];
  TEST_ASSERT_TRUE(canlog::formatLogName(42, false, buf, sizeof(buf)));
  TEST_ASSERT_EQUAL_STRING("LOG00042.LOG", buf);
  TEST_ASSERT_TRUE(canlog::formatLogName(99999, true, buf, sizeof(buf)));
  TEST_ASSERT_EQUAL_STRING("LOG99999.TXT", buf);
  TEST_ASSERT_FALSE(canlog::formatLogName(0, false, buf, sizeof(buf)));
  TEST_ASSERT_FALSE(canlog::formatLogName(100000, false, buf, sizeof(buf)));
  TEST_ASSERT_FALSE(canlog::formatLogName(1, false, buf, canlog::kNameLen));
}

void test_parse_log_names() {
  uint32_t n = 0;
  TEST_ASSERT_TRUE(canlog::parseLogName("LOG00042.LOG", n));
  TEST_ASSERT_EQUAL_UINT32(42, n);
  TEST_ASSERT_TRUE(canlog::parseLogName("/sd/P914/log00007.log", n));
  TEST_ASSERT_EQUAL_UINT32(7, n);
  TEST_ASSERT_FALSE(canlog::parseLogName("LOG00042.TXT", n));
  TEST_ASSERT_FALSE(canlog::parseLogName("LOG00000.LOG", n));
  TEST_ASSERT_FALSE(canlog::parseLogName("LOG0042.LOG", n));
  TEST_ASSERT_FALSE(canlog::parseLogName("LOGabcde.LOG", n));
  TEST_ASSERT_FALSE(canlog::parseLogName("README.TXT", n));
  TEST_ASSERT_FALSE(canlog::parseLogName(nullptr, n));
}

void test_dir_scan() {
  canlog::DirScan s;
  TEST_ASSERT_EQUAL_UINT32(0, s.count);
  TEST_ASSERT_EQUAL_UINT32(1, canlog::nextLogNumber(s.highest));
  const char* names[] = {"LOG00005.LOG", "LOG00005.TXT", "LOG00003.LOG", "notes.txt", "LOG00012.LOG"};
  for (const char* n : names) s.add(n);
  TEST_ASSERT_EQUAL_UINT32(3, s.count);
  TEST_ASSERT_EQUAL_UINT32(3, s.lowest);
  TEST_ASSERT_EQUAL_UINT32(12, s.highest);
  TEST_ASSERT_EQUAL_UINT32(13, canlog::nextLogNumber(s.highest));
  TEST_ASSERT_EQUAL_UINT32(1, canlog::nextLogNumber(canlog::kMaxLogNumber));
  // The logger's directory scan passes full paths.
  canlog::DirScan p;
  p.add("/P914/LOG00007.LOG");
  p.add("/P914/LOG00007.TXT");
  p.add("/P914/CHECK.TMP");
  p.add("/P914/LOG00009.LOG");
  TEST_ASSERT_EQUAL_UINT32(2, p.count);
  TEST_ASSERT_EQUAL_UINT32(7, p.lowest);
  TEST_ASSERT_EQUAL_UINT32(9, p.highest);
}

// ---------------------------------------------------------------------------
// Decisions
// ---------------------------------------------------------------------------
void test_write_due() {
  // Nothing buffered: never.
  TEST_ASSERT_FALSE(canlog::writeDue(0, 4096, 10000000, 0, 1000000));
  // A full chunk: at once.
  TEST_ASSERT_TRUE(canlog::writeDue(4096, 4096, 1, 0, 1000000));
  // Less than a chunk: only after the wait.
  TEST_ASSERT_FALSE(canlog::writeDue(100, 4096, 999999, 0, 1000000));
  TEST_ASSERT_TRUE(canlog::writeDue(100, 4096, 1000000, 0, 1000000));
}

void test_rotate_due() {
  TEST_ASSERT_FALSE(canlog::rotateDue(0, 5000, 4096));  // empty file never rotates
  TEST_ASSERT_FALSE(canlog::rotateDue(1000, 3096, 4096));
  TEST_ASSERT_TRUE(canlog::rotateDue(1000, 3097, 4096));
}

void test_space_action() {
  using canlog::SpaceAction;
  TEST_ASSERT_EQUAL(SpaceAction::kOk, canlog::spaceAction(10, 10, 0));
  TEST_ASSERT_EQUAL(SpaceAction::kDeleteOldest, canlog::spaceAction(9, 10, 1));
  TEST_ASSERT_EQUAL(SpaceAction::kFull, canlog::spaceAction(9, 10, 0));
}

void test_card_size_limits() {
  constexpr uint64_t kMiB = 1024u * 1024u;
  // Wokwi's 8 MB card: 1 MiB reserve, files rotate at 2 MiB.
  TEST_ASSERT_EQUAL_UINT64(1 * kMiB, canlog::reserveBytes(8 * kMiB, 4 * kMiB));
  TEST_ASSERT_EQUAL_UINT64(2 * kMiB, canlog::maxFileBytes(8 * kMiB, 64 * kMiB));
  // A real 32 GB card: the configured limits.
  TEST_ASSERT_EQUAL_UINT64(4 * kMiB, canlog::reserveBytes(32768 * kMiB, 4 * kMiB));
  TEST_ASSERT_EQUAL_UINT64(64 * kMiB, canlog::maxFileBytes(32768 * kMiB, 64 * kMiB));
}

void test_retry_delay() {
  TEST_ASSERT_EQUAL_UINT32(1000, canlog::retryDelayMs(0, 1000, 30000));
  TEST_ASSERT_EQUAL_UINT32(1000, canlog::retryDelayMs(1, 1000, 30000));
  TEST_ASSERT_EQUAL_UINT32(2000, canlog::retryDelayMs(2, 1000, 30000));
  TEST_ASSERT_EQUAL_UINT32(16000, canlog::retryDelayMs(5, 1000, 30000));
  TEST_ASSERT_EQUAL_UINT32(30000, canlog::retryDelayMs(6, 1000, 30000));
  TEST_ASSERT_EQUAL_UINT32(30000, canlog::retryDelayMs(1000, 1000, 30000));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_line_standard_tx);
  RUN_TEST(test_line_rx_short_dlc_and_zero_time);
  RUN_TEST(test_line_extended_and_longest);
  RUN_TEST(test_line_masks_id_and_clamps_dlc);
  RUN_TEST(test_line_remote_frame);
  RUN_TEST(test_line_rejects_small_buffer_and_negative_time);
  RUN_TEST(test_log_names);
  RUN_TEST(test_parse_log_names);
  RUN_TEST(test_dir_scan);
  RUN_TEST(test_write_due);
  RUN_TEST(test_rotate_due);
  RUN_TEST(test_space_action);
  RUN_TEST(test_card_size_limits);
  RUN_TEST(test_retry_delay);
  return UNITY_END();
}
