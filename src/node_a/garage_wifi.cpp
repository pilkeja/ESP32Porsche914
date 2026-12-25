#include "garage_wifi.h"

#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_http_server.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <atomic>

#include <auth.h>

#include "config.h"
#include "logger.h"
#include "node_updates.h"
#include "ota_update.h"
#include "power_hold.h"
#include "settings.h"

namespace garage_wifi {
namespace {

constexpr const char* kNvsNamespace = "garage";
constexpr const char* kKeyWifiPass = "wifi_pass";
constexpr const char* kKeyWebRecord = "web_rec";
constexpr const char* kKeyChannel = "channel";

enum Command : uint8_t { kCmdNone = 0, kCmdOnHotspot, kCmdOnWokwi, kCmdOff };

// --- Set in begin() ---------------------------------------------------------
bool g_board_ok = false;
bool (*g_engine_turning)() = nullptr;

// --- Shared between tasks (32-bit atomics, or under g_mux) ------------------
std::atomic<uint8_t> g_command{kCmdNone};
std::atomic<bool> g_wifi_pass_set{false};
std::atomic<bool> g_web_pass_set{false};
std::atomic<uint8_t> g_channel{cfg::kGarageDefaultChannel};
std::atomic<uint32_t> g_gps_word{0xFFFFFFFFu};  // speed_kph_x10 | fix_type << 16
std::atomic<uint32_t> g_gps_ms{0};
std::atomic<bool> g_gps_seen{false};
std::atomic<bool> g_open{false};               // web page may serve (session on)
std::atomic<uint32_t> g_last_request_ms{0};    // last web request (Wokwi device count)
std::atomic<uint32_t> g_downloads{0};
std::atomic<uint32_t> g_logins_failed{0};
std::atomic<bool> g_restart{false};          // Restart clicked after an update

portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;
Status g_status = {};                 // under g_mux
auth::SecretRecord g_web_record;      // under g_mux

// --- Garage task only ---------------------------------------------------------
garage::Session g_session(garage::Limits{cfg::kGarageRequestMs, cfg::kGarageKeyOffSettleMs,
                                         cfg::kGarageEngineStoppedMs, cfg::kGarageIdleMs,
                                         cfg::kGarageMaxMs});
Network g_network = Network::kHotspot;
bool g_radio = false;
bool g_connected = false;
httpd_handle_t g_server = nullptr;

// --- Web server task only (cleared by the garage task while it is stopped) ----
char g_token[garage::kTokenHexLen + 1] = {};
auth::Lockout g_lockout(cfg::kGarageLoginStrikes, cfg::kGarageLockoutMs);
char g_notice[96] = {};            // one-shot message on the next page
uint8_t g_chunk[cfg::kGarageChunkBytes];
char g_line[512];
logger::LogFileInfo g_files[cfg::kGarageListMax];

// lib/p914_can carries these numbers to the dash.
static_assert(static_cast<uint8_t>(garage::Reason::kNoPasswords) ==
                  static_cast<uint8_t>(p914::WifiReason::kNoPasswords),
              "Wi-Fi reason numbers differ");
static_assert(static_cast<uint8_t>(garage::Reason::kMaxTime) ==
                  static_cast<uint8_t>(p914::WifiReason::kMaxTime),
              "Wi-Fi reason numbers differ");

std::atomic<bool> g_updating{false};  // a firmware file is arriving

uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

// ---------------------------------------------------------------------------
// Web page
// ---------------------------------------------------------------------------
constexpr const char* kStyle =
    "<style>body{font-family:sans-serif;margin:1em;max-width:46em}"
    "table{border-collapse:collapse;width:100%}td,th{padding:.35em;border-bottom:1px solid #ccc;"
    "text-align:left}button{padding:.4em .8em}.note{background:#ffe9a8;padding:.5em}"
    ".muted{color:#666}</style>";

esp_err_t sendf(httpd_req_t* req, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
esp_err_t sendf(httpd_req_t* req, const char* fmt, ...) {
  if (!g_open) return ESP_FAIL;  // session ending: stop sending at once
  va_list args;
  va_start(args, fmt);
  const int n = vsnprintf(g_line, sizeof(g_line), fmt, args);
  va_end(args);
  if (n < 0) return ESP_FAIL;
  const size_t len = static_cast<size_t>(n) < sizeof(g_line) ? static_cast<size_t>(n)
                                                             : sizeof(g_line) - 1;
  return httpd_resp_send_chunk(req, g_line, static_cast<ssize_t>(len));
}

esp_err_t sendRaw(httpd_req_t* req, const char* text) {
  if (!g_open) return ESP_FAIL;
  return httpd_resp_send_chunk(req, text, HTTPD_RESP_USE_STRLEN);
}

void noteRequest() { g_last_request_ms = nowMs(); }

void commonHeaders(httpd_req_t* req) {
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
  httpd_resp_set_hdr(req, "X-Frame-Options", "DENY");
}

bool loggedIn(httpd_req_t* req) {
  char value[garage::kTokenHexLen + 2] = {};
  size_t len = sizeof(value);
  if (httpd_req_get_cookie_val(req, garage::kCookieName, value, &len) != ESP_OK) return false;
  return garage::tokenMatches(value, g_token);
}

esp_err_t redirectHome(httpd_req_t* req) {
  commonHeaders(req);
  httpd_resp_set_status(req, "303 See Other");
  httpd_resp_set_hdr(req, "Location", "/");
  return httpd_resp_send(req, nullptr, 0);
}

// Read a small form body (login, delete). False if it is too long or did not
// arrive.
bool readBody(httpd_req_t* req, char* buf, size_t cap) {
  if (req->content_len == 0 || req->content_len >= cap) return false;
  size_t got = 0;
  uint8_t timeouts = 0;
  while (got < req->content_len) {
    const int n = httpd_req_recv(req, buf + got, req->content_len - got);
    if (n == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 2) continue;
    if (n <= 0) return false;
    got += static_cast<size_t>(n);
  }
  buf[got] = '\0';
  return true;
}

esp_err_t sendLoginPage(httpd_req_t* req) {
  commonHeaders(req);
  httpd_resp_set_type(req, "text/html");
  const uint32_t now = nowMs();
  sendf(req, "<!DOCTYPE html><html><head><meta name=viewport content=\"width=device-width\">"
             "<title>P914 Node A</title>%s</head><body><h2>P914 Node A: garage Wi-Fi</h2>",
        kStyle);
  if (g_notice[0] != '\0') {
    sendf(req, "<p class=note>%s</p>", g_notice);
    g_notice[0] = '\0';
  }
  if (g_lockout.locked(now)) {
    sendf(req, "<p class=note>Too many wrong passwords. Try again in %lu min.</p>",
          static_cast<unsigned long>(g_lockout.remainingMs(now) / 60000u + 1u));
  } else {
    sendf(req, "<form method=post action=/login><p>Web password: <input type=password name=pw "
               "autofocus autocomplete=current-password> <button>Log in</button></p></form>");
  }
  sendf(req, "</body></html>");
  return httpd_resp_send_chunk(req, nullptr, 0);
}

void formatSize(uint32_t bytes, char* out, size_t cap) {
  if (bytes >= 1024u * 1024u) {
    snprintf(out, cap, "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
  } else {
    snprintf(out, cap, "%.1f KB", static_cast<double>(bytes) / 1024.0);
  }
}

// Upload with a progress line; the page reloads to show the result.
constexpr const char* kUploadScript =
    "<script>function up(n){var f=document.getElementById('fw'+n).files[0];if(!f)return;"
    "var s=document.getElementById('st'+n);var x=new XMLHttpRequest();"
    "x.upload.onprogress=function(e){s.textContent='Uploading '+Math.round(100*e.loaded/e.total)+"
    "'%. Keep this page open.';};"
    "x.onload=function(){s.textContent=x.responseText;setTimeout(function(){location.reload();},1500);};"
    "x.onerror=function(){s.textContent='Upload failed: connection lost.';};"
    "x.open('POST','/ota?node='+n);x.send(f);s.textContent='Uploading...';}</script>";

void sendFirmwareSection(httpd_req_t* req, const ota_update::Status& ota_st) {
  sendf(req, "<h3>Firmware update: Node A (this board)</h3>");
  if (ota_st.pending_verify) {
    sendf(req, "<p class=note>This firmware is new: it is kept once it has run for 60 s. A reset "
               "before then goes back to the previous firmware.</p>");
  }
  if (ota_st.rolled_back) {
    sendf(req, "<p class=muted>An earlier update was rolled back.</p>");
  }
  if (!ota_st.key_built_in) {
    sendf(req, "<p class=note>This firmware has no signing key built in, so it accepts no "
               "updates. Make the key once (PlatformIO &gt; Custom &gt; OTA: make signing key), "
               "build, and flash it over USB.</p>");
    return;
  }
  if (ota_st.installed) {
    char build[24];
    ota::formatBuild(ota_st.installed_build, build, sizeof(build));
    sendf(req, "<p class=note>Build %s is installed and checked. It starts when Node A restarts."
               "</p><form method=post action=/restart><button>Restart now</button></form>",
          build);
    return;
  }
  sendf(req, "<p>Choose <b>firmware_signed.bin</b> from the build folder. Only files signed with "
             "your key, built for Node A and newer than this one are accepted.%s</p>",
        ota_st.downgrade_allowed ? " Older builds are allowed once (ota allow-downgrade)." : "");
  sendf(req, "<p><input type=file id=fwa accept=.bin> <button onclick=\"up('a')\">Install</button>"
             "</p><p id=sta></p>");
}

// Node B and Node E: the file goes to Node A, which hands it on.
void sendNodeUpdateSection(httpd_req_t* req) {
  sendf(req, "<h3>Firmware update: the other boards</h3>");
  char text[128];
  node_updates::describe(text, sizeof(text));
  if (text[0] != '\0') sendf(req, "<p class=note>%s</p>", text);
  if (node_updates::inProgress()) {
    sendRaw(req, "<p class=muted>This page refreshes by itself. Keep the key off and the power on."
                 "</p><script>setTimeout(function(){location.reload();},3000);</script>");
    return;
  }
  sendf(req, "<p>Choose the board's own <b>firmware_signed.bin</b>. The board fetches it from here "
             "and checks your signature itself.</p>");
  static constexpr struct {
    char id;
    const char* name;
  } kBoards[] = {{'b', "Dash (node_b)"}, {'e', "Knock node (node_e)"}};
  for (const auto& b : kBoards) {
    sendf(req, "<p>%s: <input type=file id=fw%c accept=.bin> <button onclick=\"up('%c')\">Install"
               "</button></p><p id=st%c></p>",
          b.name, b.id, b.id, b.id);
  }
}

esp_err_t sendMainPage(httpd_req_t* req) {
  commonHeaders(req);
  httpd_resp_set_type(req, "text/html");
  const Status st = status();
  const logger::Stats log = logger::stats();
  const ota_update::Status ota_st = ota_update::status();
  char build[24];
  ota::formatBuild(ota_st.running.build, build, sizeof(build));
  sendf(req, "<!DOCTYPE html><html><head><meta name=viewport content=\"width=device-width\">"
             "<title>P914 Node A</title>%s</head><body><h2>P914 Node A: SD card logs</h2>",
        kStyle);
  if (g_notice[0] != '\0') {
    sendf(req, "<p class=note>%s</p>", g_notice);
    g_notice[0] = '\0';
  }
  sendf(req, "<p class=muted>Firmware build %s (%s), CAN protocol %u. Logger: %s (%s), %lu KiB "
             "free. Wi-Fi closes in %lu min, or at once if the key goes on or the engine turns.</p>",
        build, ota_st.partition, p914::kProtocolVersion, logger::stateName(log.state),
        logger::detailName(log.detail), static_cast<unsigned long>(log.free_kib),
        static_cast<unsigned long>(st.remaining_s / 60u + 1u));

  size_t count = 0;
  size_t total = 0;
  logger::CardAccess a = logger::listLogs(g_files, cfg::kGarageListMax, count, total);
  const uint32_t give_up = nowMs() + cfg::kGarageCardRetryMs;
  while (a == logger::CardAccess::kBusy && static_cast<int32_t>(give_up - nowMs()) > 0) {
    vTaskDelay(pdMS_TO_TICKS(20));
    a = logger::listLogs(g_files, cfg::kGarageListMax, count, total);
  }
  if (a != logger::CardAccess::kOk) {
    sendf(req, "<p class=note>Cannot read the card: %s.</p>", logger::accessName(a));
  } else if (count == 0) {
    sendf(req, "<p>No logs on the card yet.</p>");
  } else {
    sendf(req, "<p>%u logs on the card%s. Newest first. Open a log with candump, SavvyCAN or "
               "python-can and decode it with docs/p914.dbc.</p>"
               "<table><tr><th>Log</th><th>Size</th><th>Note</th><th></th></tr>",
          static_cast<unsigned>(total), total > count ? " (only the newest are listed)" : "");
    for (size_t i = 0; i < count; ++i) {
      const logger::LogFileInfo& f = g_files[i];
      char size[16];
      formatSize(f.bytes, size, sizeof(size));
      char txt[64] = "-";
      if (f.has_info) {
        snprintf(txt, sizeof(txt), "<a href=\"/dl?f=LOG%05lu.TXT\">.TXT</a>",
                 static_cast<unsigned long>(f.number));
      }
      if (f.current) {
        sendf(req, "<tr><td><a href=\"/dl?f=LOG%05lu.LOG\">LOG%05lu.LOG</a></td><td>%s</td>"
                   "<td>%s</td><td>recording</td></tr>",
              static_cast<unsigned long>(f.number), static_cast<unsigned long>(f.number), size, txt);
      } else {
        sendf(req, "<tr><td><a href=\"/dl?f=LOG%05lu.LOG\">LOG%05lu.LOG</a></td><td>%s</td>"
                   "<td>%s</td><td><form method=post action=/delete "
                   "onsubmit=\"return confirm('Delete LOG%05lu.LOG and its note?')\">"
                   "<input type=hidden name=f value=LOG%05lu.LOG><button>Delete</button></form>"
                   "</td></tr>",
              static_cast<unsigned long>(f.number), static_cast<unsigned long>(f.number), size, txt,
              static_cast<unsigned long>(f.number), static_cast<unsigned long>(f.number));
      }
    }
    sendf(req, "</table>");
  }
  sendRaw(req, kUploadScript);
  sendFirmwareSection(req, ota_st);
  sendNodeUpdateSection(req);
  sendf(req, "<form method=post action=/logout><p><button>Log out</button></p></form>"
             "</body></html>");
  return httpd_resp_send_chunk(req, nullptr, 0);
}

esp_err_t handleRoot(httpd_req_t* req) {
  noteRequest();
  if (!g_open) return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "closing");
  return loggedIn(req) ? sendMainPage(req) : sendLoginPage(req);
}

esp_err_t handleLogin(httpd_req_t* req) {
  noteRequest();
  char body[96];
  char pw[garage::kWebPassMax + 1] = {};
  const uint32_t now = nowMs();
  if (g_lockout.locked(now)) return redirectHome(req);
  const bool got = readBody(req, body, sizeof(body)) &&
                   garage::formValue(body, "pw", pw, sizeof(pw));
  auth::wipe(body, sizeof(body));
  auth::SecretRecord rec;
  portENTER_CRITICAL(&g_mux);
  rec = g_web_record;
  portEXIT_CRITICAL(&g_mux);
  const bool ok = got && auth::isSet(rec) && auth::verify(rec, pw, strlen(pw));
  auth::wipe(pw, sizeof(pw));
  if (!ok) {
    ++g_logins_failed;
    if (g_lockout.fail(now)) {
      Serial.println("[WIFI] web page locked for 15 min after 5 wrong passwords");
    }
    snprintf(g_notice, sizeof(g_notice), "Wrong password.");
    return redirectHome(req);
  }
  g_lockout.succeed();
  uint8_t raw[garage::kTokenBytes];
  esp_fill_random(raw, sizeof(raw));
  garage::toHex(raw, sizeof(raw), g_token, sizeof(g_token));
  auth::wipe(raw, sizeof(raw));
  char cookie[96];
  snprintf(cookie, sizeof(cookie), "%s=%s; Path=/; HttpOnly; SameSite=Strict", garage::kCookieName,
           g_token);
  httpd_resp_set_hdr(req, "Set-Cookie", cookie);
  Serial.println("[WIFI] web login");
  return redirectHome(req);
}

esp_err_t handleLogout(httpd_req_t* req) {
  noteRequest();
  if (loggedIn(req)) g_token[0] = '\0';
  httpd_resp_set_hdr(req, "Set-Cookie", "p914=; Path=/; Max-Age=0; SameSite=Strict");
  return redirectHome(req);
}

esp_err_t handleDownload(httpd_req_t* req) {
  noteRequest();
  if (!loggedIn(req) || !g_open) return redirectHome(req);
  char query[48] = {};
  char name[24] = {};
  uint32_t number = 0;
  bool info_file = false;
  if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK ||
      httpd_query_key_value(query, "f", name, sizeof(name)) != ESP_OK ||
      !garage::parseFileRequest(name, number, info_file)) {
    return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "No such log");
  }
  uint32_t bytes = 0;
  logger::CardAccess a = logger::openReader(number, info_file, bytes);
  const uint32_t give_up = nowMs() + cfg::kGarageCardRetryMs;
  while (a == logger::CardAccess::kBusy && static_cast<int32_t>(give_up - nowMs()) > 0) {
    vTaskDelay(pdMS_TO_TICKS(20));
    a = logger::openReader(number, info_file, bytes);
  }
  if (a != logger::CardAccess::kOk) {
    return httpd_resp_send_err(req, a == logger::CardAccess::kNotFound ? HTTPD_404_NOT_FOUND
                                                                       : HTTPD_500_INTERNAL_SERVER_ERROR,
                               logger::accessName(a));
  }
  commonHeaders(req);
  httpd_resp_set_type(req, info_file ? "text/plain" : "application/octet-stream");
  char disposition[64];
  snprintf(disposition, sizeof(disposition), "attachment; filename=\"LOG%05lu.%s\"",
           static_cast<unsigned long>(number), info_file ? "TXT" : "LOG");
  httpd_resp_set_hdr(req, "Content-Disposition", disposition);
  Serial.printf("[WIFI] download LOG%05lu.%s (%lu bytes)\r\n", static_cast<unsigned long>(number),
                info_file ? "TXT" : "LOG", static_cast<unsigned long>(bytes));

  bool ok = true;
  uint32_t sent = 0;
  uint32_t busy_since = 0;
  while (sent < bytes) {
    // The session can end at any moment (key on, engine turning): stop at
    // the next piece.
    if (!g_open) {
      ok = false;
      break;
    }
    size_t got = 0;
    a = logger::readNext(g_chunk, sizeof(g_chunk), got);
    if (a == logger::CardAccess::kBusy) {
      const uint32_t now = nowMs();
      if (busy_since == 0) busy_since = now;
      if (now - busy_since > cfg::kGarageCardRetryMs) {
        ok = false;
        break;
      }
      vTaskDelay(pdMS_TO_TICKS(10));
      continue;
    }
    busy_since = 0;
    if (a != logger::CardAccess::kOk || got == 0) {
      ok = a == logger::CardAccess::kOk;  // end of file: the size was taken at open
      break;
    }
    if (httpd_resp_send_chunk(req, reinterpret_cast<const char*>(g_chunk),
                              static_cast<ssize_t>(got)) != ESP_OK) {
      ok = false;
      break;
    }
    sent += static_cast<uint32_t>(got);
    noteRequest();
  }
  logger::closeReader();
  if (!ok) {
    Serial.printf("[WIFI] download stopped after %lu bytes\r\n", static_cast<unsigned long>(sent));
    return ESP_FAIL;  // closes the connection, so the browser shows it failed
  }
  ++g_downloads;
  return httpd_resp_send_chunk(req, nullptr, 0);
}

esp_err_t handleDelete(httpd_req_t* req) {
  noteRequest();
  if (!loggedIn(req) || !g_open) return redirectHome(req);
  char body[48];
  char name[24];
  uint32_t number = 0;
  bool info_file = false;
  if (!readBody(req, body, sizeof(body)) || !garage::formValue(body, "f", name, sizeof(name)) ||
      !garage::parseFileRequest(name, number, info_file) || info_file) {
    snprintf(g_notice, sizeof(g_notice), "Nothing deleted: bad request.");
    return redirectHome(req);
  }
  logger::CardAccess a = logger::deleteLog(number);
  const uint32_t give_up = nowMs() + cfg::kGarageCardRetryMs;
  while (a == logger::CardAccess::kBusy && static_cast<int32_t>(give_up - nowMs()) > 0) {
    vTaskDelay(pdMS_TO_TICKS(20));
    a = logger::deleteLog(number);
  }
  if (a == logger::CardAccess::kOk) {
    snprintf(g_notice, sizeof(g_notice), "Deleted LOG%05lu.LOG.", static_cast<unsigned long>(number));
    Serial.printf("[WIFI] deleted LOG%05lu.LOG\r\n", static_cast<unsigned long>(number));
  } else {
    snprintf(g_notice, sizeof(g_notice), "LOG%05lu.LOG not deleted: %s.",
             static_cast<unsigned long>(number), logger::accessName(a));
  }
  return redirectHome(req);
}

esp_err_t replyText(httpd_req_t* req, const char* status, const char* text) {
  commonHeaders(req);
  httpd_resp_set_status(req, status);
  httpd_resp_set_type(req, "text/plain");
  return httpd_resp_send(req, text, HTTPD_RESP_USE_STRLEN);
}

// Which node a request is for: "?node=a|b|e". 0 if it names none of them.
uint8_t nodeOf(httpd_req_t* req) {
  char query[16] = {};
  char id[4] = {};
  if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK ||
      httpd_query_key_value(query, "node", id, sizeof(id)) != ESP_OK || id[1] != '\0') {
    return 0;
  }
  switch (id[0]) {
    case 'a': return p914::kNodeEngine;
    case 'b': return p914::kNodeDash;
    case 'e': return p914::kNodeKnock;
    default: return 0;
  }
}

// Read the uploaded file and hand it on piece by piece. False if it stopped:
// connection lost, session ended (key on, engine turning, time up) or `write`
// failed.
bool receiveFile(httpd_req_t* req, bool (*write)(const uint8_t*, size_t)) {
  size_t got = 0;
  size_t next_print = cfg::kOtaProgressBytes;
  uint8_t timeouts = 0;
  while (got < req->content_len) {
    if (!g_open) return false;
    const size_t want = req->content_len - got < sizeof(g_chunk) ? req->content_len - got
                                                                 : sizeof(g_chunk);
    const int n = httpd_req_recv(req, reinterpret_cast<char*>(g_chunk), want);
    if (n == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 3) continue;
    if (n <= 0) return false;
    timeouts = 0;
    if (!write(g_chunk, static_cast<size_t>(n))) return false;
    got += static_cast<size_t>(n);
    noteRequest();
    if (got >= next_print) {
      Serial.printf("[OTA] %lu of %lu bytes\r\n", static_cast<unsigned long>(got),
                    static_cast<unsigned long>(req->content_len));
      next_print += cfg::kOtaProgressBytes;
    }
  }
  return true;
}

esp_err_t handleNodeOta(httpd_req_t* req, uint8_t node) {
  const char* why = "";
  if (!node_updates::startUpload(node, req->content_len, &why)) {
    snprintf(g_notice, sizeof(g_notice), "Not sent: %s.", why);
    return replyText(req, "400 Bad Request", g_notice);
  }
  if (!receiveFile(req, &node_updates::writeUpload)) {
    node_updates::abortUpload();
    snprintf(g_notice, sizeof(g_notice), "Not sent: the upload stopped before the end.");
    return ESP_FAIL;  // closes the connection; the browser reports the failure
  }
  if (!node_updates::finishUpload(ssidSuffix(), nowMs(), &why)) {
    snprintf(g_notice, sizeof(g_notice), "Not sent: %s.", why);
    return replyText(req, "400 Bad Request", g_notice);
  }
  return replyText(req, "200 OK", "Uploaded. Telling the board to fetch it...");
}

// The file for the node being updated. No login: the node has no web
// password, the file holds no secret, and it is served only while that
// node's update is running.
esp_err_t handleNodeImage(httpd_req_t* req) {
  noteRequest();
  size_t len = 0;
  const uint8_t* file = g_open ? node_updates::image(nodeOf(req), len) : nullptr;
  if (file == nullptr) return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Nothing to fetch");
  commonHeaders(req);
  httpd_resp_set_type(req, "application/octet-stream");
  for (size_t sent = 0; sent < len; sent += cfg::kGarageChunkBytes) {
    if (!g_open) return ESP_FAIL;
    const size_t n = len - sent < cfg::kGarageChunkBytes ? len - sent : cfg::kGarageChunkBytes;
    if (httpd_resp_send_chunk(req, reinterpret_cast<const char*>(file + sent),
                              static_cast<ssize_t>(n)) != ESP_OK) {
      return ESP_FAIL;
    }
    noteRequest();
  }
  return httpd_resp_send_chunk(req, nullptr, 0);
}

esp_err_t handleOta(httpd_req_t* req) {
  noteRequest();
  if (!loggedIn(req) || !g_open) return replyText(req, "403 Forbidden", "Log in first.");
  struct Busy {
    Busy() { g_updating = true; }
    ~Busy() { g_updating = false; }
  } busy;
  const uint8_t node = nodeOf(req);
  if (node == 0) return replyText(req, "400 Bad Request", "Which board?");
  if (node != p914::kNodeEngine) return handleNodeOta(req, node);
  ota_update::Result why = ota_update::Result::kOk;
  if (!ota_update::startUpload(req->content_len, why)) {
    snprintf(g_notice, sizeof(g_notice), "Not installed: %s.", ota_update::resultName(why));
    return replyText(req, "400 Bad Request", g_notice);
  }
  const bool ok = receiveFile(req, &ota_update::writeUpload);
  if (!ok) {
    ota_update::abortUpload();
    snprintf(g_notice, sizeof(g_notice), "Not installed: %s.",
             ota_update::resultName(ota_update::Result::kIncomplete));
    return ESP_FAIL;  // closes the connection; the browser reports the failure
  }
  ota::Verdict verdict = ota::Verdict::kNoRecord;
  ota::ImageInfo cand;
  const ota_update::Result r = ota_update::finishUpload(verdict, cand);
  if (r == ota_update::Result::kRejected) {
    snprintf(g_notice, sizeof(g_notice), "Not installed: %s.", ota::verdictName(verdict));
  } else if (r != ota_update::Result::kOk) {
    snprintf(g_notice, sizeof(g_notice), "Not installed: %s.", ota_update::resultName(r));
  } else {
    char build[24];
    ota::formatBuild(cand.build, build, sizeof(build));
    snprintf(g_notice, sizeof(g_notice), "Installed build %s. Click Restart now to start it.", build);
  }
  return replyText(req, r == ota_update::Result::kOk ? "200 OK" : "400 Bad Request", g_notice);
}

esp_err_t handleRestart(httpd_req_t* req) {
  noteRequest();
  if (!loggedIn(req) || !g_open || !ota_update::status().installed) return redirectHome(req);
  g_restart = true;
  commonHeaders(req);
  httpd_resp_set_type(req, "text/html");
  return httpd_resp_send(req,
                         "<!DOCTYPE html><html><body><p>Node A is restarting into the new "
                         "firmware. Wi-Fi goes off now; start a new session (wifi on) to check "
                         "it. The new firmware is kept after 60 s of running.</p></body></html>",
                         HTTPD_RESP_USE_STRLEN);
}

bool startServer() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.task_priority = cfg::kGarageTaskPrio;
  config.stack_size = cfg::kGarageTaskStack;
  config.max_open_sockets = 4;
  config.max_uri_handlers = 12;
  config.lru_purge_enable = true;
  config.recv_wait_timeout = cfg::kGarageSocketTimeoutS;
  config.send_wait_timeout = cfg::kGarageSocketTimeoutS;
  if (httpd_start(&g_server, &config) != ESP_OK) {
    g_server = nullptr;
    return false;
  }
  struct Route {
    const char* uri;
    httpd_method_t method;
    esp_err_t (*handler)(httpd_req_t*);
  };
  static constexpr Route kRoutes[] = {
      {"/", HTTP_GET, handleRoot},          {"/login", HTTP_POST, handleLogin},
      {"/logout", HTTP_POST, handleLogout}, {"/dl", HTTP_GET, handleDownload},
      {"/delete", HTTP_POST, handleDelete}, {"/ota", HTTP_POST, handleOta},
      {"/restart", HTTP_POST, handleRestart}, {"/fw", HTTP_GET, handleNodeImage},
  };
  for (const Route& r : kRoutes) {
    httpd_uri_t h = {};  // the server copies it
    h.uri = r.uri;
    h.method = r.method;
    h.handler = r.handler;
    httpd_register_uri_handler(g_server, &h);
  }
  return true;
}

// ---------------------------------------------------------------------------
// Radio
// ---------------------------------------------------------------------------
void stopRadio() {
  g_open = false;
  if (g_server != nullptr) {
    // Waits for a page or download in progress to notice g_open: one send
    // timeout plus one card wait at most (see cfg::kGarageSocketTimeoutS).
    httpd_stop(g_server);
    g_server = nullptr;
  }
  g_token[0] = '\0';
  node_updates::release();  // the server is gone: nobody reads the file any more
  if (g_network == Network::kHotspot) {
    WiFi.AP.end();
  } else {
    WiFi.STA.end();
  }
  WiFi.mode(WIFI_OFF);
  g_radio = false;
  g_connected = false;
  Serial.println("[WIFI] radio off");
}

bool startRadio() {
  WiFi.persistent(false);  // never copy the password into the Wi-Fi driver's own NVS
  bool ok = false;
  char ssid[garage::kSsidLen + 1] = {};
  if (g_network == Network::kHotspot) {
    uint8_t mac[6] = {};
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    garage::formatSsid(mac, ssid, sizeof(ssid));
    char pass[garage::kWifiPassMax + 1] = {};
    Preferences prefs;
    if (prefs.begin(kNvsNamespace, true)) {
      prefs.getString(kKeyWifiPass, pass, sizeof(pass));
      prefs.end();
    }
    ok = garage::validWifiPassword(pass) &&
         WiFi.AP.create(ssid, pass, g_channel.load(), 0, cfg::kGarageMaxDevices, false,
                        WIFI_AUTH_WPA2_WPA3_PSK, WIFI_CIPHER_TYPE_CCMP);
    auth::wipe(pass, sizeof(pass));
  } else {
    snprintf(ssid, sizeof(ssid), "%s", "Wokwi");
    ok = WiFi.STA.begin() &&
         WiFi.STA.connect(cfg::kGarageWokwiSsid, nullptr, cfg::kGarageWokwiChannel, nullptr, true);
  }
  g_radio = true;
  if (!ok || !startServer()) {
    Serial.println("[WIFI] could not start the radio or the web page");
    stopRadio();
    return false;
  }
  g_last_request_ms = nowMs();
  g_open = true;
  portENTER_CRITICAL(&g_mux);
  snprintf(g_status.ssid, sizeof(g_status.ssid), "%s", ssid);
  portEXIT_CRITICAL(&g_mux);
  if (g_network == Network::kHotspot) {
    g_connected = true;
    Serial.printf("[WIFI] hotspot %s on channel %u (one device). Join it, then open "
                  "http://%s/\r\n",
                  ssid, g_channel.load(), WiFi.AP.localIP().toString().c_str());
  } else {
    Serial.printf("[WIFI] joining %s (Wokwi)...\r\n", cfg::kGarageWokwiSsid);
  }
  return true;
}

// The hotspot has a second place only for the node being updated. At any other
// time the device that came first stays and a second one is sent away.
void enforceOneDevice() {
  static uint8_t first[6] = {};
  static bool have_first = false;
  if (!g_radio || g_network != Network::kHotspot) {
    have_first = false;
    return;
  }
  wifi_sta_list_t list = {};
  if (esp_wifi_ap_get_sta_list(&list) != ESP_OK) return;
  bool first_here = false;
  for (int i = 0; i < list.num; ++i) {
    if (have_first && memcmp(list.sta[i].mac, first, sizeof(first)) == 0) first_here = true;
  }
  if (!first_here) {
    have_first = list.num > 0 && !node_updates::active();
    if (have_first) memcpy(first, list.sta[0].mac, sizeof(first));
  }
  if (!have_first || list.num < 2 || node_updates::active()) return;
  for (int i = 0; i < list.num; ++i) {
    if (memcmp(list.sta[i].mac, first, sizeof(first)) == 0) continue;
    uint16_t aid = 0;
    if (esp_wifi_ap_get_sta_aid(list.sta[i].mac, &aid) == ESP_OK && aid != 0) {
      esp_wifi_deauth_sta(aid);
    }
  }
}

bool credentialsFor(Network n) {
  return g_web_pass_set && (n == Network::kWokwi || g_wifi_pass_set);
}

bool gpsMoving(uint32_t now) {
  if (!g_gps_seen || now - g_gps_ms.load() > cfg::kGarageGpsFreshMs) return false;
  const uint32_t w = g_gps_word.load();
  const uint16_t speed = static_cast<uint16_t>(w & 0xFFFFu);
  const uint8_t fix = static_cast<uint8_t>((w >> 16) & 0xFFu);
  if (speed == p914::kNaU16 || (fix != 2 && fix != 3)) return false;
  return speed >= cfg::kGarageMovingKphX10;
}

void publish(uint32_t now) {
  Status s;
  portENTER_CRITICAL(&g_mux);
  s = g_status;
  portEXIT_CRITICAL(&g_mux);
  s.state = g_session.state();
  s.reason = g_session.reason();
  s.network = g_network;
  s.wifi_password_set = g_wifi_pass_set;
  s.web_password_set = g_web_pass_set;
  s.channel = g_channel;
  s.connected = g_connected;
  s.remaining_s = g_session.remainingMs(now) / 1000u;
  s.sessions = g_session.sessions();
  s.downloads = g_downloads;
  s.logins_failed = g_logins_failed;
  if (!g_radio) {
    s.devices = 0;
    s.ip[0] = '\0';
  } else if (g_network == Network::kHotspot) {
    s.devices = WiFi.AP.stationCount();
    snprintf(s.ip, sizeof(s.ip), "%s", WiFi.AP.localIP().toString().c_str());
  } else {
    s.devices = now - g_last_request_ms.load() < cfg::kGarageClientActiveMs ? 1 : 0;
    snprintf(s.ip, sizeof(s.ip), "%s", g_connected ? WiFi.STA.localIP().toString().c_str() : "");
  }
  portENTER_CRITICAL(&g_mux);
  g_status = s;
  portEXIT_CRITICAL(&g_mux);
}

void loadNvs() {
  Preferences prefs;
  if (!prefs.begin(kNvsNamespace, true)) return;  // nothing saved yet
  g_wifi_pass_set = prefs.isKey(kKeyWifiPass);
  auth::SecretRecord rec;
  if (prefs.getBytesLength(kKeyWebRecord) == sizeof(rec) &&
      prefs.getBytes(kKeyWebRecord, &rec, sizeof(rec)) == sizeof(rec)) {
    portENTER_CRITICAL(&g_mux);
    g_web_record = rec;
    portEXIT_CRITICAL(&g_mux);
    g_web_pass_set = auth::isSet(rec);
  }
  const uint8_t ch = prefs.getUChar(kKeyChannel, cfg::kGarageDefaultChannel);
  if (ch >= 1 && ch <= 13) g_channel = ch;
  prefs.end();
}

}  // namespace

void begin(bool board_ok, bool (*engine_turning)()) {
  g_board_ok = board_ok;
  g_engine_turning = engine_turning;
  loadNvs();
  // The radio stays off until a session opens.
  WiFi.persistent(false);
  publish(nowMs());
}

void task(void*) {
  if (esp_task_wdt_add(nullptr) != ESP_OK) {
    Serial.println("WARNING: task 'garage' could not subscribe to the watchdog");
  }
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(cfg::kGarageTaskPeriodMs);
  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    esp_task_wdt_reset();
    const uint32_t now = nowMs();

    const uint8_t cmd = g_command.exchange(kCmdNone);
    if (cmd == kCmdOff) {
      g_session.cancel();
    } else if (cmd == kCmdOnHotspot || cmd == kCmdOnWokwi) {
      const Network wanted = cmd == kCmdOnWokwi ? Network::kWokwi : Network::kHotspot;
      if (g_radio && wanted != g_network) stopRadio();
      if (!g_radio) g_network = wanted;
      g_session.request(now);
    }

    garage::Inputs in;
    in.now_ms = now;
    // The key rule applies on the bench too now that the ignition sense
    // exists: a bare board reads "key off" (pull-up), and Wokwi has a key
    // switch.
    in.key_rule = true;
    in.board_ok = g_board_ok;
    in.credentials_set = credentialsFor(g_network);
    in.ignition_fitted = true;
    in.key_on = power_hold::keyOn();
    in.rpm_installed = settings::installed(p914::sensor_channel::kRpm);
    in.engine_turning = g_engine_turning != nullptr && g_engine_turning();
    in.moving = gpsMoving(now);
    Status st;
    portENTER_CRITICAL(&g_mux);
    st = g_status;
    portEXIT_CRITICAL(&g_mux);
    in.devices = st.devices;

    if (g_session.update(in)) {
      Serial.printf("[WIFI] session %s%s%s\r\n", garage::stateName(g_session.state()),
                    g_session.reason() != garage::Reason::kNone ? ": " : "",
                    g_session.reason() != garage::Reason::kNone
                        ? garage::reasonName(g_session.reason())
                        : "");
    }
    ota_update::service(now);
    node_updates::service(now);
    enforceOneDevice();
    if (g_restart.exchange(false) && g_session.radioOn()) {
      Serial.println("[OTA] restarting into the new firmware");
      stopRadio();
      Serial.flush();
      esp_restart();
    }

    if (g_session.radioOn() && !g_radio) {
      if (!startRadio()) g_session.cancel();
    } else if (!g_session.radioOn() && g_radio) {
      stopRadio();
    } else if (g_radio && g_network == Network::kWokwi && !g_connected && WiFi.STA.hasIP()) {
      g_connected = true;
      Serial.printf("[WIFI] joined %s as %s. In Wokwi open http://localhost:8180/ on your PC\r\n",
                    cfg::kGarageWokwiSsid, WiFi.STA.localIP().toString().c_str());
    }
    publish(now);
  }
}

void onFrame(const p914::CanFrame& frame, int64_t now_us) {
  if (frame.id != p914::kIdGpsStatus) return;
  p914::GpsStatus s;
  if (!p914::decodeGpsStatus(frame, s)) return;
  g_gps_word = static_cast<uint32_t>(s.speed_kph_x10) | (static_cast<uint32_t>(s.fix_type) << 16);
  g_gps_ms = static_cast<uint32_t>(now_us / 1000);
  g_gps_seen = true;
}

bool request(Network network, const char** why) {
  if (network == Network::kWokwi && cfg::kLiveMode) {
    if (why != nullptr) *why = "the Wokwi network is for bench mode only";
    return false;
  }
  g_command = network == Network::kWokwi ? kCmdOnWokwi : kCmdOnHotspot;
  return true;
}

void cancel() { g_command = kCmdOff; }

Status status() {
  Status s;
  portENTER_CRITICAL(&g_mux);
  s = g_status;
  portEXIT_CRITICAL(&g_mux);
  return s;
}

bool setWifiPassword(const char* pass) {
  if (!garage::validWifiPassword(pass)) return false;
  Preferences prefs;
  if (!prefs.begin(kNvsNamespace, false)) return false;
  const bool ok = prefs.putString(kKeyWifiPass, pass) == strlen(pass);
  prefs.end();
  if (ok) g_wifi_pass_set = true;
  return ok;
}

bool setWebPassword(const char* pass) {
  if (!garage::validWebPassword(pass)) return false;
  uint8_t salt[auth::kSaltLen];
  esp_fill_random(salt, sizeof(salt));
  const auth::SecretRecord rec = auth::makeRecord(salt, pass, strlen(pass));
  auth::wipe(salt, sizeof(salt));
  Preferences prefs;
  if (!prefs.begin(kNvsNamespace, false)) return false;
  const bool ok = prefs.putBytes(kKeyWebRecord, &rec, sizeof(rec)) == sizeof(rec);
  prefs.end();
  if (!ok) return false;
  portENTER_CRITICAL(&g_mux);
  g_web_record = rec;
  portEXIT_CRITICAL(&g_mux);
  g_web_pass_set = true;
  return true;
}

bool setChannel(uint8_t channel) {
  if (channel < 1 || channel > 13) return false;
  Preferences prefs;
  if (!prefs.begin(kNvsNamespace, false)) return false;
  const bool ok = prefs.putUChar(kKeyChannel, channel) == 1;
  prefs.end();
  if (ok) g_channel = channel;
  return ok;
}

const char* networkName(Network n) {
  return n == Network::kWokwi ? "Wokwi-GUEST (simulator)" : "hotspot";
}

uint8_t wifiStatusByte() {
  const Status st = status();
  p914::WifiState state = p914::WifiState::kOff;
  if (st.state == garage::State::kWaiting) {
    state = p914::WifiState::kWaiting;
  } else if (st.state == garage::State::kOn) {
    state = g_updating || node_updates::active() ? p914::WifiState::kUpdating
            : st.devices > 0 ? p914::WifiState::kConnected
                             : p914::WifiState::kOn;
  }
  // Without passwords "on" ends at once: say so even before anyone asked.
  p914::WifiReason reason = static_cast<p914::WifiReason>(st.reason);
  if (state == p914::WifiState::kOff && !credentialsFor(Network::kHotspot)) {
    reason = p914::WifiReason::kNoPasswords;
  }
  return p914::wifiByte(state, reason);
}

uint16_t ssidSuffix() {
  uint8_t mac[6] = {};
  esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
  return static_cast<uint16_t>((mac[4] << 8) | mac[5]);
}

}  // namespace garage_wifi
