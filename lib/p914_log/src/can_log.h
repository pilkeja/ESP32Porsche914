// can_log.h - Pure logic for Node A's SD card CAN logger (src/node_a/logger.*).
//
// Formats frames as candump log lines, names and finds log files, and makes
// the small decisions the logger task needs (when to write, flush, rotate,
// free space or retry the card). The logger task does the card I/O.
//
// Log line (Linux can-utils candump -L format, with its direction suffix):
//   (0000000012.345678) can0 100#B80B640190011203 T
// = seconds since boot (10 digits, as candump writes them) and microseconds,
// interface, hex ID, '#', data bytes in hex (or R and the DLC for a remote
// frame), then T for a frame Node A sent or R for one it received. Readable by candump/canplayer, python-can
// (can.LogReader on a .log file), cantools and SavvyCAN.
//
// Pure C++17: no Arduino or ESP-IDF headers, so it is unit tested on native.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <p914_can.h>

namespace canlog {

enum class Direction : uint8_t {
  kRx = 0,  // received from the bus (or echoed back in loopback)
  kTx = 1,  // sent by Node A
};

// Longest line formatLine() writes, including the newline but not the
// terminating NUL: "(4294967295.999999) can0 1FFFFFFF#0011223344556677 T\n".
constexpr size_t kMaxLineLen = 53;

// Interface name written in every line.
constexpr const char* kInterface = "can0";

// Format one frame as a candump log line ending in '\n'. `t_us` is the time
// since boot in microseconds. Returns the number of characters written (and
// NUL-terminates), or 0 if `cap` is smaller than kMaxLineLen + 1 or `t_us` is
// negative. Classic CAN only: DLC is clamped to 8.
size_t formatLine(char* out, size_t cap, int64_t t_us, const p914::CanFrame& frame,
                  Direction dir);

// ---------------------------------------------------------------------------
// Log files: one per boot, "LOGnnnnn.LOG" (8.3 name, works on any FAT card),
// numbered 1-99999, in the directory kLogDir. A rotation inside one boot
// takes the next number. Each log has a short "LOGnnnnn.TXT" next to it that
// says which boot it is and what the timestamps mean (the .LOG itself stays
// pure candump format, so tools read it without changes).
// ---------------------------------------------------------------------------
constexpr const char* kLogDir = "/P914";
constexpr uint32_t kMaxLogNumber = 99999;
constexpr size_t kNameLen = 12;  // "LOG00042.LOG"

// "LOGnnnnn.LOG" or ".TXT" for `number` (1..kMaxLogNumber). Returns false if
// `cap` is under kNameLen + 1 or the number is out of range.
bool formatLogName(uint32_t number, bool info_file, char* out, size_t cap);

// Number of a log file name ("LOG00042.LOG", any letter case, a leading path
// is ignored). False for anything else, including the .TXT files.
bool parseLogName(const char* name, uint32_t& number);

// What a directory scan found.
struct DirScan {
  uint32_t count = 0;    // log files
  uint32_t lowest = 0;   // oldest log number (0 = none)
  uint32_t highest = 0;  // newest log number (0 = none)
  void add(const char* name);
};

// Number for the next log: highest + 1, back to 1 after kMaxLogNumber.
uint32_t nextLogNumber(uint32_t highest);

// ---------------------------------------------------------------------------
// Decisions
// ---------------------------------------------------------------------------
// Write the buffer to the card once it holds a full chunk, or when anything
// has waited `max_wait_us` since the last write.
bool writeDue(size_t buffered, size_t chunk, int64_t now_us, int64_t last_write_us,
              int64_t max_wait_us);

// Start a new file before this write would take the current one past
// `max_bytes` (an empty file is never rotated).
bool rotateDue(uint64_t file_bytes, size_t next_write, uint64_t max_bytes);

enum class SpaceAction : uint8_t {
  kOk,            // enough free space
  kDeleteOldest,  // below the reserve, and an old log can go
  kFull,          // below the reserve and nothing left to delete: stop logging
};

// `deletable` = log files on the card other than the one being written.
SpaceAction spaceAction(uint64_t free_bytes, uint64_t reserve_bytes, uint32_t deletable);

// Card-size limits: the free-space reserve is at most `max_reserve` and at
// most an eighth of the card; a log file rotates at most at `max_file` and
// at most a quarter of the card, so a small card (Wokwi's 8 MB) keeps
// rotating and deleting old logs instead of filling up with one file.
uint64_t reserveBytes(uint64_t card_bytes, uint64_t max_reserve);
uint64_t maxFileBytes(uint64_t card_bytes, uint64_t max_file);

// Wait before card retry number `attempt` (1 = first retry): min, doubling,
// capped at max.
uint32_t retryDelayMs(uint32_t attempt, uint32_t min_ms, uint32_t max_ms);

}  // namespace canlog
