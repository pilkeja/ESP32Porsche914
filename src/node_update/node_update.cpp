#include "node_update.h"

#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_http_client.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <stdio.h>
#include <string.h>

#include <atomic>

#include <auth.h>
#include <garage.h>
#include <update_hub.h>

#include "../node_a/ota_update.h"

namespace node_update {
namespace {

using p914::UpdateFail;
using p914::UpdateStage;

constexpr const char* kNvsNamespace = "garage";  // same names as on Node A
constexpr const char* kKeyWifiPass = "wifi_pass";

constexpr uint32_t kPeriodMs = 100;
constexpr uint32_t kJoinMs = 20000;       // join the hotspot, or give up
constexpr uint32_t kStallMs = 10000;      // no data this long ends the download
constexpr uint32_t kStatusMs = 1000;      // status reply while busy
constexpr int kHttpTimeoutMs = 2000;      // well inside the 5 s task watchdog
constexpr size_t kChunkBytes = 4096;
constexpr uint8_t kNewsRepeats = 3;       // tell Node A about a kept / rolled back firmware
constexpr uint32_t kNewsDelayMs = 5000;   // after boot, once Node A hears us
constexpr uint32_t kConsolePeriodMs = 50;

Config g_config;
portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;
p914::UpdateOffer g_offer;            // under g_mux
bool g_offered = false;               // under g_mux
std::atomic<bool> g_busy{false};
std::atomic<bool> g_expect_secret{false};  // console task only writes it

// Update task only.
uint8_t g_chunk[kChunkBytes];
uint32_t g_last_status_ms = 0;

uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

bool safe() { return g_config.board_ok && g_config.safe != nullptr && g_config.safe(); }

void sendStatus(UpdateStage stage, UpdateFail fail = UpdateFail::kNone, uint8_t percent = 0) {
  g_last_status_ms = nowMs();
  if (g_config.send == nullptr) return;
  p914::UpdateStatus s;
  s.stage = stage;
  s.fail = fail;
  s.percent = percent;
  p914::CanFrame f;
  p914::packReply(p914::makeUpdateStatus(g_config.node, s), f);
  g_config.send(f);
}

void repeatStatus(UpdateStage stage, uint8_t percent = 0) {
  if (nowMs() - g_last_status_ms >= kStatusMs) sendStatus(stage, UpdateFail::kNone, percent);
}

void radioOff() {
  WiFi.STA.end();
  WiFi.mode(WIFI_OFF);
}

UpdateFail failOf(ota_update::Result r, ota::Verdict v) {
  switch (r) {
    case ota_update::Result::kNoKey: return UpdateFail::kNoKey;
    case ota_update::Result::kBadSize: return UpdateFail::kWrongFile;
    case ota_update::Result::kIncomplete: return UpdateFail::kDownload;
    case ota_update::Result::kBadSignature: return UpdateFail::kBadSignature;
    case ota_update::Result::kRejected:
      return v == ota::Verdict::kNotNewer ? UpdateFail::kNotNewer : UpdateFail::kWrongFile;
    default: return UpdateFail::kFlash;
  }
}

UpdateFail join(uint16_t ssid_suffix) {
  char pass[garage::kWifiPassMax + 1] = {};
  Preferences prefs;
  if (prefs.begin(kNvsNamespace, true)) {
    if (prefs.isKey(kKeyWifiPass)) prefs.getString(kKeyWifiPass, pass, sizeof(pass));
    prefs.end();
  }
  if (!garage::validWifiPassword(pass)) return UpdateFail::kNoPassword;
  char ssid[garage::kSsidLen + 1];
  snprintf(ssid, sizeof(ssid), "P914-%04X", ssid_suffix);
  WiFi.persistent(false);  // never copy the password into the Wi-Fi driver's own NVS
  const bool started = WiFi.STA.begin() && WiFi.STA.connect(ssid, pass);
  auth::wipe(pass, sizeof(pass));
  if (!started) return UpdateFail::kJoin;
  const uint32_t start = nowMs();
  while (!WiFi.STA.hasIP()) {
    if (!safe()) return UpdateFail::kEngine;
    if (nowMs() - start >= kJoinMs) return UpdateFail::kJoin;
    esp_task_wdt_reset();
    repeatStatus(UpdateStage::kJoining);
    vTaskDelay(pdMS_TO_TICKS(kPeriodMs));
  }
  return UpdateFail::kNone;
}

// Read the body into the spare app slot.
UpdateFail receive(esp_http_client_handle_t client, uint32_t bytes) {
  uint32_t got = 0;
  uint32_t last_data = nowMs();
  while (got < bytes) {
    esp_task_wdt_reset();
    if (!safe()) return UpdateFail::kEngine;
    const uint32_t left = bytes - got;
    const int n = esp_http_client_read(client, reinterpret_cast<char*>(g_chunk),
                                       static_cast<int>(left < kChunkBytes ? left : kChunkBytes));
    if (n > 0) {
      if (!ota_update::writeUpload(g_chunk, static_cast<size_t>(n))) return UpdateFail::kFlash;
      got += static_cast<uint32_t>(n);
      last_data = nowMs();
    } else if (n != -ESP_ERR_HTTP_EAGAIN || nowMs() - last_data >= kStallMs) {
      return UpdateFail::kDownload;
    }
    repeatStatus(UpdateStage::kDownloading,
                 static_cast<uint8_t>(static_cast<uint64_t>(got) * 100u / bytes));
  }
  return UpdateFail::kNone;
}

UpdateFail download(uint32_t bytes) {
  char url[64];
  snprintf(url, sizeof(url), "http://%s/fw?node=%c", WiFi.STA.gatewayIP().toString().c_str(),
           g_config.node == p914::kNodeDash ? 'b' : 'e');
  esp_http_client_config_t http = {};
  http.url = url;
  http.timeout_ms = kHttpTimeoutMs;
  esp_http_client_handle_t client = esp_http_client_init(&http);
  if (client == nullptr) return UpdateFail::kDownload;
  UpdateFail fail = UpdateFail::kDownload;
  if (esp_http_client_open(client, 0) == ESP_OK && esp_http_client_fetch_headers(client) >= 0 &&
      esp_http_client_get_status_code(client) == 200) {
    ota_update::Result why = ota_update::Result::kOk;
    if (!ota_update::startUpload(bytes, why)) {
      fail = failOf(why, ota::Verdict::kOk);
    } else {
      fail = receive(client, bytes);
      if (fail != UpdateFail::kNone) ota_update::abortUpload();
    }
  }
  esp_http_client_cleanup(client);  // closes the connection too
  return fail;
}

void run(const p914::UpdateOffer& offer) {
  UpdateFail fail = UpdateFail::kNone;
  if (!g_config.board_ok) {
    fail = UpdateFail::kBoardFailed;
  } else if (!safe()) {
    fail = UpdateFail::kEngine;
  } else if (!ota_update::status().key_built_in) {
    fail = UpdateFail::kNoKey;
  }
  if (fail == UpdateFail::kNone) {
    sendStatus(UpdateStage::kJoining);
    Serial.printf("[OTA] Node A offers a new firmware (%lu bytes): joining its hotspot\r\n",
                  static_cast<unsigned long>(offer.image_bytes));
    fail = join(offer.ssid_suffix);
    if (fail == UpdateFail::kNone) {
      sendStatus(UpdateStage::kDownloading);
      fail = download(offer.image_bytes);
    }
    radioOff();
  }
  esp_task_wdt_reset();
  if (fail == UpdateFail::kNone) {
    ota::Verdict verdict = ota::Verdict::kNoRecord;
    ota::ImageInfo candidate;
    const ota_update::Result r = ota_update::finishUpload(verdict, candidate);
    if (r != ota_update::Result::kOk) fail = failOf(r, verdict);
  }
  if (fail != UpdateFail::kNone) {
    sendStatus(UpdateStage::kFailed, fail);
    Serial.printf("[OTA] not installed: %s\r\n", ota::updateFailName(fail));
    return;
  }
  sendStatus(UpdateStage::kRestarting);
  Serial.println("[OTA] restarting into the new firmware");
  Serial.flush();
  vTaskDelay(pdMS_TO_TICKS(200));  // let the status frame out
  esp_restart();
}

// After a restart: tell Node A how the last update ended.
class News {
 public:
  void begin(bool pending, bool rolled_back) {
    pending_ = pending;
    if (!pending && rolled_back) tell(UpdateStage::kRolledBack);
  }
  void service(uint32_t uptime_ms, bool still_pending) {
    if (pending_ && !still_pending) {
      pending_ = false;
      tell(UpdateStage::kKept);
    }
    if (left_ == 0 || uptime_ms < kNewsDelayMs || nowMs() - g_last_status_ms < kStatusMs) return;
    --left_;
    sendStatus(stage_);
  }

 private:
  void tell(UpdateStage stage) {
    stage_ = stage;
    left_ = kNewsRepeats;
  }
  bool pending_ = false;
  UpdateStage stage_ = UpdateStage::kIdle;
  uint8_t left_ = 0;
};

News g_news;

bool savePassword(const char* pass) {
  if (!garage::validWifiPassword(pass)) return false;
  Preferences prefs;
  if (!prefs.begin(kNvsNamespace, false)) return false;
  const bool ok = prefs.putString(kKeyWifiPass, pass) == strlen(pass);
  prefs.end();
  return ok;
}

bool passwordSet() {
  Preferences prefs;
  if (!prefs.begin(kNvsNamespace, true)) return false;
  const bool set = prefs.isKey(kKeyWifiPass);
  prefs.end();
  return set;
}

void printOta() {
  const ota_update::Status st = ota_update::status();
  char build[24];
  ota::formatBuild(st.running.build, build, sizeof(build));
  Serial.printf("Firmware: %s build %s from %s%s%s%s\r\n", st.running.name, build, st.partition,
                st.key_built_in ? "" : " | no signing key built in: updates are refused",
                st.pending_verify ? " | new: confirming after 60 s" : "",
                st.rolled_back ? " | an earlier update was rolled back" : "");
}

}  // namespace

void begin(const ota::Record& self, const Config& config) {
  g_config = config;
  ota_update::begin(self, config.board_ok, config.can_ok);
  const ota_update::Status st = ota_update::status();
  g_news.begin(st.pending_verify, st.rolled_back);
  WiFi.persistent(false);  // the radio stays off until Node A offers an update
}

void onFrame(const p914::CanFrame& frame) {
  p914::Command c;
  p914::UpdateOffer offer;
  if (!p914::decodeCommand(frame, c) || !p914::decodeUpdateOffer(c, offer) ||
      offer.target != g_config.node || g_busy) {
    return;
  }
  portENTER_CRITICAL(&g_mux);
  g_offer = offer;
  g_offered = true;
  portEXIT_CRITICAL(&g_mux);
}

void task(void*) {
  if (esp_task_wdt_add(nullptr) != ESP_OK) {
    Serial.println("WARNING: task 'update' could not subscribe to the watchdog");
  }
  TickType_t last_wake = xTaskGetTickCount();
  for (;;) {
    vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(kPeriodMs));
    esp_task_wdt_reset();
    const uint32_t now = nowMs();
    ota_update::service(now);
    g_news.service(now, ota_update::status().pending_verify);
    portENTER_CRITICAL(&g_mux);
    const bool offered = g_offered;
    const p914::UpdateOffer offer = g_offer;
    g_offered = false;
    g_busy = offered;
    portEXIT_CRITICAL(&g_mux);
    if (!offered) continue;
    run(offer);  // restarts the node when it worked
    g_busy = false;
    last_wake = xTaskGetTickCount();
  }
}

bool expectsSecret() { return g_expect_secret; }

bool consoleLine(char* line, size_t cap) {
  if (g_expect_secret) {
    g_expect_secret = false;
    const bool ok = savePassword(line);
    auth::wipe(line, cap);
    Serial.println(ok ? "Hotspot password saved."
                      : "Not saved: it must be 12-63 printable characters.");
    return true;
  }
  if (strcmp(line, "wifi pass set") == 0) {
    g_expect_secret = true;
    Serial.println("Type Node A's hotspot password (12-63 characters) and press Enter. It is not "
                   "shown.");
  } else if (strcmp(line, "wifi") == 0 || strcmp(line, "wifi status") == 0) {
    Serial.printf("Wi-Fi: %s. Used only to fetch an update from Node A. Hotspot password %s.\r\n",
                  g_busy ? "updating" : "off", passwordSet() ? "set" : "NOT SET (wifi pass set)");
  } else if (strcmp(line, "ota") == 0 || strcmp(line, "ota status") == 0) {
    printOta();
  } else if (strcmp(line, "ota allow-downgrade") == 0) {
    ota_update::allowDowngrade();
    Serial.println("The next update may be an older build.");
  } else {
    return false;
  }
  return true;
}

void consoleTask(void*) {
  if (esp_task_wdt_add(nullptr) != ESP_OK) {
    Serial.println("WARNING: task 'console' could not subscribe to the watchdog");
  }
  char line[garage::kWifiPassMax + 1] = {};
  size_t len = 0;
  bool overflow = false;
  TickType_t last_wake = xTaskGetTickCount();
  for (;;) {
    vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(kConsolePeriodMs));
    esp_task_wdt_reset();
    while (Serial.available() > 0) {
      const int c = Serial.read();
      if (c < 0) break;
      if (c != '\r' && c != '\n') {
        if (len < sizeof(line) - 1) {
          line[len++] = static_cast<char>(c);
        } else {
          overflow = true;
        }
        continue;
      }
      if (overflow) {
        g_expect_secret = false;
        auth::wipe(line, sizeof(line));
        Serial.println("Line too long, ignored.");
      } else if (len > 0) {
        line[len] = '\0';
        if (!expectsSecret()) Serial.printf("> %s\r\n", line);
        if (!consoleLine(line, sizeof(line))) {
          Serial.println("Commands: wifi status | wifi pass set | ota status | "
                         "ota allow-downgrade");
        }
      }
      len = 0;
      overflow = false;
    }
  }
}

}  // namespace node_update
