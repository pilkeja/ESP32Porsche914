#include "logger.h"

#include <Arduino.h>
#include <FS.h>
#include <SD.h>
#include <esp_heap_caps.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <stdio.h>

#include <atomic>

#include "config.h"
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
constexpr uint8_t kMaxOpenFiles = 2;  // the log, and its info file while it is written
constexpr size_t kPathMax = 32;       // "/P914/LOG00042.LOG"
constexpr uint32_t kMaxDeletesPerCheck = 8;

// --- Set up once in begin() ------------------------------------------------
SpiBus g_bus(HSPI, "sd");  // HSPI = SPI3 on the ESP32-S3
QueueHandle_t g_queue = nullptr;
StaticQueue_t g_queue_struct;
char* g_buf = nullptr;  // cfg::kLogBufferBytes
uint32_t g_boot_count = 0;
uint8_t g_reset_reason = 0;
const char* g_reset_name = "?";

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

// --- Owned by the logger task -----------------------------------------------
File g_file;
bool g_mounted = false;
size_t g_len = 0;  // bytes waiting in g_buf
uint64_t g_file_bytes = 0;
uint32_t g_since_space_check = 0;
int64_t g_last_write_us = 0;
int64_t g_last_flush_us = 0;
int64_t g_next_mount_us = 0;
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

bool scanDir() {
  g_scan = canlog::DirScan{};
  File dir = SD.open(canlog::kLogDir);
  if (!dir || !dir.isDirectory()) return false;
  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    if (!f.isDirectory()) g_scan.add(f.name());
  }
  return true;
}

// Card work below runs with the SD bus lock held (see task()).

// Unmount after a failure and schedule the next attempt with backoff. Text
// and frames still waiting are lost and counted.
void fail(Detail d, int64_t now_us) {
  if (g_file) g_file.close();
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

// Free space down to the reserve by deleting the oldest logs (never the one
// being written). False if the card is still below the reserve.
bool ensureSpace() {
  for (uint32_t i = 0; i <= kMaxDeletesPerCheck; ++i) {
    const uint32_t current = g_file ? g_file_number.load() : 0;
    uint32_t deletable = g_scan.count;
    if (current != 0 && deletable > 0) --deletable;
    if (g_scan.lowest == current) deletable = 0;
    switch (canlog::spaceAction(freeBytes(), cfg::kLogMinFreeBytes, deletable)) {
      case canlog::SpaceAction::kOk: return true;
      case canlog::SpaceAction::kFull: return false;
      case canlog::SpaceAction::kDeleteOldest: break;
    }
    char path[kPathMax];
    char info_path[kPathMax];
    if (!logPath(g_scan.lowest, false, path, sizeof(path)) || !SD.remove(path)) return false;
    if (logPath(g_scan.lowest, true, info_path, sizeof(info_path))) SD.remove(info_path);
    ++g_files_deleted;
    Serial.printf("[LOG] card nearly full: deleted the oldest log %s\r\n", path);
    if (!scanDir()) return false;
  }
  return false;
}

bool writeInfoFile(uint32_t number, int64_t now_us) {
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
  info.printf("File opened at uptime %.3f s\r\n", static_cast<double>(now_us) / 1.0e6);
  info.printf("Time base: seconds since this boot (no wall-clock time yet)\r\n");
  info.printf("Format: candump -L log; T = sent by Node A, R = received%s\r\n",
              cfg::kCanSelfTestLoopback ? " (in loopback every sent frame also comes back as R)"
                                        : "");
  info.close();
  return true;
}

bool openNewFile(int64_t now_us) {
  if (g_file) g_file.close();
  const uint32_t number = canlog::nextLogNumber(g_scan.highest);
  char path[kPathMax];
  if (!logPath(number, false, path, sizeof(path))) return false;
  if (!writeInfoFile(number, now_us)) return false;
  g_file = SD.open(path, FILE_WRITE);
  if (!g_file) return false;
  char name[canlog::kNameLen + 1];
  canlog::formatLogName(number, false, name, sizeof(name));
  g_scan.add(name);
  g_file_number = number;
  g_file_bytes = 0;
  Serial.printf("[LOG] writing %s (%lu KiB free)\r\n", path,
                static_cast<unsigned long>(g_free_kib.load()));
  return true;
}

void mount(int64_t now_us, SpiBus::Lock& lock) {
  ++g_mounts;
  if (!SD.begin(pins::kSdCs, lock.spi(), cfg::kSdSpiHz, kMountPoint, kMaxOpenFiles, false)) {
    SD.end();
    fail(Detail::kNoCard, now_us);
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
  if (!ensureSpace()) {
    fail(Detail::kCardFull, now_us);
    return;
  }
  if (!openNewFile(now_us)) {
    fail(Detail::kFileError, now_us);
    return;
  }
  g_retry = 0;
  g_len = 0;
  g_since_space_check = 0;
  g_last_write_us = now_us;
  g_last_flush_us = now_us;
  setState(LoggerState::kLogging, Detail::kLogging);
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
  if (canlog::rotateDue(g_file_bytes, g_len, cfg::kLogMaxFileBytes)) {
    g_file.flush();
    if (!ensureSpace()) {
      fail(Detail::kCardFull, now_us);
      return;
    }
    if (!openNewFile(now_us)) {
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
      ++g_write_errors;
      Serial.printf("[LOG] write failed after %lu of %lu bytes (file LOG%05lu.LOG at %lu bytes)\r\n",
                    static_cast<unsigned long>(written), static_cast<unsigned long>(g_len),
                    static_cast<unsigned long>(g_file_number.load()),
                    static_cast<unsigned long>(g_file_bytes + written));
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
    g_since_space_check = 0;
    if (!ensureSpace()) fail(Detail::kCardFull, now_us);
  }
}

void logCycle(int64_t now_us) {
  drainQueue();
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
    if (!g_accepting && now_us < g_next_mount_us) continue;

    // Every call into the SD library runs with the SD bus held.
    SpiBus::Lock lock(g_bus, cfg::kSdLockTimeoutMs);
    if (!lock.held()) continue;
    if (g_accepting) {
      logCycle(now_us);
    } else {
      mount(now_us, lock);
    }
  }
}

bool push(const p914::CanFrame& frame, canlog::Direction dir, int64_t t_us) {
  if (!g_accepting) return false;
  const Record r{t_us, frame, dir};
  if (xQueueSend(g_queue, &r, 0) != pdTRUE) {
    ++g_frames_dropped;
    return false;
  }
  return true;
}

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
    case Detail::kNoCard: return "no card found";
    case Detail::kLogging: return "ok";
    case Detail::kCardFull: return "card full";
    case Detail::kWriteError: return "write failed";
    case Detail::kFileError: return "could not create the log file";
    case Detail::kNoMemory: return "out of memory at boot";
    case Detail::kBusError: return "SD bus did not start";
  }
  return "?";
}

}  // namespace logger
