// Node C board checks (ESP32-S3, LILYGO T-SIM7080G). Derived from
// src/node_a/board_checks.cpp (Node A); the CAN probe, memory, flash, NVS and reset
// checks are the same code. Pins and limits come from Node C's pins.h and
// config.h. Design: docs/node_c.md.
#include "board_checks.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <atomic>

#include <Arduino.h>
#include <HardwareSerial.h>
#include <Preferences.h>
#include <driver/gpio.h>
#include <esp_attr.h>
#include <esp_chip_info.h>
#include <esp_efuse.h>
#include <esp_flash.h>
#include <esp_heap_caps.h>
#include <esp_mac.h>
#include <esp_partition.h>
#include <esp_psram.h>
#include <esp_random.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <esp_twai.h>
#include <esp_twai_onchip.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <sdkconfig.h>

#include "config.h"
#include "pins.h"
#include "pmu.h"

namespace board_checks {

using selftest::Outcome;
using selftest::Report;
namespace bc = p914::board_check;

namespace {

constexpr size_t kLineMax = 160;
constexpr uint32_t kFlashSectorBytes = 4096;

void feedWatchdog() { esp_task_wdt_reset(); }

void settle() { vTaskDelay(pdMS_TO_TICKS(cfg::kPinSettleMs)); }

// Record the outcome and print "  [PASS] name          detail".
void emit(Report& r, uint16_t check, Outcome o, const char* fmt, ...) {
  char detail[kLineMax];
  va_list args;
  va_start(args, fmt);
  vsnprintf(detail, sizeof(detail), fmt, args);
  va_end(args);
  r.record(check, o);
  Serial.printf("  [%s] %-15s %s\r\n", selftest::outcomeName(o), selftest::checkName(check),
                detail);
}

// In the Wokwi bring-up build some hardware blocks are only partly modelled:
// a failure there is reported as a warning, never as a board fault.
Outcome simTolerant(Outcome o) {
  return (cfg::kSimulator && o == Outcome::kFail) ? Outcome::kWarn : o;
}

// Append "GPIOn" style items to a fixed buffer, "..." once it is full.
class ItemList {
 public:
  void add(const char* fmt, ...) {
    ++count_;
    if (full_) return;
    char item[24];
    va_list args;
    va_start(args, fmt);
    vsnprintf(item, sizeof(item), fmt, args);
    va_end(args);
    const size_t used = strlen(buf_);
    if (used + strlen(item) + 6 >= sizeof(buf_)) {
      strncat(buf_, " ...", sizeof(buf_) - used - 1);
      full_ = true;
      return;
    }
    if (used > 0) strncat(buf_, " ", sizeof(buf_) - used - 1);
    strncat(buf_, item, sizeof(buf_) - strlen(buf_) - 1);
  }
  const char* str() const { return buf_; }
  size_t count() const { return count_; }

 private:
  char buf_[96] = {};
  size_t count_ = 0;
  bool full_ = false;
};

float averageMv(uint8_t pin) {
  uint32_t sum = 0;
  for (uint32_t i = 0; i < cfg::kAdcSamples; ++i) {
    const int32_t mv = analogReadMilliVolts(pin);
    sum += mv > 0 ? static_cast<uint32_t>(mv) : 0u;
  }
  return static_cast<float>(sum) / static_cast<float>(cfg::kAdcSamples);
}

// Pattern test over `words` 32-bit words at `buf`, in chunks so the watchdog
// is fed. Every chunk of a pattern is written before any is read back.
selftest::MemResult memTest(volatile uint32_t* buf, size_t words, bool full, size_t& patterns) {
  const size_t chunk = cfg::kMemTestChunkBytes / sizeof(uint32_t);
  selftest::MemResult result;
  patterns = 0;
  for (selftest::Pattern p : selftest::kAllPatterns) {
    if (!full && (p == selftest::Pattern::kChecker || p == selftest::Pattern::kCheckerInverted)) {
      continue;
    }
    ++patterns;
    for (size_t i = 0; i < words; i += chunk) {
      selftest::fill(buf + i, (words - i < chunk) ? words - i : chunk, p, i);
      feedWatchdog();
    }
    for (size_t i = 0; i < words; i += chunk) {
      selftest::verify(buf + i, (words - i < chunk) ? words - i : chunk, p, i, result);
      feedWatchdog();
    }
  }
  return result;
}

// ---------------------------------------------------------------------------
// CAN probe: a temporary TWAI node used only by the checks, deleted again
// before can_bus::begin() creates the real one. Single-shot transmission
// (no retries), so a check never keeps hammering a broken bus.
// ---------------------------------------------------------------------------
std::atomic<uint32_t> g_probe_tx_done{0};
std::atomic<uint32_t> g_probe_tx_ok{0};
std::atomic<uint32_t> g_probe_errors{0};
QueueHandle_t g_probe_rx = nullptr;  // p914::CanFrame
twai_frame_t g_probe_tx = {};
uint8_t g_probe_tx_data[TWAI_FRAME_MAX_LEN] = {};

bool IRAM_ATTR probeTxDone(twai_node_handle_t, const twai_tx_done_event_data_t* e, void*) {
  ++g_probe_tx_done;
  if (e->is_tx_success) ++g_probe_tx_ok;
  return false;
}

bool IRAM_ATTR probeRxDone(twai_node_handle_t node, const twai_rx_done_event_data_t*, void*) {
  uint8_t buf[TWAI_FRAME_MAX_LEN];
  twai_frame_t rx = {};
  rx.buffer = buf;
  rx.buffer_len = sizeof(buf);
  if (twai_node_receive_from_isr(node, &rx) != ESP_OK) return false;
  p914::CanFrame f;
  f.id = rx.header.id;
  f.extended = rx.header.ide != 0;
  f.rtr = rx.header.rtr != 0;
  f.dlc = rx.header.dlc > TWAI_FRAME_MAX_DLC ? TWAI_FRAME_MAX_DLC
                                             : static_cast<uint8_t>(rx.header.dlc);
  if (!f.rtr) {
    for (uint8_t i = 0; i < f.dlc; ++i) f.data[i] = buf[i];
  }
  BaseType_t woken = pdFALSE;
  xQueueSendFromISR(g_probe_rx, &f, &woken);
  return woken == pdTRUE;
}

bool IRAM_ATTR probeError(twai_node_handle_t, const twai_error_event_data_t*, void*) {
  ++g_probe_errors;
  return false;
}

class CanProbe {
 public:
  ~CanProbe() { close(); }

  bool open(bool self_test, char* why, size_t why_len) {
    g_probe_tx_done = 0;
    g_probe_tx_ok = 0;
    g_probe_errors = 0;
    if (g_probe_rx == nullptr) {
      // Created once at boot and kept: no heap use after setup().
      g_probe_rx = xQueueCreate(cfg::kCanRxQueueLen, sizeof(p914::CanFrame));
    }
    if (g_probe_rx == nullptr) {
      snprintf(why, why_len, "out of memory");
      return false;
    }
    xQueueReset(g_probe_rx);

    twai_onchip_node_config_t c = {};
    c.io_cfg.tx = static_cast<gpio_num_t>(pins::kCanTx);
    c.io_cfg.rx = static_cast<gpio_num_t>(pins::kCanRx);
    c.io_cfg.quanta_clk_out = GPIO_NUM_NC;
    c.io_cfg.bus_off_indicator = GPIO_NUM_NC;
    c.bit_timing.bitrate = cfg::kCanBitrate;
    c.bit_timing.sp_permill = cfg::kCanSamplePointPermill;
    c.fail_retry_cnt = 0;  // single shot
    c.tx_queue_depth = 1;
    c.flags.enable_self_test = self_test;
    c.flags.enable_loopback = self_test;

    esp_err_t err = twai_new_node_onchip(&c, &node_);
    if (err != ESP_OK) {
      node_ = nullptr;
      snprintf(why, why_len, "twai_new_node_onchip: %s", esp_err_to_name(err));
      return false;
    }
    twai_event_callbacks_t cbs = {};
    cbs.on_tx_done = probeTxDone;
    cbs.on_rx_done = probeRxDone;
    cbs.on_error = probeError;
    err = twai_node_register_event_callbacks(node_, &cbs, nullptr);
    if (err == ESP_OK) err = twai_node_enable(node_);
    if (err != ESP_OK) {
      snprintf(why, why_len, "TWAI start: %s", esp_err_to_name(err));
      close();
      return false;
    }
    enabled_ = true;
    return true;
  }

  // Why the last send() returned false.
  enum class SendFail : uint8_t { kNone, kRefused, kNoTxDone };
  SendFail lastFail() const { return last_fail_; }

  // Send one frame and wait for the driver to finish with it. Returns true
  // if the frame was queued; `acked` says whether the controller reported
  // success (in normal mode that means another node acknowledged it).
  bool send(const p914::CanFrame& f, bool& acked) {
    acked = false;
    last_fail_ = SendFail::kNone;
    const uint32_t done_before = g_probe_tx_done;
    const uint32_t ok_before = g_probe_tx_ok;
    g_probe_tx = twai_frame_t{};
    g_probe_tx.header.id = f.id;
    g_probe_tx.header.dlc = f.dlc;
    for (uint8_t i = 0; i < f.dlc; ++i) g_probe_tx_data[i] = f.data[i];
    g_probe_tx.buffer = g_probe_tx_data;
    g_probe_tx.buffer_len = f.dlc;
    if (twai_node_transmit(node_, &g_probe_tx, static_cast<int>(cfg::kCanCheckTimeoutMs)) !=
        ESP_OK) {
      last_fail_ = SendFail::kRefused;
      return false;
    }
    // The driver holds &g_probe_tx until on_tx_done; wait for it (bounded).
    const int64_t deadline = esp_timer_get_time() + cfg::kCanCheckTimeoutMs * 1000;
    while (g_probe_tx_done == done_before && esp_timer_get_time() < deadline) {
      vTaskDelay(pdMS_TO_TICKS(1));
    }
    if (g_probe_tx_done == done_before) {
      // Never completed: stop the node so the driver lets go of the frame.
      if (enabled_ && twai_node_disable(node_) == ESP_OK) enabled_ = false;
      last_fail_ = SendFail::kNoTxDone;
      return false;
    }
    acked = g_probe_tx_ok != ok_before;
    return true;
  }

  bool receive(p914::CanFrame& out, uint32_t timeout_ms) {
    return xQueueReceive(g_probe_rx, &out, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
  }

  // Wait for a frame with this ID, skipping other nodes' traffic: the boot
  // check runs on a live bus, where their frames arrive between our echoes.
  bool receiveId(uint32_t id, p914::CanFrame& out, uint32_t timeout_ms) {
    const int64_t deadline = esp_timer_get_time() + static_cast<int64_t>(timeout_ms) * 1000;
    for (;;) {
      const int64_t left_us = deadline - esp_timer_get_time();
      if (left_us <= 0) return false;
      const uint32_t wait_ms = static_cast<uint32_t>(left_us / 1000) + 1;
      if (!receive(out, wait_ms)) return false;
      if (out.id == id && !out.extended) return true;
    }
  }

  void close() {
    if (node_ == nullptr) return;
    if (enabled_) twai_node_disable(node_);
    enabled_ = false;
    twai_node_delete(node_);
    node_ = nullptr;
  }

 private:
  twai_node_handle_t node_ = nullptr;
  bool enabled_ = false;
  SendFail last_fail_ = SendFail::kNone;
};

// Loopback test frame: this node's own reply ID (0x683), addressed to itself, cmd 0
// ("self-test echo", ignored by every receiver; see docs/can_map.md).
p914::CanFrame loopbackFrame(uint8_t index) {
  p914::CanFrame f;
  f.id = p914::replyId(cfg::kNodeId);
  f.dlc = p914::kFrameDlc;
  f.data[0] = cfg::kNodeId;  // to_node: ourselves
  f.data[1] = 0;             // cmd_id 0: self-test echo
  f.data[2] = 0;             // result
  f.data[3] = index;
  f.data[4] = static_cast<uint8_t>(0x55u ^ index);
  f.data[5] = static_cast<uint8_t>(0xAAu ^ index);
  f.data[6] = static_cast<uint8_t>(index << 4);
  f.data[7] = static_cast<uint8_t>(~index);
  return f;
}

bool sameFrame(const p914::CanFrame& a, const p914::CanFrame& b) {
  if (a.id != b.id || a.dlc != b.dlc || a.extended != b.extended || a.rtr != b.rtr) return false;
  return memcmp(a.data, b.data, a.dlc) == 0;
}

}  // namespace

// ---------------------------------------------------------------------------
// Chip, flash, memory, eFuse, NVS
// ---------------------------------------------------------------------------
void chip(Report& r) {
  esp_chip_info_t info = {};
  esp_chip_info(&info);
  const bool ok = info.model == CHIP_ESP32S3 && info.cores == 2;
  emit(r, bc::kChip, ok ? Outcome::kPass : Outcome::kFail, "%s rev v%u.%u, %u cores, %lu MHz",
       ESP.getChipModel(), info.revision / 100u, info.revision % 100u, info.cores,
       static_cast<unsigned long>(getCpuFrequencyMhz()));
}

void flashSize(Report& r) {
  uint32_t physical = 0;
  const esp_err_t err = esp_flash_get_physical_size(esp_flash_default_chip, &physical);
  if (err != ESP_OK) {
    emit(r, bc::kFlashSize, simTolerant(Outcome::kFail), "could not read flash ID: %s",
         esp_err_to_name(err));
    return;
  }
  const Outcome o = physical >= cfg::kExpectedFlashBytes ? Outcome::kPass : Outcome::kFail;
  emit(r, bc::kFlashSize, simTolerant(o), "%lu MiB detected, %lu MiB expected",
       static_cast<unsigned long>(physical >> 20),
       static_cast<unsigned long>(cfg::kExpectedFlashBytes >> 20));
}

void flashReadWrite(Report& r) {
  const esp_partition_t* part =
      esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, nullptr);
  if (part == nullptr || part->size < 2 * cfg::kFlashTestSectors * kFlashSectorBytes) {
    emit(r, bc::kFlashRw, Outcome::kFail, "no spiffs scratch partition to test");
    return;
  }
  // One sector buffer, internal RAM, allocated for the check and freed.
  uint32_t* buf = static_cast<uint32_t*>(heap_caps_malloc(kFlashSectorBytes, MALLOC_CAP_INTERNAL));
  if (buf == nullptr) {
    emit(r, bc::kFlashRw, Outcome::kFail, "out of memory");
    return;
  }
  const size_t words = kFlashSectorBytes / sizeof(uint32_t);
  const uint32_t region = cfg::kFlashTestSectors * kFlashSectorBytes;
  const uint32_t offsets[2] = {0, static_cast<uint32_t>(part->size - region)};
  selftest::MemResult result;
  esp_err_t err = ESP_OK;

  for (uint32_t base : offsets) {
    err = esp_partition_erase_range(part, base, region);
    for (uint32_t s = 0; s < cfg::kFlashTestSectors && err == ESP_OK; ++s) {
      const size_t first = (base + s * kFlashSectorBytes) / sizeof(uint32_t);
      selftest::fill(buf, words, selftest::Pattern::kAddressInverted, first);
      err = esp_partition_write(part, base + s * kFlashSectorBytes, buf, kFlashSectorBytes);
    }
    for (uint32_t s = 0; s < cfg::kFlashTestSectors && err == ESP_OK; ++s) {
      const size_t first = (base + s * kFlashSectorBytes) / sizeof(uint32_t);
      memset(buf, 0, kFlashSectorBytes);
      err = esp_partition_read(part, base + s * kFlashSectorBytes, buf, kFlashSectorBytes);
      if (err == ESP_OK) {
        selftest::verify(buf, words, selftest::Pattern::kAddressInverted, first, result);
      }
    }
    // Leave the scratch area erased.
    if (err == ESP_OK) err = esp_partition_erase_range(part, base, region);
    feedWatchdog();
    if (err != ESP_OK) break;
  }
  heap_caps_free(buf);

  if (err != ESP_OK) {
    emit(r, bc::kFlashRw, Outcome::kFail, "flash error: %s", esp_err_to_name(err));
  } else {
    emit(r, bc::kFlashRw, result.errors == 0 ? Outcome::kPass : Outcome::kFail,
         "%lu sectors at start and end of '%s': %lu bad words",
         static_cast<unsigned long>(cfg::kFlashTestSectors), part->label,
         static_cast<unsigned long>(result.errors));
  }
}

void psramSize(Report& r) {
  if (!esp_psram_is_initialized()) {
    emit(r, bc::kPsramSize, Outcome::kFail, "PSRAM not detected");
    return;
  }
  const size_t size = esp_psram_get_size();
  emit(r, bc::kPsramSize, size >= cfg::kExpectedPsramBytes ? Outcome::kPass : Outcome::kFail,
       "%lu KiB, %lu KiB expected", static_cast<unsigned long>(size >> 10),
       static_cast<unsigned long>(cfg::kExpectedPsramBytes >> 10));
}

void psramPattern(Report& r, size_t bytes, bool full) {
  if (!esp_psram_is_initialized()) {
    emit(r, bc::kPsramRw, Outcome::kFail, "PSRAM not detected");
    return;
  }
  if (bytes == 0) bytes = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
  bytes &= ~static_cast<size_t>(3);
  uint32_t* buf =
      bytes > 0 ? static_cast<uint32_t*>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM)) : nullptr;
  if (buf == nullptr) {
    emit(r, bc::kPsramRw, Outcome::kFail, "could not allocate %lu bytes",
         static_cast<unsigned long>(bytes));
    return;
  }
  const int64_t t0 = esp_timer_get_time();
  size_t patterns = 0;
  const selftest::MemResult m = memTest(buf, bytes / sizeof(uint32_t), full, patterns);
  const unsigned long ms = static_cast<unsigned long>((esp_timer_get_time() - t0) / 1000);
  heap_caps_free(buf);
  if (m.errors == 0) {
    emit(r, bc::kPsramRw, Outcome::kPass, "%lu KiB, %u patterns, 0 bad words (%lu ms)",
         static_cast<unsigned long>(bytes >> 10), static_cast<unsigned>(patterns), ms);
  } else {
    emit(r, bc::kPsramRw, Outcome::kFail,
         "%lu bad words; first at +0x%lX: wrote 0x%08lX read 0x%08lX",
         static_cast<unsigned long>(m.errors),
         static_cast<unsigned long>(m.first_bad_index * sizeof(uint32_t)),
         static_cast<unsigned long>(m.expected), static_cast<unsigned long>(m.actual));
  }
}

void internalRam(Report& r) {
  const bool heap_ok = heap_caps_check_integrity_all(true);
  uint32_t* buf = static_cast<uint32_t*>(
      heap_caps_malloc(cfg::kInternalRamTestBytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  if (buf == nullptr) {
    emit(r, bc::kInternalRam, Outcome::kFail, "could not allocate %lu bytes",
         static_cast<unsigned long>(cfg::kInternalRamTestBytes));
    return;
  }
  size_t patterns = 0;
  const selftest::MemResult m =
      memTest(buf, cfg::kInternalRamTestBytes / sizeof(uint32_t), true, patterns);
  heap_caps_free(buf);
  const bool ok = heap_ok && m.errors == 0;
  emit(r, bc::kInternalRam, ok ? Outcome::kPass : Outcome::kFail,
       "heap %s, %lu KiB pattern test: %lu bad words, %lu KiB free",
       heap_ok ? "intact" : "CORRUPT",
       static_cast<unsigned long>(cfg::kInternalRamTestBytes >> 10),
       static_cast<unsigned long>(m.errors),
       static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) >> 10));
}

void efuse(Report& r) {
  uint8_t mac[6] = {};
  const esp_err_t mac_err = esp_efuse_mac_get_default(mac);
  const esp_err_t coding_err = esp_efuse_check_errors();
  const bool ok = mac_err == ESP_OK && coding_err == ESP_OK;
  emit(r, bc::kEfuse, simTolerant(ok ? Outcome::kPass : Outcome::kFail),
       "MAC %02X:%02X:%02X:%02X:%02X:%02X (%s), block 0 %s", mac[0], mac[1], mac[2], mac[3],
       mac[4], mac[5], mac_err == ESP_OK ? "CRC ok" : esp_err_to_name(mac_err),
       coding_err == ESP_OK ? "ok" : "CODING ERROR");
}

void nvsReadWrite(Report& r) {
  Preferences prefs;
  if (!prefs.begin(cfg::kNvsNamespace, false)) {
    emit(r, bc::kNvs, Outcome::kFail, "could not open NVS namespace '%s'", cfg::kNvsNamespace);
    return;
  }
  const uint32_t probe = esp_random();
  const bool wrote = prefs.putUInt(cfg::kNvsKeyProbe, probe) == sizeof(uint32_t);
  const bool read_ok = prefs.getUInt(cfg::kNvsKeyProbe, ~probe) == probe;
  const bool removed = prefs.remove(cfg::kNvsKeyProbe);
  const size_t free_entries = prefs.freeEntries();
  prefs.end();
  const bool ok = wrote && read_ok && removed;
  emit(r, bc::kNvs, ok ? Outcome::kPass : Outcome::kFail, "write %s, read back %s, %lu free entries",
       wrote ? "ok" : "FAILED", read_ok ? "ok" : "WRONG", static_cast<unsigned long>(free_entries));
}

void nvsFromBoot(Report& r, const BootInfo& boot) {
  emit(r, bc::kNvs, boot.nvs_ok ? Outcome::kPass : Outcome::kFail, "boot counter %s (boot #%lu)",
       boot.nvs_ok ? "saved" : "NOT saved", static_cast<unsigned long>(boot.boot_count));
}

// ---------------------------------------------------------------------------
// GPIO and ADC (bare board)
// ---------------------------------------------------------------------------
void gpio(Report& r) {
  ItemList pull_bad;
  ItemList shorts;
  ItemList jumper_bad;

  for (uint8_t pin : pins::kBringUpGpioPins) {
    pinMode(pin, INPUT_PULLUP);
    settle();
    const bool high = digitalRead(pin) == HIGH;
    pinMode(pin, INPUT_PULLDOWN);
    settle();
    const bool low = digitalRead(pin) == LOW;
    if (!high || !low) pull_bad.add("%u%s", pin, !high ? "(stuck low)" : "(stuck high)");
  }
  feedWatchdog();

  // Pin-to-pin shorts (solder bridges): with every pin pulled up, drive one
  // low at a time; any other pin that follows it is shorted to it.
  for (uint8_t pin : pins::kBringUpGpioPins) pinMode(pin, INPUT_PULLUP);
  settle();
  constexpr size_t n = sizeof(pins::kBringUpGpioPins);
  for (size_t i = 0; i < n; ++i) {
    const uint8_t driven = pins::kBringUpGpioPins[i];
    pinMode(driven, OUTPUT);
    digitalWrite(driven, LOW);
    settle();
    for (size_t j = i + 1; j < n; ++j) {
      const uint8_t other = pins::kBringUpGpioPins[j];
      if (digitalRead(other) == LOW) shorts.add("%u-%u", driven, other);
    }
    pinMode(driven, INPUT_PULLUP);
  }
  for (uint8_t pin : pins::kBringUpGpioPins) pinMode(pin, INPUT);
  feedWatchdog();

  // Jumpers: input-only pins (no pulls) must follow their driven partner.
  for (const auto& j : pins::kBringUpJumpers) {
    const uint8_t out = j[0];
    const uint8_t in = j[1];
    pinMode(in, INPUT);
    pinMode(out, OUTPUT);
    digitalWrite(out, LOW);
    settle();
    const bool reads_low = digitalRead(in) == LOW;
    digitalWrite(out, HIGH);
    settle();
    const bool reads_high = digitalRead(in) == HIGH;
    digitalWrite(out, LOW);
    pinMode(out, INPUT);
    if (selftest::judgeJumper(reads_low, reads_high) != Outcome::kPass) {
      jumper_bad.add("%u-%u", out, in);
    }
  }
  // The relay drive pin ends low, as in the main firmware.
  pinMode(pins::kRelayDrive, OUTPUT);
  digitalWrite(pins::kRelayDrive, LOW);
  feedWatchdog();

  const bool ok = pull_bad.count() == 0 && shorts.count() == 0 && jumper_bad.count() == 0;
  if (ok) {
    emit(r, bc::kGpio, Outcome::kPass, "%u pins: pulls work, no shorts; %u jumpers follow",
         static_cast<unsigned>(n), static_cast<unsigned>(sizeof(pins::kBringUpJumpers) /
                                                         sizeof(pins::kBringUpJumpers[0])));
  } else {
    emit(r, bc::kGpio, Outcome::kFail, "pull fail GPIO [%s] shorts [%s] jumpers not following [%s]",
         pull_bad.str(), shorts.str(), jumper_bad.str());
  }
}

void adc(Report& r) {
  ItemList bad;
  float worst_low = 0.0f;
  float worst_high = 1.0e6f;
  for (uint8_t pin : pins::kBringUpAdcPins) {
    uint8_t driver = 0xFF;
    for (const auto& j : pins::kBringUpJumpers) {
      if (j[1] == pin) driver = j[0];
    }
    pinMode(driver, OUTPUT);
    digitalWrite(driver, LOW);
    settle();
    const float low = averageMv(pin);
    digitalWrite(driver, HIGH);
    settle();
    const float high = averageMv(pin);
    digitalWrite(driver, LOW);
    pinMode(driver, INPUT);
    if (low > worst_low) worst_low = low;
    if (high < worst_high) worst_high = high;
    if (selftest::judgeAdcPulls(low, high, cfg::kAdcJumperLowMaxMv, cfg::kAdcJumperHighMinMv) !=
        Outcome::kPass) {
      bad.add("%u(%.0f/%.0f)", pin, static_cast<double>(low), static_cast<double>(high));
    }
  }
  feedWatchdog();
  if (bad.count() == 0) {
    emit(r, bc::kAdc, Outcome::kPass, "%u ADC1 pin(s) through the jumper: low max %.0f mV, high min %.0f mV",
         static_cast<unsigned>(sizeof(pins::kBringUpAdcPins)), static_cast<double>(worst_low),
         static_cast<double>(worst_high));
  } else {
    emit(r, bc::kAdc, simTolerant(Outcome::kFail),
         "GPIO(mV low/high) [%s] - check the GPIO11-GPIO10 jumper",
         bad.str());
  }
}

// ---------------------------------------------------------------------------
// CAN
// ---------------------------------------------------------------------------
void canLoopback(Report& r) {
  char why[64] = {};
  CanProbe probe;
  if (!probe.open(true, why, sizeof(why))) {
    emit(r, bc::kCanLoopback, Outcome::kFail, "%s", why);
    return;
  }
  uint32_t echoed = 0;
  uint32_t corrupted = 0;
  uint32_t sent_ok = 0;  // the controller finished sending (TX done)
  const char* stage = "";  // where it stopped, for the console
  for (uint8_t i = 0; i < cfg::kCanCheckFrames; ++i) {
    const p914::CanFrame sent = loopbackFrame(i);
    bool acked = false;  // self-test mode needs no ACK: judged by the echo
    if (!probe.send(sent, acked)) {
      stage = probe.lastFail() == CanProbe::SendFail::kRefused ? ", transmit refused"
                                                               : ", transmit never completed";
      break;
    }
    ++sent_ok;
    p914::CanFrame got;
    if (!probe.receiveId(sent.id, got, cfg::kCanCheckTimeoutMs)) {
      stage = ", sent but nothing received";
      continue;
    }
    if (sameFrame(sent, got)) {
      ++echoed;
    } else {
      ++corrupted;
    }
  }
  probe.close();
  const uint32_t errors = g_probe_errors;

  Outcome o = Outcome::kPass;
  if (echoed < cfg::kCanCheckFrames) {
    o = Outcome::kFail;
  } else if (errors > 0) {
    o = Outcome::kWarn;
  }
  // Wokwi models the TWAI controller only in part: there a failure is
  // shown as a warning so the rest of the firmware can still be tried.
  const char* hint = "";
  if (o == Outcome::kFail) {
    hint = cfg::kSimulator ? " - simulator: CAN not fully modelled"
                           : " - check the GPIO47-GPIO48 jumper or the transceiver";
  }
  emit(r, bc::kCanLoopback, simTolerant(o),
       "%lu/%lu frames echoed (%lu sent), %lu corrupted, %lu bus errors%s%s",
       static_cast<unsigned long>(echoed), static_cast<unsigned long>(cfg::kCanCheckFrames),
       static_cast<unsigned long>(sent_ok), static_cast<unsigned long>(corrupted),
       static_cast<unsigned long>(errors), echoed < cfg::kCanCheckFrames ? stage : "", hint);
}

void canBus(Report& r) {
  char why[64] = {};
  CanProbe probe;
  if (!probe.open(false, why, sizeof(why))) {
    emit(r, bc::kCanBus, Outcome::kFail, "%s", why);
    return;
  }
  // Our own heartbeat ID, state "booting": legal on a live bus.
  p914::Heartbeat hb;
  hb.uptime_s = static_cast<uint32_t>(esp_timer_get_time() / 1000000);
  hb.node_state = p914::NodeState::kBooting;
  p914::CanFrame f;
  p914::packHeartbeat(cfg::kNodeId, hb, f);
  bool acked = false;
  probe.send(f, acked);

  uint8_t heard = 0;
  const int64_t deadline =
      esp_timer_get_time() + static_cast<int64_t>(cfg::kCanBusListenMs) * 1000;
  p914::CanFrame rx;
  while (esp_timer_get_time() < deadline) {
    if (!probe.receive(rx, 100)) {
      feedWatchdog();
      continue;
    }
    uint8_t node = 0;
    p914::Heartbeat other;
    if (p914::decodeHeartbeat(rx, node, other) && node != cfg::kNodeId) {
      heard = static_cast<uint8_t>(heard | (1u << node));
    }
  }
  probe.close();

  ItemList nodes;
  for (uint8_t n = 1; n <= p914::kNodeMax; ++n) {
    if (heard & (1u << n)) nodes.add("%c", static_cast<char>('A' + n - 1));
  }
  const Outcome o = selftest::judgeCanBus(acked, heard);
  emit(r, bc::kCanBus, o, "frame %s; heard nodes [%s]%s", acked ? "acknowledged" : "NOT acknowledged",
       nodes.str(),
       o == Outcome::kWarn ? " - normal with no other node on the bench"
       : o == Outcome::kFail ? " - other nodes are there but our TX does not reach them"
                             : "");
}

// ---------------------------------------------------------------------------
// Supply, resets, bring-up record
// ---------------------------------------------------------------------------
void resetHistory(Report& r, const BootInfo& boot) {
  const Outcome o = selftest::judgeResetStreak(boot.reset_streak, cfg::kResetStreakFail);
#if CONFIG_ESP_BROWNOUT_DET
  const char* bod = "brownout detector on";
#else
  const char* bod = "brownout detector OFF";
#endif
  emit(r, bc::kResetHistory, o, "last reset %s, %u abnormal in a row, %lu brownouts ever, %s",
       resetReasonName(boot.reset_reason), boot.reset_streak,
       static_cast<unsigned long>(boot.brownouts), bod);
}

void bringUpRecord(Report& r, const BootInfo& boot, bool required) {
  const Outcome o =
      selftest::judgeBringUpRecord(boot.bringup_version, cfg::kBringUpMinVersion, required);
  if (o == Outcome::kPass) {
    emit(r, bc::kBringUpRecord, o, "bring-up v%u passed on this board", boot.bringup_version);
  } else if (o == Outcome::kFail) {
    emit(r, bc::kBringUpRecord, o,
         "no bring-up pass (v%u or later) on this board - flash the bring-up firmware first",
         cfg::kBringUpMinVersion);
  } else {
    skip(r, bc::kBringUpRecord, "not required in bench mode (CAN loopback)");
  }
}

// ---------------------------------------------------------------------------
// Modem
// ---------------------------------------------------------------------------
namespace {

// Send "AT" every kModemAtRetryMs until "OK" comes back or `timeout_ms` ends.
bool modemAnswers(HardwareSerial& port, uint32_t timeout_ms) {
  char line[16] = {};
  size_t len = 0;
  const int64_t deadline = esp_timer_get_time() + static_cast<int64_t>(timeout_ms) * 1000;
  int64_t next_at = 0;
  while (esp_timer_get_time() < deadline) {
    const int64_t now = esp_timer_get_time();
    if (now >= next_at) {
      port.print("AT\r\n");
      next_at = now + static_cast<int64_t>(cfg::kModemAtRetryMs) * 1000;
    }
    while (port.available() > 0) {
      const int c = port.read();
      if (c == '\r' || c == '\n') {
        line[len] = '\0';
        if (strcmp(line, "OK") == 0) return true;
        len = 0;
      } else if (len + 1 < sizeof(line)) {
        line[len++] = static_cast<char>(c);
      }
    }
    vTaskDelay(pdMS_TO_TICKS(10));
    feedWatchdog();
  }
  return false;
}

}  // namespace

selftest::Outcome powerChip(bool required) {
  bool found = pmu::present();
  if (!found) found = pmu::begin();
  pmu::Status st;
  const bool read = found && pmu::status(st);
  const Outcome o = selftest::judgePmu(found, read && st.vbus_in, required);
  if (!found) {
    Serial.printf("  [%s] %-15s AXP2101 did not answer on I2C (SDA %u, SCL %u)\r\n",
                  selftest::outcomeName(o), "pmu", pins::kPmuSda, pins::kPmuScl);
  } else {
    Serial.printf("  [%s] %-15s AXP2101 found: VBUS %s %u mV, battery %s\r\n",
                  selftest::outcomeName(o), "pmu", st.vbus_in ? "in" : "NOT seen",
                  static_cast<unsigned>(st.vbus_mv), st.battery ? "fitted" : "not fitted");
  }
  return o;
}

selftest::Outcome modem(bool required) {
  HardwareSerial& port = Serial1;
  port.begin(cfg::kModemBaud, SERIAL_8N1, pins::kModemRx, pins::kModemTx);
  // The power key toggles the modem, so first see whether it is already on
  // (the power chip keeps its rails on through a reset of the ESP32).
  bool answered = modemAnswers(port, 2000);
  bool pulsed = false;
  bool rails = true;
  if (!answered) {
    rails = pmu::present() && pmu::modemPowerOn();
    if (rails) {
      vTaskDelay(pdMS_TO_TICKS(cfg::kModemRailSettleMs));
      pinMode(pins::kModemPwrKey, OUTPUT);
      digitalWrite(pins::kModemPwrKey, LOW);
      vTaskDelay(pdMS_TO_TICKS(cfg::kModemPwrKeyLowMs));
      digitalWrite(pins::kModemPwrKey, HIGH);
      vTaskDelay(pdMS_TO_TICKS(cfg::kModemPwrKeyPulseMs));
      digitalWrite(pins::kModemPwrKey, LOW);
      pulsed = true;
      answered = modemAnswers(port, cfg::kModemAtTimeoutMs);
    }
  }
  port.end();
  const Outcome o = selftest::judgeModem(answered, required);
  Serial.printf("  [%s] %-15s %s%s\r\n", selftest::outcomeName(o), "modem",
                answered ? "SIM7080G answered AT"
                : !rails ? "modem supply could not be switched on (power chip)"
                         : "no answer to AT on GPIO 4/5",
                pulsed ? " (after a power-key pulse)" : "");
  return o;
}

void skip(Report& r, uint16_t check, const char* why) { emit(r, check, Outcome::kSkip, "%s", why); }

// ---------------------------------------------------------------------------
// Boot check
// ---------------------------------------------------------------------------
Report runBootCheck(const BootInfo& boot) {
  Report r;
  Serial.println("--- Node C board check (every boot) ---");
  const int64_t t0 = esp_timer_get_time();
  chip(r);
  flashSize(r);
  psramSize(r);
  psramPattern(r, cfg::kBootPsramTestBytes, false);
  internalRam(r);
  nvsFromBoot(r, boot);
  canLoopback(r);
  resetHistory(r, boot);
  bringUpRecord(r, boot, cfg::kRequireBringUpPass);
  Serial.printf("Board check: %s (%u pass, %u warn, %u fail, %u skipped) in %lu ms\r\n",
                selftest::verdictName(r.verdict()), static_cast<unsigned>(r.count(Outcome::kPass)),
                static_cast<unsigned>(r.count(Outcome::kWarn)),
                static_cast<unsigned>(r.count(Outcome::kFail)),
                static_cast<unsigned>(r.count(Outcome::kSkip)),
                static_cast<unsigned long>((esp_timer_get_time() - t0) / 1000));
  return r;
}

void listChecks(uint16_t mask, char* buf, size_t len) {
  if (len == 0) return;
  buf[0] = '\0';
  for (size_t i = 0; i < bc::kCount; ++i) {
    const uint16_t bit = static_cast<uint16_t>(1u << i);
    if ((mask & bit) == 0) continue;
    const size_t used = strlen(buf);
    snprintf(buf + used, len - used, "%s%s", used > 0 ? " " : "", selftest::checkName(bit));
  }
  if (buf[0] == '\0') snprintf(buf, len, "none");
}

}  // namespace board_checks
