#include "node_updates.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <string.h>

#include <update_hub.h>

#include "config.h"

namespace node_updates {
namespace {

FrameSink g_sink = nullptr;

portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;
ota::UpdateHub g_hub;  // under g_mux

// Web server task, and release() while that task does not exist.
uint8_t* g_file = nullptr;
size_t g_total = 0;
size_t g_got = 0;
uint8_t g_node = 0;
bool g_ready = false;  // complete and checked
ota::ImageScanner g_scanner;

ota::UpdateHub::State g_printed = ota::UpdateHub::State::kIdle;  // garage task

void freeFile() {
  heap_caps_free(g_file);
  g_file = nullptr;
  g_total = 0;
  g_got = 0;
  g_ready = false;
}

}  // namespace

void begin(FrameSink sink) { g_sink = sink; }

bool startUpload(uint8_t node, size_t total_bytes, const char** why) {
  if (!p914::takesUpdates(node)) {
    *why = "that board is not updated over Wi-Fi";
    return false;
  }
  if (active()) {
    *why = "another update is running";
    return false;
  }
  if (total_bytes <= cfg::kOtaSignatureBytes + ota::kRecordLen ||
      total_bytes > cfg::kNodeUpdateMaxBytes) {
    *why = "the file is empty or too big";
    return false;
  }
  freeFile();
  g_file = static_cast<uint8_t*>(heap_caps_malloc(total_bytes, MALLOC_CAP_SPIRAM));
  if (g_file == nullptr) {
    *why = "not enough free memory for the file";
    return false;
  }
  g_total = total_bytes;
  g_node = node;
  g_scanner = ota::ImageScanner(total_bytes - cfg::kOtaSignatureBytes);
  return true;
}

bool writeUpload(const uint8_t* data, size_t len) {
  if (g_file == nullptr || len > g_total - g_got) return false;
  memcpy(g_file + g_got, data, len);
  g_got += len;
  g_scanner.feed(data, len);
  return true;
}

bool finishUpload(uint16_t ssid_suffix, uint32_t now_ms, const char** why) {
  if (g_file == nullptr || g_got != g_total) {
    freeFile();
    *why = "the upload stopped before the end";
    return false;
  }
  // The node itself decides on the version and the signature; here only
  // whether the file was picked for the right node.
  ota::ImageInfo wanted;
  strlcpy(wanted.name, ota::imageNameOf(g_node), sizeof(wanted.name));
  strlcpy(wanted.chip, "esp32s3", sizeof(wanted.chip));
  ota::ImageInfo candidate;
  const ota::Verdict verdict = ota::checkImage(g_scanner, wanted, true, candidate);
  if (verdict != ota::Verdict::kOk) {
    freeFile();
    *why = ota::verdictName(verdict);
    return false;
  }
  g_ready = true;
  portENTER_CRITICAL(&g_mux);
  g_hub.offer(g_node, static_cast<uint32_t>(g_total), ssid_suffix, now_ms);
  portEXIT_CRITICAL(&g_mux);
  return true;
}

void abortUpload() { freeFile(); }

const uint8_t* image(uint8_t node, size_t& len) {
  if (!g_ready || node != g_node || !active()) return nullptr;
  len = g_total;
  return g_file;
}

void onFrame(const p914::CanFrame& frame, uint32_t now_ms) {
  portENTER_CRITICAL(&g_mux);
  g_hub.onFrame(frame, now_ms);
  portEXIT_CRITICAL(&g_mux);
}

void service(uint32_t now_ms) {
  p914::CanFrame frame;
  portENTER_CRITICAL(&g_mux);
  const bool send = g_hub.poll(now_ms, frame);
  const ota::UpdateHub copy = g_hub;
  portEXIT_CRITICAL(&g_mux);
  if (send && g_sink != nullptr) g_sink(frame);
  if (copy.state() == g_printed) return;
  g_printed = copy.state();
  char text[192];
  copy.describe(text, sizeof(text));
  if (text[0] != '\0') Serial.printf("[OTA] %s\r\n", text);
}

bool active() {
  portENTER_CRITICAL(&g_mux);
  const bool a = g_hub.active();
  portEXIT_CRITICAL(&g_mux);
  return a;
}

bool inProgress() {
  portENTER_CRITICAL(&g_mux);
  const bool p = g_hub.active() || g_hub.state() == ota::UpdateHub::State::kRestarting;
  portEXIT_CRITICAL(&g_mux);
  return p;
}

void describe(char* out, size_t cap) {
  portENTER_CRITICAL(&g_mux);
  const ota::UpdateHub copy = g_hub;
  portEXIT_CRITICAL(&g_mux);
  copy.describe(out, cap);
}

void release() {
  portENTER_CRITICAL(&g_mux);
  g_hub.stop();
  portEXIT_CRITICAL(&g_mux);
  freeFile();
}

}  // namespace node_updates
