#include "ota_update.h"

#include <Arduino.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <stdio.h>
#include <string.h>

#include <atomic>

#include "config.h"

namespace {
// The public half of James's signing key, made by PlatformIO > Custom > "OTA:
// make signing key" (tools/ota_tools.py) and kept outside the project. A
// build without it refuses every update.
#if __has_include(<p914_ota_public_key.h>)
#include <p914_ota_public_key.h>
constexpr bool kHasKey = true;
const uint8_t* keyPem() { return ota_key::kPublicKeyPem; }
size_t keyLen() { return ota_key::kPublicKeyLen; }
#else
constexpr bool kHasKey = false;
const uint8_t* keyPem() { return nullptr; }
size_t keyLen() { return 0; }
#endif
}  // namespace

namespace ota_update {
namespace {

ota::ImageInfo g_running;
bool g_can_ok = false;

std::atomic<bool> g_pending{false};
std::atomic<bool> g_rolled_back{false};
std::atomic<bool> g_installed{false};
std::atomic<uint32_t> g_installed_build{0};
std::atomic<bool> g_downgrade{false};
char g_partition[17] = "?";

// Web server task only.
ota::ImageScanner g_scanner;
size_t g_total = 0;
bool g_uploading = false;

constexpr size_t kSignatureBytes = 512;  // Update library: signature padded to 512 bytes

}  // namespace

void begin(const ota::Record& self, bool board_ok, bool can_ok) {
  g_can_ok = can_ok;
  if (!ota::parseRecord(self.bytes, g_running)) {
    Serial.println("[OTA] WARNING: this firmware's own image record is damaged");
  }
  const esp_partition_t* running = esp_ota_get_running_partition();
  if (running != nullptr) snprintf(g_partition, sizeof(g_partition), "%s", running->label);
  g_rolled_back = esp_ota_get_last_invalid_partition() != nullptr;
  esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
  const bool pending = running != nullptr &&
                       esp_ota_get_state_partition(running, &state) == ESP_OK &&
                       state == ESP_OTA_IMG_PENDING_VERIFY;
  char build[24];
  ota::formatBuild(g_running.build, build, sizeof(build));
  Serial.printf("[OTA] running %s build %s from %s%s%s\r\n", g_running.name, build, g_partition,
                pending ? " (new: confirming after 60 s)" : "",
                g_rolled_back ? "; an earlier update was rolled back" : "");
  if (!kHasKey) {
    Serial.println("[OTA] no signing key built in: firmware updates are refused");
  }
  if (pending && !board_ok) {
    Serial.println("[OTA] new firmware FAILED the board check: rolling back to the previous one");
    Serial.flush();
    esp_ota_mark_app_invalid_rollback_and_reboot();  // restarts; returns only on error
  }
  g_pending = pending;
}

void service(uint32_t uptime_ms) {
  if (!g_pending) return;
  if (!g_can_ok && uptime_ms >= cfg::kOtaGiveUpMs) {
    Serial.println("[OTA] new firmware never started CAN: rolling back to the previous one");
    Serial.flush();
    esp_ota_mark_app_invalid_rollback_and_reboot();
    return;
  }
  if (g_can_ok && uptime_ms >= cfg::kOtaConfirmMs) {
    if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
      g_pending = false;
      Serial.println("[OTA] new firmware confirmed: it ran 60 s with the board check passed and "
                     "CAN up. The previous firmware is no longer used.");
    }
  }
}

Status status() {
  Status s = {};
  s.running = g_running;
  snprintf(s.partition, sizeof(s.partition), "%s", g_partition);
  s.key_built_in = kHasKey;
  s.pending_verify = g_pending;
  s.rolled_back = g_rolled_back;
  s.installed = g_installed;
  s.installed_build = g_installed_build;
  s.downgrade_allowed = g_downgrade;
  return s;
}

bool startUpload(size_t total_bytes, Result& why) {
  if (!kHasKey) {
    why = Result::kNoKey;
    return false;
  }
  // Built once, at the first update (the verifier parses the key).
  static UpdaterECDSAVerifier verifier(keyPem(), keyLen(), HASH_SHA256);
  if (g_uploading || Update.isRunning()) {
    why = Result::kBusy;
    return false;
  }
  const esp_partition_t* next = esp_ota_get_next_update_partition(nullptr);
  if (total_bytes <= kSignatureBytes + ota::kRecordLen || next == nullptr ||
      total_bytes > next->size) {
    why = Result::kBadSize;
    return false;
  }
  if (!Update.installSignature(&verifier) || !Update.begin(total_bytes, U_FLASH)) {
    Serial.printf("[OTA] could not start: %s\r\n", Update.errorString());
    why = Result::kStartFailed;
    return false;
  }
  g_scanner = ota::ImageScanner(total_bytes - kSignatureBytes);
  g_total = total_bytes;
  g_uploading = true;
  g_installed = false;
  Serial.printf("[OTA] receiving %lu bytes into %s\r\n", static_cast<unsigned long>(total_bytes),
                next->label);
  return true;
}

bool writeUpload(const uint8_t* data, size_t len) {
  if (!g_uploading) return false;
  g_scanner.feed(data, len);
  // Update.write() takes a non-const buffer but does not change it.
  return Update.write(const_cast<uint8_t*>(data), len) == len;
}

void abortUpload() {
  if (!g_uploading) return;
  Update.abort();
  g_uploading = false;
  Serial.println("[OTA] upload abandoned; the running firmware is unchanged");
}

Result finishUpload(ota::Verdict& verdict, ota::ImageInfo& candidate) {
  verdict = ota::Verdict::kNoRecord;
  if (!g_uploading) return Result::kIncomplete;
  if (Update.progress() != g_total) {
    abortUpload();
    return Result::kIncomplete;
  }
  verdict = ota::checkImage(g_scanner, g_running, g_downgrade, candidate);
  if (verdict != ota::Verdict::kOk) {
    Update.abort();
    g_uploading = false;
    Serial.printf("[OTA] refused: %s\r\n", ota::verdictName(verdict));
    return Result::kRejected;
  }
  // Checks the signature, then the image, then makes the slot bootable.
  const bool ok = Update.end();
  g_uploading = false;
  if (!ok) {
    const bool sign = Update.getError() == UPDATE_ERROR_SIGN;
    Serial.printf("[OTA] refused: %s\r\n", Update.errorString());
    return sign ? Result::kBadSignature : Result::kFinishFailed;
  }
  g_downgrade = false;
  g_installed_build = candidate.build;
  g_installed = true;
  char build[24];
  ota::formatBuild(candidate.build, build, sizeof(build));
  Serial.printf("[OTA] installed build %s, signature OK. It starts at the next restart.\r\n", build);
  return Result::kOk;
}

const char* resultName(Result r) {
  switch (r) {
    case Result::kOk: return "installed";
    case Result::kNoKey: return "this firmware has no signing key built in, so it accepts no updates";
    case Result::kBusy: return "another update is running";
    case Result::kBadSize: return "wrong file size (empty, or bigger than the firmware slot)";
    case Result::kStartFailed: return "could not prepare the spare firmware slot";
    case Result::kWriteFailed: return "flash write failed";
    case Result::kIncomplete: return "the upload stopped before the end";
    case Result::kRejected: return "the file was refused";
    case Result::kBadSignature: return "bad signature: not signed with your key, or the file was changed";
    case Result::kFinishFailed: return "the new firmware did not check out";
  }
  return "?";
}

void allowDowngrade() { g_downgrade = true; }

}  // namespace ota_update
