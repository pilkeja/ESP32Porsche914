// logger.h - SD card black box: every CAN frame Node A sends or receives,
// with a timestamp, as candump text on a microSD card (SPI3, pins::kSd*).
//
// Producers (the sensor task for sent frames, can_rx for received ones) call
// push(), which never waits: when the queue is full the frame is dropped and
// counted. The low-priority logger task drains the queue into a buffer,
// writes it to the card in chunks and commits it (fsync) every second, so a
// power cut loses at most about a second. One file per boot
// (/P914/LOGnnnnn.LOG, plus a short LOGnnnnn.TXT saying which boot it is);
// a new file after 64 MB. Line format and file rules: lib/p914_log.
//
// No card, a full card (after deleting the oldest logs) or a card error never
// stops the node: the logger reports it (state() and the 0x1F0 node health
// record), stops taking frames, and retries the card with a growing delay.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <can_log.h>
#include <p914_can.h>

namespace logger {

// Why the logger is in its current state (console only; CAN carries
// p914::LoggerState).
enum class Detail : uint8_t {
  kStarting,    // before the first mount attempt
  kNoCard,      // no card answered (state not fitted)
  kBadFormat,   // a card answers and reads, but holds no FAT volume we can mount
  kLogging,     // writing
  kCardFull,    // below the free-space reserve with no old log left to delete
  kWriteError,  // a write failed (card pulled, worn out, bad contact)
  kFileError,   // could not create the log directory or file
  kNoMemory,    // the queue or buffer could not be allocated at boot (never retried)
  kBusError,    // the SD SPI bus did not start at boot (never retried)
  kKeyOff,      // key off: file closed, card still mounted (state off)
};

struct Stats {
  p914::LoggerState state;
  Detail detail;
  uint32_t file_number;     // current or last log file, 0 = none yet
  uint32_t frames_logged;   // frames formatted into the log since boot
  uint32_t frames_dropped;  // frames lost: queue full, or pending when a write failed
  uint32_t bytes_written;   // to the card since boot
  uint32_t write_errors;
  uint32_t files_deleted;   // oldest logs removed to free space
  uint32_t free_kib;        // free space on the card at the last check
  uint32_t mounts;          // mount attempts
};

// Allocate the queue and buffer (once) and start the SD bus. `boot_count`
// and `reset_reason` go into each log's info file. Call from setup().
bool begin(uint32_t boot_count, uint8_t reset_reason, const char* reset_name);

// FreeRTOS task body (priority cfg::kLogTaskPrio).
void task(void*);

// Queue a frame for the log. Never blocks. Returns false if the logger is
// not logging right now or its queue is full (counted in frames_dropped).
bool push(const p914::CanFrame& frame, canlog::Direction dir, int64_t t_us);

// What the log's info note says about the air at the start of the log. The
// logger task asks for it (the first time it is valid after a file opens, the
// note is rewritten with it). Set once in setup(); the function runs in the
// logger task, so it must be quick and never block.
struct AirNote {
  bool valid = false;
  float press_hpa = 0.0f;
  float temp_c = 0.0f;
  bool has_humidity = false;
  float humidity_pct = 0.0f;
};
using AirNoteSource = AirNote (*)();
void setAirNoteSource(AirNoteSource source);

p914::LoggerState state();
Stats stats();

// Key-off (src/node_a/power_hold.*): false makes the logger task write what is
// queued, commit and close the file, and stop taking frames; the card stays
// mounted for the garage page. true opens a new log file. Any task.
void setRecording(bool on);
// No log file is open (closed at key-off, or no card / card error). The
// power task waits for this before letting the supply switch off.
bool fileClosed();

// --- Card access for the garage Wi-Fi log download (docs/wifi_service.md) ---
// Called from the garage Wi-Fi task. Each call takes the SD bus lock for at
// most `cfg::kGarageCardLockMs`, so the logger keeps writing in between; the
// files stay owned by this module. The SD library allocates when a file or
// directory is opened, so these run only during a garage session (CLAUDE.md
// heap exception), never per frame.
enum class CardAccess : uint8_t {
  kOk,
  kNoCard,    // not mounted (no card, card error, card full)
  kBusy,      // the SD bus stayed busy
  kNotFound,  // no such log
  kRefused,   // the current log cannot be deleted
  kError,     // the card failed during the call
};

struct LogFileInfo {
  uint32_t number;  // LOGnnnnn
  uint32_t bytes;   // size as of the last commit
  bool has_info;    // LOGnnnnn.TXT exists
  bool current;     // being written now
};

// The newest `cap` logs, newest first. `total` = logs on the card.
CardAccess listLogs(LogFileInfo* out, size_t cap, size_t& count, size_t& total);

// One reader at a time: open a log (or its .TXT), read it in pieces, close.
// The current log reads up to its last commit (at most about 1 s old). A card
// failure or remount closes the reader; the next read then returns kError.
CardAccess openReader(uint32_t number, bool info_file, uint32_t& bytes);
CardAccess readNext(uint8_t* buf, size_t cap, size_t& got);
void closeReader();

// Delete a closed log and its .TXT. The current log is refused.
CardAccess deleteLog(uint32_t number);

const char* accessName(CardAccess a);
const char* stateName(p914::LoggerState s);
const char* detailName(Detail d);

}  // namespace logger
