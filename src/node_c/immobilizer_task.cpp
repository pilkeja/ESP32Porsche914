#include "immobilizer_task.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <p914_can.h>

#include "config.h"
#include "node_sleep.h"
#include "pins.h"
#include "remote_task.h"

// The saved mode is sent as-is in 0x310 (docs/can_map.md).
static_assert(static_cast<uint8_t>(immob::Mode::kDisarmed) ==
                  static_cast<uint8_t>(p914::ImmobilizerMode::kDisarmed) &&
              static_cast<uint8_t>(immob::Mode::kArmed) ==
                  static_cast<uint8_t>(p914::ImmobilizerMode::kArmed) &&
              static_cast<uint8_t>(immob::Mode::kImmobilized) ==
                  static_cast<uint8_t>(p914::ImmobilizerMode::kImmobilized) &&
              static_cast<uint8_t>(immob::Mode::kBlockPending) ==
                  static_cast<uint8_t>(p914::ImmobilizerMode::kBlockPending),
              "immob::Mode must match p914::ImmobilizerMode");

namespace immobilizer_task {

namespace {

// Opened once at boot and kept open, so saving the mode later does not
// open a new NVS handle.
Preferences g_prefs;
bool g_prefs_ok = false;

// Used only by the task after begin().
immob::Immobilizer g_im{[] {
  immob::Config c;
  c.feedback_fitted = cfg::kRelayFeedbackFitted;
  return c;
}()};
immob::TapCode g_tap{[] {
  immob::TapConfig c;
  c.digits = cfg::kTapCodeDigits;
  return c;
}()};
auth::Lockout g_lockout(cfg::kButtonMaxStrikes, cfg::kButtonLockoutMs);
auth::SecretRecord g_button_code;
uint32_t g_releases = 0;
RTC_DATA_ATTR node_sleep::Slot<auth::Lockout> g_kept_lockout;

StaticQueue_t g_queue_buf;
uint8_t g_queue_storage[cfg::kImmobQueueLen * sizeof(Request)];
QueueHandle_t g_queue = nullptr;
StaticQueue_t g_reply_buf;
uint8_t g_reply_storage[sizeof(immob::Result)];
QueueHandle_t g_reply = nullptr;

portMUX_TYPE g_lock = portMUX_INITIALIZER_UNLOCKED;
Snapshot g_snap;
immob::Mode g_boot_mode = immob::Mode::kDisarmed;

uint32_t nowMs() { return node_sleep::nowMs(); }

// Inputs are opto outputs pulled up: low = active.
bool keyOn() { return digitalRead(pins::kIgnitionSense) == LOW; }
bool feedbackLive() { return digitalRead(pins::kRelayFeedback) == LOW; }
bool buttonPressed() { return digitalRead(pins::kReleaseButton) == LOW; }

void driveRelay(bool on) { digitalWrite(pins::kRelayDrive, on ? HIGH : LOW); }

void saveMode() {
  const uint8_t m = static_cast<uint8_t>(g_im.mode());
  const bool ok = g_prefs_ok && g_prefs.putUChar(cfg::kNvsKeyImmobMode, m) == sizeof(uint8_t);
  const bool wants_block =
      g_im.mode() == immob::Mode::kImmobilized || g_im.mode() == immob::Mode::kBlockPending;
  Serial.printf("[IMMOB] mode %s%s%s\r\n", immob::modeName(g_im.mode()),
                ok ? " (saved)" : " - NOT SAVED, NVS unavailable",
                wants_block && g_im.fault() != immob::Fault::kNone
                    ? " - FAULT: the car is NOT blocked" : "");
}

void reportEvents(uint16_t ev) {
  using namespace immob::event;
  if (ev & kModeChanged) saveMode();
  if (ev & kRestartBlocked) {
    Serial.println("[IMMOB] ALERT: restart blocked (relay ON)");
    remote_task::alert(remote_task::Alert::kRestartBlocked);
  }
  if (ev & kKeyOnWhileArmed) {
    Serial.println("[IMMOB] ALERT: key turned on while ARMED");
    remote_task::alert(remote_task::Alert::kKeyOnWhileArmed);
  }
  if (ev & kBlockWaiting) {
    Serial.println("[IMMOB] key on: block still pending (key was off less than 2 min); "
                   "relay stays OFF");
  }
  if (ev & kKeyOnTooSoon) {
    Serial.println("[IMMOB] key on: key was off less than 2 min; relay stays OFF this time");
  }
  if (ev & kFault) {
    Serial.printf("[IMMOB] ALERT: FAULT - %s. Relay held OFF, the car can run. "
                  "'immob clear' after fixing it.\r\n",
                  immob::faultName(g_im.fault()));
    remote_task::alert(remote_task::Alert::kFault);
  }
}

void printStatus(const Snapshot& s) {
  Serial.printf("[IMMOB] mode=%s relay=%s key=%s circuit=%s keyoff=%lus button=%s%s blocked=%lu "
                "fault=%s\r\n",
                s.fault != immob::Fault::kNone ? "FAULT" : immob::modeName(s.mode),
                s.relay_on ? "ON" : "OFF", s.key_on ? "ON" : "OFF",
                s.feedback_live ? "live" : "dead", static_cast<unsigned long>(s.key_off_s),
                s.button_code_set ? "set" : "NOT SET",
                s.button_locked ? " (locked out)" : "",
                static_cast<unsigned long>(s.restarts_blocked), immob::faultName(s.fault));
}

void handleRequest(const Request& r, uint32_t now_ms) {
  switch (r.kind) {
    case RequestKind::kCommand: {
      const immob::Result res = g_im.command(r.command, now_ms);
      if (r.command == immob::Command::kRelease) ++g_releases;
      if (r.reply) xQueueOverwrite(g_reply, &res);
      Serial.printf("[IMMOB] %s %s: %s\r\n", r.reply ? "text" : "console",
                    immob::commandName(r.command),
                    immob::resultName(res));
      return;
    }
    case RequestKind::kSetButtonCode: {
      const bool ok = g_prefs_ok && g_prefs.putBytes(cfg::kNvsKeyButtonCode, &r.record,
                                                     sizeof(r.record)) == sizeof(r.record);
      if (ok) {
        g_button_code = r.record;
        g_lockout.succeed();
        node_sleep::keep(g_kept_lockout, g_lockout);
      }
      Serial.println(ok ? "[IMMOB] button code set (stored as a salted hash)"
                        : "[IMMOB] button code NOT saved: NVS unavailable");
      return;
    }
    case RequestKind::kClearButtonCode: {
      if (g_prefs_ok) g_prefs.remove(cfg::kNvsKeyButtonCode);
      g_button_code = auth::SecretRecord();
      Serial.println("[IMMOB] button code cleared: the hidden button does nothing now");
      return;
    }
    case RequestKind::kStatus:
      return;  // printed by the caller's loop below
  }
}

void handleButton(uint32_t now_ms) {
  const immob::TapEvent e = g_tap.update(buttonPressed(), g_im.keyOn(), now_ms);
  if (e != immob::TapEvent::kComplete) return;
  if (!auth::isSet(g_button_code)) {
    Serial.println("[IMMOB] button code entered, but no code is set ('button set' on USB)");
  } else if (g_lockout.locked(now_ms)) {
    Serial.printf("[IMMOB] button locked out for %lu s more; code ignored\r\n",
                  static_cast<unsigned long>(g_lockout.remainingMs(now_ms) / 1000));
  } else if (auth::verify(g_button_code, g_tap.code(), g_tap.length())) {
    g_lockout.succeed();
    const immob::Result res = g_im.command(immob::Command::kRelease, now_ms);
    ++g_releases;
    Serial.printf("[IMMOB] button code OK: RELEASE %s\r\n", immob::resultName(res));
  } else if (g_lockout.fail(now_ms)) {
    Serial.println("[IMMOB] ALERT: 3 wrong button codes - button locked out for 15 minutes");
    remote_task::alert(remote_task::Alert::kButtonLockout);
  } else {
    Serial.printf("[IMMOB] wrong button code (%u of %u)\r\n", g_lockout.strikes(),
                  cfg::kButtonMaxStrikes);
  }
  node_sleep::keep(g_kept_lockout, g_lockout);
  g_tap.clear();  // the entered digits do not stay in memory
}

void immobTask(void*) {
  if (esp_task_wdt_add(nullptr) != ESP_OK) {
    Serial.println("WARNING: task 'immob' could not subscribe to the watchdog");
  }
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(cfg::kImmobTaskPeriodMs);
  uint32_t next_status_ms = nowMs() + cfg::kImmobStatusPeriodMs;
  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    esp_task_wdt_reset();
    const uint32_t now = nowMs();

    bool print_status = false;
    Request r;
    while (xQueueReceive(g_queue, &r, 0) == pdTRUE) {
      handleRequest(r, now);
      if (r.kind == RequestKind::kStatus) print_status = true;
      auth::wipe(&r, sizeof(r));
    }

    immob::Inputs in;
    in.now_ms = now;
    in.key_on = keyOn();
    in.feedback_live = feedbackLive();
    const immob::Output out = g_im.update(in);
    driveRelay(out.relay_on);  // first, before any printing or NVS write
    reportEvents(out.events);
    handleButton(now);

    Snapshot s;
    s.running = true;
    s.mode = g_im.mode();
    s.fault = g_im.fault();
    s.can_mode = g_im.canMode();
    s.key_on = g_im.keyOn();
    s.relay_on = out.relay_on;
    s.feedback_live = in.feedback_live;
    s.key_off_s = g_im.keyOffMs(now) / 1000;
    s.key_rested = g_im.keyRested(now);
    s.releases = g_releases;
    s.button_code_set = auth::isSet(g_button_code);
    s.button_locked = g_lockout.locked(now);
    s.button_lock_s = g_lockout.remainingMs(now) / 1000;
    s.restarts_blocked = g_im.restartsBlocked();
    portENTER_CRITICAL(&g_lock);
    g_snap = s;
    portEXIT_CRITICAL(&g_lock);

    if (static_cast<int32_t>(now - next_status_ms) >= 0) {
      next_status_ms += cfg::kImmobStatusPeriodMs;
      print_status = true;
    }
    if (print_status) printStatus(s);
  }
}

}  // namespace

bool begin(bool power_on_reset) {
  pinMode(pins::kRelayDrive, OUTPUT);
  driveRelay(false);
  pinMode(pins::kIgnitionSense, INPUT_PULLUP);  // external pull-up too
  pinMode(pins::kRelayFeedback, INPUT);         // external pull-up
  pinMode(pins::kReleaseButton, INPUT_PULLUP);

  g_prefs_ok = g_prefs.begin(cfg::kNvsNamespace, false);
  uint8_t saved = static_cast<uint8_t>(immob::Mode::kDisarmed);
  if (g_prefs_ok) {
    saved = g_prefs.getUChar(cfg::kNvsKeyImmobMode, saved);
    if (g_prefs.getBytesLength(cfg::kNvsKeyButtonCode) == sizeof(g_button_code)) {
      g_prefs.getBytes(cfg::kNvsKeyButtonCode, &g_button_code, sizeof(g_button_code));
    }
  }
  const immob::Mode mode = immob::modeFromByte(saved);
  g_boot_mode = mode;
  node_sleep::recall(g_kept_lockout, g_lockout);
  const bool key = keyOn();
  const uint32_t up_ms = static_cast<uint32_t>(esp_timer_get_time() / 1000);
  const bool from_sleep = node_sleep::wake().from_sleep && up_ms <= cfg::kFreshWakeMaxMs;
  g_im.begin(mode, key, nowMs(), from_sleep ? immob::Boot::kFromSleep : immob::Boot::kRestart);

  Serial.printf("Immobilizer: mode %s (%s), key %s at %s%s, button code %s, %lu ms after start\r\n",
                immob::modeName(mode), g_prefs_ok ? "from NVS" : "NVS unavailable",
                key ? "ON" : "OFF", from_sleep ? "wake-up" : "boot",
                key && !from_sleep ? " (not a fresh key-on: no block until it goes off and on again)" : "",
                auth::isSet(g_button_code) ? "set" : "NOT SET", static_cast<unsigned long>(up_ms));
  if (power_on_reset && mode != immob::Mode::kDisarmed) {
    Serial.printf("[IMMOB] ALERT: Node C booted after a power loss while %s\r\n",
                  immob::modeName(mode));
  }

  g_queue = xQueueCreateStatic(cfg::kImmobQueueLen, sizeof(Request), g_queue_storage,
                               &g_queue_buf);
  g_reply = xQueueCreateStatic(1, sizeof(immob::Result), g_reply_storage, &g_reply_buf);
  if (g_queue == nullptr || g_reply == nullptr) return false;
  return xTaskCreatePinnedToCore(immobTask, "immob", cfg::kImmobTaskStack, nullptr,
                                 cfg::kImmobTaskPrio, nullptr, ARDUINO_RUNNING_CORE) == pdPASS;
}

bool savedMode(immob::Mode& out) {
  out = g_boot_mode;
  return g_prefs_ok;
}

bool keyOnRaw() { return keyOn(); }

Snapshot snapshot() {
  portENTER_CRITICAL(&g_lock);
  const Snapshot s = g_snap;
  portEXIT_CRITICAL(&g_lock);
  return s;
}

bool request(const Request& r) {
  return g_queue != nullptr && xQueueSend(g_queue, &r, 0) == pdTRUE;
}

bool execute(immob::Command command, immob::Result& result) {
  if (g_reply == nullptr) return false;
  xQueueReset(g_reply);
  Request r;
  r.kind = RequestKind::kCommand;
  r.command = command;
  r.reply = true;
  return request(r) &&
         xQueueReceive(g_reply, &result, pdMS_TO_TICKS(cfg::kImmobReplyTimeoutMs)) == pdTRUE;
}

}  // namespace immobilizer_task
