#include "remote_task.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_random.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <string.h>

#include <atomic>

#include <change_notice.h>
#include <immobilizer.h>
#include <modem.h>

#include "config.h"
#include "immobilizer_task.h"
#include "pins.h"
#include "pmu.h"
#include "sim_modem.h"

namespace remote_task {

namespace {

enum class Link : uint8_t { kAbsent, kOff, kNoSim, kSearching, kRegistered };

const char* linkName(Link l) {
  switch (l) {
    case Link::kAbsent: return "no modem";
    case Link::kOff: return "off";
    case Link::kNoSim: return "on, no SIM";
    case Link::kSearching: return "searching";
    case Link::kRegistered: return "registered";
  }
  return "?";
}

constexpr const char* kAlertText[] = {
    "P914 alert: a restart was blocked.",
    "P914 alert: key turned on while armed.",
    "P914 alert: immobilizer fault. The car can run.",
    "P914 alert: 3 wrong codes on the hidden button.",
    "P914 alert: security board restarted after losing power.",
};
constexpr const char* kChangeText =
    "P914 alert: the passphrase or allowed numbers were changed over USB.";
static_assert(sizeof(kAlertText) / sizeof(kAlertText[0]) == static_cast<size_t>(Alert::kCount),
              "one text per alert");

std::atomic<uint32_t> g_alerts{0};
std::atomic<bool> g_link_up{false};

StaticQueue_t g_queue_buf;
uint8_t g_queue_storage[cfg::kRemoteQueueLen * sizeof(Request)];
QueueHandle_t g_queue = nullptr;

// Used only by the task after begin().
Preferences g_prefs;
bool g_prefs_ok = false;
sms::Gate g_gate;
sms::NumberList g_numbers;
auth::SecretRecord g_secret;
modem::Position g_pos;
bool g_pos_this_boot = false;
uint32_t g_pos_ms = 0;
modem::LowBattery g_battery;
modem::SendCap g_cap(cfg::kSmsPerHour, cfg::kSmsRoutinePerHour, 3600u * 1000u);
sms::ChangeNotice g_notice;
uint32_t g_notice_ms = 0;  // when to try sending it
Link g_link = Link::kOff;
bool g_configured = false;
int g_signal = -1;
uint32_t g_car_mv = 0;  // 0 = no monitor
Request g_request;      // too big for the stack

uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }
bool due(uint32_t at_ms) { return static_cast<int32_t>(nowMs() - at_ms) >= 0; }

const char* tail(const char* number) {
  const size_t n = strlen(number);
  return n > 2 ? number + n - 2 : number;
}

// --- sending -------------------------------------------------------------

// `simulated`: the message came from the console, so print instead of send.
// `routine`: only a part of the hourly texts is for these.
bool reply(const char* number, const char* text, bool simulated, bool routine = false) {
  if (simulated) {
    Serial.printf("[SMS sim] reply to ..%s: %s\r\n", tail(number), text);
    return true;
  }
  if (!g_cap.take(nowMs(), routine)) {
    Serial.printf("[SMS] hourly send limit reached%s: not sent\r\n",
                  routine ? " for routine replies" : "");
    return false;
  }
  const bool ok = sim_modem::sendSms(number, text);
  Serial.printf("[SMS] reply to ..%s %s\r\n", tail(number), ok ? "sent" : "FAILED");
  return ok;
}

// True if at least one number got it.
bool textEveryone(const char* text, bool simulated) {
  bool any = false;
  for (uint8_t i = 0; i < g_numbers.count; ++i) {
    any = reply(g_numbers.number[i], text, simulated) || any;
  }
  return any;
}

void sendAlerts() {
  static uint32_t printed = 0;
  static uint32_t retry_ms = 0;
  const uint32_t pending = g_alerts.load();
  if (pending == 0) {
    printed = 0;
    return;
  }
  for (uint8_t a = 0; a < static_cast<uint8_t>(Alert::kCount); ++a) {
    const uint32_t bit = 1u << a;
    if ((pending & bit) == 0) continue;
    if (g_link != Link::kRegistered || g_numbers.count == 0) {
      if ((printed & bit) == 0) {
        Serial.printf("[ALERT] not sent yet (%s): %s\r\n",
                      g_numbers.count == 0 ? "no allowed number" : "no network", kAlertText[a]);
        printed |= bit;
      }
      continue;
    }
    if (!due(retry_ms)) return;
    if (textEveryone(kAlertText[a], false)) {  // else try again later
      g_alerts.fetch_and(~bit);
      printed &= ~bit;
    }
    retry_ms = nowMs() + cfg::kAlertGapMs;
  }
}

// The passphrase or the numbers were changed. `before` is the list as it was,
// so the notice reaches the numbers that were allowed until now.
void noteChange(const sms::NumberList& before) {
  g_notice.add(before);
  g_notice_ms = nowMs();
  if (before.count > 0) {
    Serial.printf("[ALERT] settings changed: telling the %u number(s) allowed before%s\r\n",
                  before.count, g_link == Link::kRegistered ? "" : " once there is a network");
  }
}

void sendNotices() {
  if (g_notice.count() == 0 || g_link != Link::kRegistered || !due(g_notice_ms)) return;
  uint8_t i = 0;
  // Held back by the hourly limit is not a failed try.
  while (i < g_notice.count() && g_cap.ready(nowMs())) {
    const bool sent = reply(g_notice.number(i), kChangeText, false);
    if (!g_notice.result(i, sent)) ++i;
  }
  g_notice_ms = nowMs() + cfg::kNoticeRetryMs;
}

// --- position ------------------------------------------------------------

// An alert that could go out now is worth giving up a fix for.
bool urgent() {
  if (g_link != Link::kRegistered) return false;
  return (g_alerts.load() != 0 && g_numbers.count > 0) ||
         (g_notice.count() > 0 && due(g_notice_ms));
}
bool busy() { return urgent() || uxQueueMessagesWaiting(g_queue) > 0; }

void savePosition(const modem::Position& p) {
  g_pos = p;
  g_pos_this_boot = true;
  g_pos_ms = nowMs();
  if (!g_prefs_ok || g_prefs.putBytes(cfg::kNvsKeyPosition, &g_pos, sizeof(g_pos)) != sizeof(g_pos)) {
    Serial.println("[GPS] position NOT saved: NVS unavailable");
  }
}

// A fix takes the radio off the network; texts can go only once it is back.
void waitForNetwork() {
  const uint32_t end = nowMs() + cfg::kReregisterTimeoutMs;
  while (!due(end) && !sim_modem::registered()) {
    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

sim_modem::FixResult takeFix(uint32_t timeout_ms, bool (*abort)()) {
  if (g_link == Link::kAbsent || g_link == Link::kOff) return sim_modem::FixResult::kNoModem;
  Serial.printf("[GPS] looking for satellites (up to %lu s)\r\n",
                static_cast<unsigned long>(timeout_ms / 1000));
  modem::Position p;
  const uint32_t start = nowMs();
  const bool was_registered = g_link == Link::kRegistered;
  const sim_modem::FixResult r = sim_modem::gnssFix(timeout_ms, abort, p);
  if (was_registered) waitForNetwork();
  if (r == sim_modem::FixResult::kFix) {
    savePosition(p);
    Serial.printf("[GPS] fix after %lu s, saved ('gps last' shows it)\r\n",
                  static_cast<unsigned long>((nowMs() - start) / 1000));
  } else {
    Serial.println(r == sim_modem::FixResult::kAborted ? "[GPS] stopped: something else to do"
                                                       : "[GPS] no fix");
  }
  return r;
}

void formatPosition(bool fresh, char* out, size_t cap) {
  if (!g_pos.valid) {
    snprintf(out, cap, "No position yet.");
    return;
  }
  char link[80];
  modem::formatMapLink(g_pos, link, sizeof(link));
  if (fresh) {
    snprintf(out, cap, "%s now (%s UTC)", link, g_pos.utc);
  } else if (g_pos_this_boot) {
    snprintf(out, cap, "No fix now. Last: %s %lu min ago (%s UTC)", link,
             static_cast<unsigned long>((nowMs() - g_pos_ms) / 60000u), g_pos.utc);
  } else {
    snprintf(out, cap, "No fix now. Last: %s at %s UTC", link, g_pos.utc);
  }
}

// --- text messages -------------------------------------------------------

void formatStatus(char* out, size_t cap) {
  const immobilizer_task::Snapshot im = immobilizer_task::snapshot();
  int n = snprintf(out, cap, "P914: %s, key %s. Position %s.",
                   im.fault != immob::Fault::kNone ? "FAULT" : immob::modeName(im.mode),
                   im.key_on ? "ON" : "off", g_pos.valid ? g_pos.utc : "unknown");
  if (g_car_mv != 0 && n > 0 && static_cast<size_t>(n) < cap) {
    n += snprintf(out + n, cap - n, " Car %lu.%lu V.", static_cast<unsigned long>(g_car_mv / 1000),
                  static_cast<unsigned long>(g_car_mv % 1000 / 100));
  }
  if (g_signal >= 0 && n > 0 && static_cast<size_t>(n) < cap) {
    snprintf(out + n, cap - n, " Signal %d/31.", g_signal);
  }
}

const char* runCommand(sms::Verb v) {
  immob::Command c = immob::Command::kRelease;
  switch (v) {
    case sms::Verb::kArm: c = immob::Command::kArm; break;
    case sms::Verb::kDisarm: c = immob::Command::kDisarm; break;
    case sms::Verb::kKill: c = immob::Command::kKill; break;
    case sms::Verb::kRelease: break;
    case sms::Verb::kStatus:
    case sms::Verb::kLocate: return "Nothing to do.";
  }
  immob::Result res = immob::Result::kAlready;
  if (!immobilizer_task::execute(c, res)) return "Immobilizer not answering. Nothing changed.";
  switch (res) {
    case immob::Result::kPending:
      return "Block pending: blocks the next start once the key has been off 2 minutes.";
    case immob::Result::kImmobilized: return "Immobilized: the next start is blocked.";
    case immob::Result::kFaultNotBlocked:
      return "FAULT: the car is NOT blocked. KILL is saved and works only after the fault is "
             "fixed and cleared.";
    case immob::Result::kRefused: return "Refused: disarmed. Send ARM first.";
    case immob::Result::kAlready: return "Nothing to change.";
    case immob::Result::kDone: break;
  }
  if (v == sms::Verb::kArm) return "Armed.";
  if (v == sms::Verb::kDisarm) return "Disarmed.";
  return "Released, the car can start.";
}

void handleText(const char* from, const char* text, bool simulated) {
  const sms::Decision d = g_gate.handle(g_numbers, g_secret, from, text, nowMs(), esp_random());
  if (d.action == sms::Action::kIgnore) {
    Serial.printf("[SMS] ignored (%lu so far)\r\n", static_cast<unsigned long>(g_gate.ignored()));
    return;
  }
  const char* to = g_numbers.number[d.sender];
  const bool routine = sms::isRoutine(d.action);
  char out[sms::kTextCap];
  switch (d.action) {
    case sms::Action::kIgnore: return;
    case sms::Action::kHelp:
      reply(to, "Commands: STATUS, or LOCATE ARM DISARM KILL RELEASE + passphrase.", simulated,
            routine);
      return;
    case sms::Action::kNoPassphrase:
      reply(to, "No passphrase set on the board yet.", simulated, routine);
      return;
    case sms::Action::kWrong: reply(to, "Not accepted.", simulated, routine); return;
    case sms::Action::kPassLocked:
      Serial.println("[SMS] ALERT: 3 wrong passphrases - wrong ones are ignored for 1 hour");
      textEveryone("P914 alert: 3 wrong passphrases. For 1 hour wrong ones get no answer. "
                   "The right one still works.", simulated);
      return;
    case sms::Action::kConfirmLocked:
      Serial.println("[SMS] ALERT: 3 wrong YES numbers - remote commands locked for 1 hour");
      textEveryone("P914 alert: 3 wrong YES numbers. Remote commands locked for 1 hour.",
                   simulated);
      return;
    case sms::Action::kNotWaiting:
      reply(to, "Nothing is waiting for a YES.", simulated, routine);
      return;
    case sms::Action::kExpired:
      reply(to, "Too late. Send the command again.", simulated, routine);
      return;
    case sms::Action::kConfirm:
      snprintf(out, sizeof(out), "Confirm %s: reply YES %u within 5 min", sms::verbName(d.verb),
               d.code);
      reply(to, out, simulated);
      return;
    case sms::Action::kStatus:
      formatStatus(out, sizeof(out));
      reply(to, out, simulated, routine);
      return;
    case sms::Action::kLocate: {
      // `to` points into the number list, which only this task changes.
      const sim_modem::FixResult r = takeFix(cfg::kLocateFixTimeoutMs, nullptr);
      formatPosition(r == sim_modem::FixResult::kFix, out, sizeof(out));
      reply(to, out, simulated);
      return;
    }
    case sms::Action::kExecute: reply(to, runCommand(d.verb), simulated); return;
  }
}

void receive() {
  int indexes[cfg::kSmsPerPoll];
  const int n = sim_modem::listSms(indexes, cfg::kSmsPerPoll);
  for (int i = 0; i < n; ++i) {
    char from[sms::kNumberCap];
    char text[sms::kTextCap];
    const bool ok = sim_modem::readSms(indexes[i], from, text);
    sim_modem::deleteSms(indexes[i]);  // before acting: a reset must not replay it
    if (ok) handleText(from, text, false);
    auth::wipe(text, sizeof(text));
  }
}

// --- console requests ----------------------------------------------------

bool saveNumbers() {
  return g_prefs_ok && g_prefs.putBytes(cfg::kNvsKeyNumbers, &g_numbers, sizeof(g_numbers)) ==
                           sizeof(g_numbers);
}

void printStatus() {
  Serial.printf("[REMOTE] modem=%s signal=%d passphrase=%s numbers=%u position=%s car12v=",
                linkName(g_link), g_signal, auth::isSet(g_secret) ? "set" : "NOT SET",
                g_numbers.count, g_pos.valid ? "saved" : "none");
  if (g_car_mv == 0) {
    Serial.println("no monitor");
  } else {
    Serial.printf("%lu mV%s\r\n", static_cast<unsigned long>(g_car_mv),
                  g_battery.low() ? " (LOW, modem off)" : "");
  }
}

void handleRequest(Request& r) {
  switch (r.kind) {
    case RequestKind::kSimSms: handleText(r.number, r.text, true); return;
    case RequestKind::kSetPassphrase: {
      const bool ok = g_prefs_ok && g_prefs.putBytes(cfg::kNvsKeyPassphrase, &r.record,
                                                     sizeof(r.record)) == sizeof(r.record);
      if (ok) {
        g_secret = r.record;
        g_gate.forget();
        noteChange(g_numbers);
      }
      Serial.println(ok ? "[REMOTE] passphrase set (stored as a salted hash)"
                        : "[REMOTE] passphrase NOT saved: NVS unavailable");
      return;
    }
    case RequestKind::kClearPassphrase:
      if (auth::isSet(g_secret)) noteChange(g_numbers);
      if (g_prefs_ok) g_prefs.remove(cfg::kNvsKeyPassphrase);
      g_secret = auth::SecretRecord();
      g_gate.forget();
      Serial.println("[REMOTE] passphrase cleared: only STATUS works by text");
      return;
    case RequestKind::kAddNumber:
      if (sms::findNumber(g_numbers, r.number) >= 0) {
        Serial.println("[REMOTE] that number is already allowed");
      } else if (g_numbers.count >= sms::kMaxNumbers) {
        Serial.println("[REMOTE] list full (3). 'phone clear' first");
      } else {
        noteChange(g_numbers);  // before the new one is on it
        strlcpy(g_numbers.number[g_numbers.count++], r.number, sms::kNumberCap);
        g_gate.forget();
        Serial.println(saveNumbers() ? "[REMOTE] number added"
                                     : "[REMOTE] number added, NOT saved: NVS unavailable");
      }
      return;
    case RequestKind::kClearNumbers:
      noteChange(g_numbers);
      g_numbers = sms::NumberList();
      g_gate.forget();
      if (g_prefs_ok) g_prefs.remove(cfg::kNvsKeyNumbers);
      Serial.println("[REMOTE] all numbers removed");
      return;
    case RequestKind::kListNumbers:
      Serial.printf("[REMOTE] %u allowed number(s)\r\n", g_numbers.count);
      for (uint8_t i = 0; i < g_numbers.count; ++i) {
        Serial.printf("  %u: ends in %s\r\n", i + 1, tail(g_numbers.number[i]));
      }
      return;
    case RequestKind::kGpsFix:
      if (takeFix(cfg::kParkedFixTimeoutMs, busy) == sim_modem::FixResult::kNoModem) {
        Serial.println("[GPS] the modem is not answering");
      }
      return;
    case RequestKind::kGpsLast: {
      char out[sms::kTextCap] = "No position yet.";
      if (g_pos.valid) {
        char link[80];
        modem::formatMapLink(g_pos, link, sizeof(link));
        snprintf(out, sizeof(out), "%s at %s UTC", link, g_pos.utc);
      }
      Serial.printf("[GPS] %s\r\n", out);
      return;
    }
    case RequestKind::kStatus: printStatus(); return;
  }
}

// --- modem and battery ----------------------------------------------------

void updateBattery(bool key_on) {
  if (!cfg::kCar12vMonitorFitted) return;
  const int32_t pin_mv = analogReadMilliVolts(pins::kCar12vSense);
  g_car_mv = pin_mv > 0 ? static_cast<uint32_t>(pin_mv) * cfg::kCar12vDividerNum /
                              cfg::kCar12vDividerDen
                        : 0;
  g_battery.update(g_car_mv, key_on, nowMs());
}

void updateLink() {
  static uint32_t next_power_ms = 0;
  if (g_link == Link::kAbsent) return;
  if (g_battery.low()) {
    if (g_link != Link::kOff) {
      sim_modem::powerOff();
      g_link = Link::kOff;
      g_link_up = false;
      g_signal = -1;
      Serial.println("[MODEM] car battery low: modem off (no remote commands)");
    }
    return;
  }
  const Link before = g_link;
  if (g_link == Link::kOff) {
    if (!due(next_power_ms)) return;
    next_power_ms = nowMs() + cfg::kModemRetryMs;
    if (!sim_modem::powerOn()) {
      Serial.println("[MODEM] no answer, will try again");
      return;
    }
    g_configured = false;
    g_link = Link::kNoSim;
  }
  if (!sim_modem::alive() && !sim_modem::alive()) {
    g_link = Link::kOff;
  } else if (!sim_modem::simReady()) {
    g_link = Link::kNoSim;
    g_configured = false;
  } else {
    if (!g_configured) g_configured = sim_modem::configure();
    g_signal = sim_modem::signalQuality();
    g_link = sim_modem::registered() ? Link::kRegistered : Link::kSearching;
  }
  g_link_up = g_link == Link::kRegistered;
  if (g_link != before) Serial.printf("[MODEM] %s\r\n", linkName(g_link));
}

void remoteTask(void*) {
  if (esp_task_wdt_add(nullptr) != ESP_OK) {
    Serial.println("WARNING: task 'remote' could not subscribe to the watchdog");
  }
  uint32_t next_link_ms = nowMs();
  uint32_t next_receive_ms = nowMs();
  uint32_t next_second_ms = nowMs();
  bool key_was_on = true;  // so a boot with the key off counts as parking
  bool park_due = false;
  uint32_t park_ms = 0;
  for (;;) {
    esp_task_wdt_reset();
    if (xQueueReceive(g_queue, &g_request, pdMS_TO_TICKS(cfg::kRemotePeriodMs)) == pdTRUE) {
      handleRequest(g_request);
      auth::wipe(&g_request, sizeof(g_request));
    }
    if (due(next_second_ms)) {
      next_second_ms = nowMs() + 1000;
      const immobilizer_task::Snapshot im = immobilizer_task::snapshot();
      if (im.running) {
        updateBattery(im.key_on);
        if (im.key_on) {
          park_due = false;
        } else if (key_was_on) {
          park_due = true;
          park_ms = nowMs() + cfg::kParkedFixDelayMs;
        }
        key_was_on = im.key_on;
      }
    }
    if (due(next_link_ms)) {
      updateLink();
      next_link_ms = nowMs() + cfg::kModemStatusPeriodMs;
    }
    sendNotices();
    sendAlerts();
    if (g_link == Link::kRegistered && due(next_receive_ms)) {
      receive();
      next_receive_ms = nowMs() + cfg::kSmsPollMs;
    }
    if (park_due && due(park_ms) && g_link != Link::kAbsent && g_link != Link::kOff) {
      park_due = takeFix(cfg::kParkedFixTimeoutMs, busy) == sim_modem::FixResult::kAborted;
      park_ms = nowMs() + cfg::kParkedFixRetryMs;
    }
  }
}

}  // namespace

bool begin(bool power_on_reset_alert) {
  g_prefs_ok = g_prefs.begin(cfg::kNvsNamespace, false);
  if (g_prefs_ok) {
    if (g_prefs.getBytesLength(cfg::kNvsKeyNumbers) == sizeof(g_numbers)) {
      g_prefs.getBytes(cfg::kNvsKeyNumbers, &g_numbers, sizeof(g_numbers));
      if (g_numbers.count > sms::kMaxNumbers) g_numbers = sms::NumberList();
      for (auto& n : g_numbers.number) n[sms::kNumberCap - 1] = '\0';
    }
    if (g_prefs.getBytesLength(cfg::kNvsKeyPassphrase) == sizeof(g_secret)) {
      g_prefs.getBytes(cfg::kNvsKeyPassphrase, &g_secret, sizeof(g_secret));
    }
    if (g_prefs.getBytesLength(cfg::kNvsKeyPosition) == sizeof(g_pos)) {
      g_prefs.getBytes(cfg::kNvsKeyPosition, &g_pos, sizeof(g_pos));
      g_pos.utc[sizeof(g_pos.utc) - 1] = '\0';
    }
  }
  if (power_on_reset_alert) alert(Alert::kPowerLoss);
  if (cfg::kSimulator || (!pmu::present() && !pmu::begin())) {
    g_link = Link::kAbsent;
    Serial.println("[MODEM] not available: only the simulated 'sms' command works");
  } else {
    sim_modem::begin();
  }
  g_queue = xQueueCreateStatic(cfg::kRemoteQueueLen, sizeof(Request), g_queue_storage,
                               &g_queue_buf);
  if (g_queue == nullptr) return false;
  return xTaskCreatePinnedToCore(remoteTask, "remote", cfg::kRemoteTaskStack, nullptr,
                                 cfg::kRemoteTaskPrio, nullptr, ARDUINO_RUNNING_CORE) == pdPASS;
}

bool linkUp() { return g_link_up; }

void alert(Alert a) { g_alerts.fetch_or(1u << static_cast<uint8_t>(a)); }

bool request(const Request& r) {
  return g_queue != nullptr && xQueueSend(g_queue, &r, 0) == pdTRUE;
}

}  // namespace remote_task
