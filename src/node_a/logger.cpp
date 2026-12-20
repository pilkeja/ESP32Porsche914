#include "logger.h"

#include <Arduino.h>
#include <FS.h>
#include <SD.h>
#include <esp_heap_caps.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <errno.h>
#include <ff.h>
#include <diskio.h>
#include <sd_diskio.h>
#include <stdio.h>
#include <string.h>

#include <atomic>

#include "config.h"
#include "settings.h"
#include "pins.h"
#include "spi_bus.h"

namespace logger {
namespace {

using p914::LoggerState;

struct Record {
  int64_t t_us;
  p914::CanFrame frame;
  canlog::Direction dir;
};

constexpr const char* kMountPoint = "/sd";
constexpr uint8_t kMaxOpenFiles = 3;  // the log, its info file while it is written, a garage download
constexpr size_t kPathMax = 32;       // "/P914/LOG00042.LOG"

// --- Set up once in begin() ------------------------------------------------
SpiBus g_bus(HSPI, "sd");  // HSPI = SPI3 on the ESP32-S3
QueueHandle_t g_queue = nullptr;
StaticQueue_t g_queue_struct;
char* g_buf = nullptr;  // cfg::kLogBufferBytes
uint32_t g_boot_count = 0;
uint8_t g_reset_reason = 0;
const char* g_reset_name = "?";

// --- The info note's fuel and air lines (logger task only) --------------------
AirNoteSource g_air_source = nullptr;  // set once in setup(), before the task runs
AirNote g_note_air;                    // air at the start of the current file, once known
int64_t g_note_air_us = 0;             // uptime of that reading
uint32_t g_note_fuel_rev = 0;          // fuel revision the note was last written with
uint32_t g_note_fuel_changes = 0;      // blend changes since this file opened
int64_t g_file_opened_us = 0;
int64_t g_next_note_retry_us = 0;

// --- Shared with other tasks (32-bit atomics only) --------------------------
std::atomic<bool> g_accepting{false};
std::atomic<uint8_t> g_state{static_cast<uint8_t>(LoggerState::kOff)};
std::atomic<uint8_t> g_detail{static_cast<uint8_t>(Detail::kStarting)};
std::atomic<uint32_t> g_file_number{0};
std::atomic<uint32_t> g_frames_logged{0};
std::atomic<uint32_t> g_frames_dropped{0};
std::atomic<uint32_t> g_bytes_written{0};
std::atomic<uint32_t> g_write_errors{0};
std::atomic<uint32_t> g_files_deleted{0};
std::atomic<uint32_t> g_free_kib{0};
std::atomic<uint32_t> g_mounts{0};
// Key-off (power_hold): false = close the file and stop recording; the card
// stays mounted so the garage page can still read it.
std::atomic<bool> g_want_recording{false};  // the power task decides (key on)
std::atomic<bool> g_file_open{false};

// --- Owned by whoever holds the SD bus lock (the logger task, or the garage
// Wi-Fi task during a download) ----------------------------------------------
File g_file;
File g_reader;  // garage download, closed on any card failure
bool g_mounted = false;
size_t g_len = 0;  // bytes waiting in g_buf
uint64_t g_file_bytes = 0;
uint32_t g_since_space_check = 0;
int64_t g_last_write_us = 0;
int64_t g_last_flush_us = 0;
int64_t g_next_mount_us = 0;
uint64_t g_reserve_bytes = cfg::kLogMinFreeBytes;  // set per card at mount
uint64_t g_max_file_bytes = cfg::kLogMaxFileBytes;
uint32_t g_retry = 0;
canlog::DirScan g_scan;

void setState(LoggerState s, Detail d) {
  g_state = static_cast<uint8_t>(s);
  g_detail = static_cast<uint8_t>(d);
  g_accepting = s == LoggerState::kLogging;
}

bool logPath(uint32_t number, bool info_file, char* out, size_t cap) {
  char name[canlog::kNameLen + 1];
  if (!canlog::formatLogName(number, info_file, name, sizeof(name))) return false;
  const int n = snprintf(out, cap, "%s/%s", canlog::kLogDir, name);
  return n > 0 && static_cast<size_t>(n) < cap;
}

uint64_t freeBytes() {
  const uint64_t total = SD.totalBytes();
  const uint64_t used = SD.usedBytes();
  const uint64_t free_bytes = total > used ? total - used : 0;
  g_free_kib = static_cast<uint32_t>(free_bytes / 1024u);
  return free_bytes;
}

// Reads the names only: opening every file (openNextFile()) takes seconds in a
// folder with many logs. Feeds the caller's watchdog per entry.
bool scanDir() {
  g_scan = canlog::DirScan{};
  File dir = SD.open(canlog::kLogDir);
  if (!dir || !dir.isDirectory()) return false;
  bool is_dir = false;
  for (String name = dir.getNextFileName(&is_dir); name.length() > 0;
       name = dir.getNextFileName(&is_dir)) {
    esp_task_wdt_reset();
    if (!is_dir) g_scan.add(name.c_str());
  }
  return true;
}

// Card work below runs with the SD bus lock held (see task()).

// Unmount after a failure and schedule the next attempt with backoff. Text
// and frames still waiting are lost and counted.
void fail(Detail d, int64_t now_us) {
  if (g_reader) g_reader.close();
  if (g_file) g_file.close();
  g_file_open = false;
  if (g_mounted) SD.end();
  g_mounted = false;
  g_len = 0;
  g_accepting = false;
  if (g_queue != nullptr) {
    g_frames_dropped += static_cast<uint32_t>(uxQueueMessagesWaiting(g_queue));
    xQueueReset(g_queue);
  }
  ++g_retry;
  const uint32_t wait_ms = canlog::retryDelayMs(g_retry, cfg::kLogRetryMinMs, cfg::kLogRetryMaxMs);
  g_next_mount_us = now_us + static_cast<int64_t>(wait_ms) * 1000;
  const LoggerState s = d == Detail::kNoCard ? LoggerState::kNotFitted : LoggerState::kError;
  // Only on a change, so a missing card does not print every retry.
  if (g_state != static_cast<uint8_t>(s) || g_detail != static_cast<uint8_t>(d)) {
    Serial.printf("[LOG] %s (%s), retrying the card every %lu s at most\r\n", stateName(s),
                  detailName(d), static_cast<unsigned long>(cfg::kLogRetryMaxMs / 1000));
  }
  setState(s, d);
}

enum class Space : uint8_t {
  kReady,  // the reserve is free
  kMore,   // old logs remain to be deleted: call again next cycle
  kFull,   // below the reserve and nothing more can be deleted
};

// Free space down to the reserve by deleting the oldest logs (never the one
// being written). Works for about cfg::kLogCleanupStepMs per call, so a long
// cleanup is spread over several task cycles and the queue is drained in
// between. Every call that returns kMore has deleted at least one log.
Space ensureSpace() {
  const int64_t start_us = esp_timer_get_time();
  uint32_t deleted = 0;
  Space result = Space::kFull;
  for (;;) {
    esp_task_wdt_reset();
    const uint32_t current = g_file ? g_file_number.load() : 0;
    uint32_t deletable = g_scan.count;
    if (current != 0 && deletable > 0) --deletable;
    if (g_scan.lowest == current) deletable = 0;
    const canlog::SpaceAction action = canlog::spaceAction(freeBytes(), g_reserve_bytes, deletable);
    if (action == canlog::SpaceAction::kOk) {
      result = Space::kReady;
      break;
    }
    if (action == canlog::SpaceAction::kFull) break;
    if (deleted > 0 &&
        esp_timer_get_time() - start_us >= static_cast<int64_t>(cfg::kLogCleanupStepMs) * 1000) {
      result = Space::kMore;
      break;
    }
    char path[kPathMax];
    if (!logPath(g_scan.lowest, false, path, sizeof(path)) || !SD.remove(path)) break;
    esp_task_wdt_reset();
    if (logPath(g_scan.lowest, true, path, sizeof(path))) SD.remove(path);
    ++deleted;
    ++g_files_deleted;
    if (!scanDir()) break;
  }
  if (deleted > 0) {
    Serial.printf("[LOG] card nearly full: deleted the %lu oldest log(s), %lu KiB free%s\r\n",
                  static_cast<unsigned long>(deleted), static_cast<unsigned long>(g_free_kib.load()),
                  result == Space::kMore ? ", more to delete" : "");
  }
  return result;
}

// Card layout as FatFs sees it (the SD library mounts the first FatFs
// drive, "0:"), so a write problem can be matched to a cluster or FAT
// boundary. Printed once per mount.
void printCardLayout() {
  DWORD free_clusters = 0;
  FATFS* fs = nullptr;
  if (f_getfree("0:", &free_clusters, &fs) != FR_OK || fs == nullptr) {
    Serial.println("[LOG] card layout: not available");
    return;
  }
  const char* type = fs->fs_type == FS_FAT12 ? "FAT12"
                     : fs->fs_type == FS_FAT16 ? "FAT16"
                     : fs->fs_type == FS_FAT32 ? "FAT32"
                                               : "exFAT";
  Serial.printf("[LOG] card: %s, cluster %lu bytes, %lu clusters (%lu free), %u FAT copies of %lu "
                "sectors, %u log files\r\n",
                type, static_cast<unsigned long>(fs->csize) * 512ul,
                static_cast<unsigned long>(fs->n_fatent - 2), static_cast<unsigned long>(free_clusters),
                static_cast<unsigned>(fs->n_fats), static_cast<unsigned long>(fs->fsize),
                static_cast<unsigned>(g_scan.count));
}

// Card check at mount: write a scratch file of two clusters plus one sector
// in 512-byte pieces, read it back, then delete it. Prints where it stops if
// it fails, so a card that cannot grow a file past its first cluster (or
// returns wrong data) is named at once. Logging goes ahead either way; a
// real write failure is still caught by writeBuffer().
void checkCard() {
  DWORD free_clusters = 0;
  FATFS* fs = nullptr;
  if (f_getfree("0:", &free_clusters, &fs) != FR_OK || fs == nullptr) return;
  const uint32_t cluster = static_cast<uint32_t>(fs->csize) * 512u;
  uint32_t total = 2u * cluster + 512u;
  if (total > cfg::kLogCardCheckMaxBytes) total = cfg::kLogCardCheckMaxBytes;
  char path[kPathMax];
  snprintf(path, sizeof(path), "%s/CHECK.TMP", canlog::kLogDir);
  uint8_t block[512];
  File f = SD.open(path, FILE_WRITE);
  if (!f) {
    Serial.printf("[LOG] card check: could not create %s (errno %d %s)\r\n", path, errno,
                  strerror(errno));
    return;
  }
  uint32_t done = 0;
  while (done < total) {
    for (uint32_t i = 0; i < sizeof(block); ++i) block[i] = static_cast<uint8_t>((done + i) * 7u);
    esp_task_wdt_reset();
    if (f.write(block, sizeof(block)) != sizeof(block)) break;
    done += sizeof(block);
  }
  const int write_err = errno;
  f.close();
  if (done < total) {
    Serial.printf("[LOG] card check: write FAILED at byte %lu of %lu (cluster %lu bytes, errno %d %s)\r\n",
                  static_cast<unsigned long>(done), static_cast<unsigned long>(total),
                  static_cast<unsigned long>(cluster), write_err, strerror(write_err));
    SD.remove(path);
    return;
  }
  f = SD.open(path, FILE_READ);
  uint32_t checked = 0;
  bool same = f && f.size() == total;
  while (same && checked < total) {
    esp_task_wdt_reset();
    if (f.read(block, sizeof(block)) != sizeof(block)) {
      same = false;
      break;
    }
    for (uint32_t i = 0; i < sizeof(block); ++i) {
      if (block[i] != static_cast<uint8_t>((checked + i) * 7u)) {
        same = false;
        break;
      }
    }
    if (same) checked += sizeof(block);
  }
  if (f) f.close();
  SD.remove(path);
  if (same) {
    Serial.printf("[LOG] card check: OK (%lu bytes written and read back)\r\n",
                  static_cast<unsigned long>(total));
  } else {
    Serial.printf("[LOG] card check: read-back FAILED at byte %lu of %lu\r\n",
                  static_cast<unsigned long>(checked), static_cast<unsigned long>(total));
  }
}

// The info note: a few readable lines, then a [p914_log_info] block of
// key=value lines for scripts and for an AI reading the log. It is written when
// the file opens and rewritten (same name) when the fuel blend changes or the
// first air reading arrives, so it always says which fuel the log was run on.
bool writeInfoFile(uint32_t number, int64_t opened_us, int64_t now_us) {
  char path[kPathMax];
  if (!logPath(number, true, path, sizeof(path))) return false;
  File info = SD.open(path, FILE_WRITE);
  if (!info) return false;
  char log_name[canlog::kNameLen + 1];
  canlog::formatLogName(number, false, log_name, sizeof(log_name));
  info.printf("P914 Node A CAN log %s\r\n", log_name);
  info.printf("Boot: %lu, reset reason: %s (%u)\r\n", static_cast<unsigned long>(g_boot_count),
              g_reset_name, g_reset_reason);
  info.printf("CAN protocol version: %u, mode: %s\r\n", p914::kProtocolVersion,
              cfg::kCanSelfTestLoopback ? "bench (CAN self-test loopback)" : "live");
  info.printf("File opened at uptime %.3f s\r\n", static_cast<double>(opened_us) / 1.0e6);
  info.printf("Time base: seconds since this boot (no wall-clock time yet)\r\n");
  info.printf("Format: candump -L log; T = sent by Node A, R = received%s\r\n",
              cfg::kCanSelfTestLoopback ? " (in loopback every sent frame also comes back as R)"
                                        : "");

  // Fuel: the blend set on the dash (or the console) before or during this log.
  const bool fuel_set = settings::fuelSet();
  const fuel::Blend blend = settings::fuelBlend();
  char fuel_text[40] = "not set";
  if (fuel_set) fuel::formatBlend(blend, fuel_text, sizeof(fuel_text));
  info.printf("Fuel: %s\r\n", fuel_text);
  if (!g_note_air.valid && g_air_source != nullptr) {
    const AirNote a = g_air_source();
    if (a.valid) {
      g_note_air = a;
      g_note_air_us = now_us;
    }
  }
  if (g_note_air.valid) {
    info.printf("Air at start: %.1f hPa, %.1f C\r\n", static_cast<double>(g_note_air.press_hpa),
                static_cast<double>(g_note_air.temp_c));
  } else {
    info.printf("Air at start: not measured (no BME280 reading yet)\r\n");
  }

  info.printf("\r\n[p914_log_info]\r\n");
  info.printf("log_file=%s\r\n", log_name);
  info.printf("boot=%lu\r\n", static_cast<unsigned long>(g_boot_count));
  info.printf("protocol_version=%u\r\n", p914::kProtocolVersion);
  info.printf("mode=%s\r\n", cfg::kCanSelfTestLoopback ? "bench" : "live");
  info.printf("time_base=uptime_seconds\r\n");
  info.printf("file_opened_uptime_s=%.3f\r\n", static_cast<double>(opened_us) / 1.0e6);
  info.printf("fuel_set=%u\r\n", fuel_set ? 1u : 0u);
  if (fuel_set) {
    const uint16_t est = fuel::estimateOctaneX10(blend);
    info.printf("fuel_text=%s\r\n", fuel_text);
    info.printf("fuel1_pct=%u\r\nfuel1_octane=%u\r\nfuel2_pct=%u\r\nfuel2_octane=%u\r\n",
                blend.fuel1_pct, blend.fuel1_octane, fuel::fuel2Pct(blend), blend.fuel2_octane);
    info.printf("fuel_est_octane=%u.%u\r\n", static_cast<unsigned>(est / 10u),
                static_cast<unsigned>(est % 10u));
    info.printf("fuel_est_method=straight_line_mix_of_the_two_octane_numbers\r\n");
  }
  // 0 = the blend in this note was in force for the whole log. More: it was
  // changed while logging; the 0x107 frames in the .LOG say when.
  info.printf("fuel_changes_since_log_start=%lu\r\n",
              static_cast<unsigned long>(g_note_fuel_changes));
  info.printf("air_valid=%u\r\n", g_note_air.valid ? 1u : 0u);
  if (g_note_air.valid) {
    info.printf("baro_hpa=%.1f\r\nair_temp_c=%.1f\r\n", static_cast<double>(g_note_air.press_hpa),
                static_cast<double>(g_note_air.temp_c));
    if (g_note_air.has_humidity) {
      info.printf("humidity_pct=%.1f\r\n", static_cast<double>(g_note_air.humidity_pct));
    }
    info.printf("air_read_uptime_s=%.1f\r\n", static_cast<double>(g_note_air_us) / 1.0e6);
    info.printf("baro_note=sensor_station_pressure_not_corrected_to_sea_level\r\n");
  }
  g_note_fuel_rev = settings::fuelRevision();
  info.close();
  return true;
}

// While a file is open: rewrite its info note when the fuel blend changed or
// the first air reading has arrived. Rare (a fill-up, or once after boot), so
// the SD library's allocations in open/close are not a per-frame cost.
void refreshInfoFile(int64_t now_us) {
  if (!g_file_open || now_us < g_next_note_retry_us) return;
  const bool fuel_changed = settings::fuelRevision() != g_note_fuel_rev;
  const bool air_arrived = !g_note_air.valid && g_air_source != nullptr && g_air_source().valid;
  if (!fuel_changed && !air_arrived) return;
  if (fuel_changed) ++g_note_fuel_changes;
  if (!writeInfoFile(g_file_number, g_file_opened_us, now_us)) {
    // Try again in 5 s; the log itself carries on.
    if (fuel_changed) --g_note_fuel_changes;
    g_next_note_retry_us = now_us + 5000000;
  }
}

bool openNewFile(int64_t now_us) {
  if (g_file) g_file.close();
  g_file_open = false;
  const uint32_t number = canlog::nextLogNumber(g_scan.highest);
  char path[kPathMax];
  if (!logPath(number, false, path, sizeof(path))) return false;
  g_note_air = AirNote{};
  g_note_fuel_changes = 0;
  g_file_opened_us = now_us;
  if (!writeInfoFile(number, now_us, now_us)) return false;
  g_file = SD.open(path, FILE_WRITE);
  if (!g_file) return false;
  g_file_open = true;
  char name[canlog::kNameLen + 1];
  canlog::formatLogName(number, false, name, sizeof(name));
  g_scan.add(name);
  g_file_number = number;
  g_file_bytes = 0;
  Serial.printf("[LOG] writing %s (%lu KiB free)\r\n", path,
                static_cast<unsigned long>(g_free_kib.load()));
  return true;
}

void startRecording(int64_t now_us);  // below: needs the write helpers

// After a failed mount: true if a card answers and its first block reads back,
// so the card and wiring work and the format is the problem. SD.begin() only
// says "failed" for both cases.
bool cardAnswers(SpiBus::Lock& lock) {
  esp_task_wdt_reset();  // a missing card takes a while to time out
  const uint8_t drive = sdcard_init(pins::kSdCs, &lock.spi(), cfg::kSdSpiHz);
  if (drive == 0xFF) return false;
  uint8_t block[512];
  const bool ok = (disk_initialize(drive) & STA_NOINIT) == 0 &&
                  disk_read(drive, block, 0, 1) == RES_OK;
  sdcard_uninit(drive);
  esp_task_wdt_reset();
  return ok;
}

void mount(int64_t now_us, SpiBus::Lock& lock) {
  ++g_mounts;
  if (!SD.begin(pins::kSdCs, lock.spi(), cfg::kSdSpiHz, kMountPoint, kMaxOpenFiles, false)) {
    SD.end();
    fail(cardAnswers(lock) ? Detail::kBadFormat : Detail::kNoCard, now_us);
    return;
  }
  g_mounted = true;
  if (SD.cardType() == CARD_NONE) {
    fail(Detail::kNoCard, now_us);
    return;
  }
  if (!SD.exists(canlog::kLogDir) && !SD.mkdir(canlog::kLogDir)) {
    fail(Detail::kFileError, now_us);
    return;
  }
  if (!scanDir()) {
    fail(Detail::kFileError, now_us);
    return;
  }
  g_reserve_bytes = canlog::reserveBytes(SD.totalBytes(), cfg::kLogMinFreeBytes);
  g_max_file_bytes = canlog::maxFileBytes(SD.totalBytes(), cfg::kLogMaxFileBytes);
  printCardLayout();
  checkCard();
  g_retry = 0;
  if (!g_want_recording) {
    setState(LoggerState::kOff, Detail::kKeyOff);
    return;
  }
  startRecording(now_us);
}

// Move queued frames into the text buffer while it has room for a line.
void drainQueue() {
  Record r;
  while (g_len + canlog::kMaxLineLen + 1 <= cfg::kLogBufferBytes &&
         xQueueReceive(g_queue, &r, 0) == pdTRUE) {
    g_len += canlog::formatLine(g_buf + g_len, cfg::kLogBufferBytes - g_len, r.t_us, r.frame, r.dir);
    ++g_frames_logged;
  }
}

void writeBuffer(int64_t now_us) {
  if (canlog::rotateDue(g_file_bytes, g_len, g_max_file_bytes)) {
    g_file.flush();
    const Space space = ensureSpace();
    if (space == Space::kFull) {
      fail(Detail::kCardFull, now_us);
      return;
    }
    // Still cleaning up: stay in the current file, rotate at a later write.
    if (space == Space::kReady && !openNewFile(now_us)) {
      fail(Detail::kFileError, now_us);
      return;
    }
  }
  // Hand the text to the file one card sector at a time. FatFs then always
  // writes single blocks (CMD24): a larger write lets it send several whole
  // sectors at once as a multi-block write (ACMD23 + CMD25), which the Wokwi
  // card fails, and single blocks are plenty for a few KB/s.
  size_t written = 0;
  while (written < g_len) {
    const size_t remaining = g_len - written;
    const size_t piece = remaining < cfg::kLogCardWriteBytes ? remaining : cfg::kLogCardWriteBytes;
    const size_t n = g_file.write(reinterpret_cast<const uint8_t*>(g_buf + written), piece);
    written += n;
    if (n != piece) {
      const int err = errno;
      ++g_write_errors;
      Serial.printf("[LOG] write failed after %lu of %lu bytes (file LOG%05lu.LOG at %lu bytes, "
                    "errno %d %s)\r\n",
                    static_cast<unsigned long>(written), static_cast<unsigned long>(g_len),
                    static_cast<unsigned long>(g_file_number.load()),
                    static_cast<unsigned long>(g_file_bytes + written), err, strerror(err));
      fail(Detail::kWriteError, now_us);
      return;
    }
  }
  g_file_bytes += written;
  g_bytes_written += static_cast<uint32_t>(written);
  g_since_space_check += static_cast<uint32_t>(written);
  g_len = 0;
  g_last_write_us = now_us;
  if (g_since_space_check >= cfg::kLogSpaceCheckBytes) {
    const Space space = ensureSpace();
    if (space == Space::kFull) {
      fail(Detail::kCardFull, now_us);
    } else if (space == Space::kReady) {
      g_since_space_check = 0;  // kMore: go on with the cleanup at the next write
    }
  }
}

void logCycle(int64_t now_us) {
  drainQueue();
  refreshInfoFile(now_us);
  const bool buffer_full = g_len + canlog::kMaxLineLen + 1 > cfg::kLogBufferBytes;
  if (buffer_full || canlog::writeDue(g_len, cfg::kLogWriteChunkBytes, now_us, g_last_write_us,
                                      static_cast<int64_t>(cfg::kLogMaxWaitMs) * 1000)) {
    writeBuffer(now_us);
    if (!g_accepting) return;
  }
  if (now_us - g_last_flush_us >= static_cast<int64_t>(cfg::kLogFlushIntervalMs) * 1000) {
    // fflush + fsync: the data and the file size reach the card, so the file
    // reads correctly up to here even if power is cut right after.
    g_file.flush();
    g_last_flush_us = now_us;
  }
}

// Open a new log file on a mounted card and start taking frames. While old
// logs are still being deleted it returns early; task() calls it again.
void startRecording(int64_t now_us) {
  const Space space = ensureSpace();
  if (space == Space::kMore) return;
  if (space == Space::kFull) {
    fail(Detail::kCardFull, now_us);
    return;
  }
  if (!openNewFile(now_us)) {
    fail(Detail::kFileError, now_us);
    return;
  }
  g_len = 0;
  g_since_space_check = 0;
  g_last_write_us = now_us;
  g_last_flush_us = now_us;
  setState(LoggerState::kLogging, Detail::kLogging);
}

// Key-off: stop taking frames, write what is queued, commit and close the
// file. The card stays mounted.
void stopRecording(int64_t now_us) {
  g_accepting = false;
  drainQueue();
  if (g_len > 0) writeBuffer(now_us);
  if (!g_mounted) return;  // the last write failed: fail() closed everything
  // Frames that arrived after the buffer was full are lost and counted.
  g_frames_dropped += static_cast<uint32_t>(uxQueueMessagesWaiting(g_queue));
  xQueueReset(g_queue);
  if (g_file) {
    g_file.flush();
    g_file.close();
  }
  g_file_open = false;
  Serial.printf("[LOG] key off: LOG%05lu.LOG closed\r\n",
                static_cast<unsigned long>(g_file_number.load()));
  setState(LoggerState::kOff, Detail::kKeyOff);
}

}  // namespace

bool begin(uint32_t boot_count, uint8_t reset_reason, const char* reset_name) {
  g_boot_count = boot_count;
  g_reset_reason = reset_reason;
  g_reset_name = reset_name != nullptr ? reset_name : "?";

  // Allocated once here, in PSRAM when there is some.
  const size_t queue_bytes = static_cast<size_t>(cfg::kLogQueueLen) * sizeof(Record);
  auto* storage = static_cast<uint8_t*>(
      heap_caps_malloc_prefer(queue_bytes, 2, MALLOC_CAP_SPIRAM, MALLOC_CAP_INTERNAL));
  g_buf = static_cast<char*>(
      heap_caps_malloc_prefer(cfg::kLogBufferBytes, 2, MALLOC_CAP_SPIRAM, MALLOC_CAP_INTERNAL));
  if (storage != nullptr) {
    g_queue = xQueueCreateStatic(cfg::kLogQueueLen, sizeof(Record), storage, &g_queue_struct);
  }
  if (g_queue == nullptr || g_buf == nullptr) {
    setState(LoggerState::kError, Detail::kNoMemory);
    return false;
  }
  // MISO pulled up so a missing card reads 0xFF (no answer), never a reply.
  if (!g_bus.begin(pins::kSdSck, pins::kSdMiso, pins::kSdMosi, true)) {
    setState(LoggerState::kError, Detail::kBusError);
    return false;
  }
  return true;
}

void task(void*) {
  if (esp_task_wdt_add(nullptr) != ESP_OK) {
    Serial.println("WARNING: task 'logger' could not subscribe to the watchdog");
  }
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(cfg::kLogTaskPeriodMs);
  const bool usable = g_queue != nullptr && g_buf != nullptr && g_bus.ready();
  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    esp_task_wdt_reset();
    if (!usable) continue;
    const int64_t now_us = esp_timer_get_time();
    if (!g_accepting && !g_mounted && now_us < g_next_mount_us) continue;
    if (!g_accepting && g_mounted && !g_want_recording) continue;  // stopped at key-off

    // Every call into the SD library runs with the SD bus held.
    SpiBus::Lock lock(g_bus, cfg::kSdLockTimeoutMs);
    if (!lock.held()) continue;
    if (g_accepting) {
      if (g_want_recording) {
        logCycle(now_us);
      } else {
        stopRecording(now_us);
      }
    } else if (!g_mounted) {
      mount(now_us, lock);
    } else if (g_want_recording) {
      startRecording(now_us);  // key on again, or still freeing space
    }
  }
}

void setAirNoteSource(AirNoteSource source) { g_air_source = source; }

bool push(const p914::CanFrame& frame, canlog::Direction dir, int64_t t_us) {
  if (!g_accepting) return false;
  const Record r{t_us, frame, dir};
  if (xQueueSend(g_queue, &r, 0) != pdTRUE) {
    ++g_frames_dropped;
    return false;
  }
  return true;
}

// --- Card access for the garage Wi-Fi task ---------------------------------
// Every function holds the SD bus lock for its whole call, so it never runs
// at the same time as the logger task's card work.

CardAccess listLogs(LogFileInfo* out, size_t cap, size_t& count, size_t& total) {
  count = 0;
  total = 0;
  SpiBus::Lock lock(g_bus, cfg::kGarageCardLockMs);
  if (!lock.held()) return CardAccess::kBusy;
  if (!g_mounted) return CardAccess::kNoCard;
  File dir = SD.open(canlog::kLogDir);
  if (!dir || !dir.isDirectory()) return CardAccess::kError;
  const uint32_t current = g_file ? g_file_number.load() : 0;
  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    esp_task_wdt_reset();
    uint32_t number = 0;
    if (f.isDirectory() || !canlog::parseLogName(f.name(), number)) continue;
    ++total;
    // Keep the newest `cap`, sorted newest first (insertion; cap is small).
    size_t pos = count;
    while (pos > 0 && out[pos - 1].number < number) --pos;
    if (pos >= cap) continue;
    const size_t last = count < cap ? count : cap - 1;
    for (size_t i = last; i > pos; --i) out[i] = out[i - 1];
    out[pos] = LogFileInfo{number, static_cast<uint32_t>(f.size()), false, number == current};
    if (count < cap) ++count;
  }
  dir.close();
  char path[kPathMax];
  for (size_t i = 0; i < count; ++i) {
    if (logPath(out[i].number, true, path, sizeof(path))) out[i].has_info = SD.exists(path);
  }
  return CardAccess::kOk;
}

CardAccess openReader(uint32_t number, bool info_file, uint32_t& bytes) {
  bytes = 0;
  SpiBus::Lock lock(g_bus, cfg::kGarageCardLockMs);
  if (!lock.held()) return CardAccess::kBusy;
  if (g_reader) g_reader.close();
  if (!g_mounted) return CardAccess::kNoCard;
  char path[kPathMax];
  if (!logPath(number, info_file, path, sizeof(path)) || !SD.exists(path)) {
    return CardAccess::kNotFound;
  }
  g_reader = SD.open(path, FILE_READ);
  if (!g_reader) return CardAccess::kError;
  bytes = static_cast<uint32_t>(g_reader.size());
  return CardAccess::kOk;
}

CardAccess readNext(uint8_t* buf, size_t cap, size_t& got) {
  got = 0;
  SpiBus::Lock lock(g_bus, cfg::kGarageCardLockMs);
  if (!lock.held()) return CardAccess::kBusy;
  if (!g_mounted || !g_reader) return CardAccess::kError;
  // In card-sector pieces, like the writes (single-block reads only).
  while (got < cap) {
    const size_t want = cap - got < cfg::kLogCardWriteBytes ? cap - got : cfg::kLogCardWriteBytes;
    const size_t n = g_reader.read(buf + got, want);
    got += n;
    if (n < want) break;
  }
  return CardAccess::kOk;
}

void closeReader() {
  SpiBus::Lock lock(g_bus, cfg::kGarageCardLockMs);
  if (lock.held() && g_reader) g_reader.close();
}

CardAccess deleteLog(uint32_t number) {
  SpiBus::Lock lock(g_bus, cfg::kGarageCardLockMs);
  if (!lock.held()) return CardAccess::kBusy;
  if (!g_mounted) return CardAccess::kNoCard;
  if (g_file && number == g_file_number.load()) return CardAccess::kRefused;
  char path[kPathMax];
  char info_path[kPathMax];
  if (!logPath(number, false, path, sizeof(path)) ||
      !logPath(number, true, info_path, sizeof(info_path))) {
    return CardAccess::kNotFound;
  }
  if (!SD.exists(path)) return CardAccess::kNotFound;
  if (g_reader) g_reader.close();
  if (!SD.remove(path)) return CardAccess::kError;
  if (SD.exists(info_path)) SD.remove(info_path);
  // Keep the oldest/newest numbers right for the full-card cleanup.
  scanDir();
  freeBytes();
  return CardAccess::kOk;
}

const char* accessName(CardAccess a) {
  switch (a) {
    case CardAccess::kOk: return "ok";
    case CardAccess::kNoCard: return "no card";
    case CardAccess::kBusy: return "card busy";
    case CardAccess::kNotFound: return "not found";
    case CardAccess::kRefused: return "the current log cannot be deleted";
    case CardAccess::kError: return "card error";
  }
  return "?";
}

void setRecording(bool on) { g_want_recording = on; }

bool fileClosed() { return !g_file_open; }

LoggerState state() { return static_cast<LoggerState>(g_state.load()); }

Stats stats() {
  Stats s;
  s.state = state();
  s.detail = static_cast<Detail>(g_detail.load());
  s.file_number = g_file_number;
  s.frames_logged = g_frames_logged;
  s.frames_dropped = g_frames_dropped;
  s.bytes_written = g_bytes_written;
  s.write_errors = g_write_errors;
  s.files_deleted = g_files_deleted;
  s.free_kib = g_free_kib;
  s.mounts = g_mounts;
  return s;
}

const char* stateName(LoggerState s) {
  switch (s) {
    case LoggerState::kOff: return "off";
    case LoggerState::kLogging: return "logging";
    case LoggerState::kError: return "error";
    case LoggerState::kNotFitted: return "no card";
  }
  return "?";
}

const char* detailName(Detail d) {
  switch (d) {
    case Detail::kStarting: return "starting";
    case Detail::kNoCard: return "no card answering: check the card and its wiring";
    case Detail::kBadFormat: return "card found but its format cannot be read: reformat it as FAT32";
    case Detail::kLogging: return "ok";
    case Detail::kCardFull: return "card full";
    case Detail::kWriteError: return "write failed";
    case Detail::kFileError: return "could not create the log file";
    case Detail::kNoMemory: return "out of memory at boot";
    case Detail::kBusError: return "SD bus did not start";
    case Detail::kKeyOff: return "stopped at key-off (file closed)";
  }
  return "?";
}

}  // namespace logger
