// main.cpp - P914 Node B (dash) firmware, step 1: the dash screens live on
// the Waveshare ESP32-S3-Touch-LCD-2.8C. PlatformIO env "node_b".
//
// What runs: the board check at every boot (hardware gate), then the five
// dash screens from lib/p914_dash_ui (placeholder look, see
// docs/node_b_ui.md) fed by real CAN frames through lib/p914_dash: store,
// alerts, knock bars, peaks and the display model. Swipe to change screen,
// tap to acknowledge alerts (and swap RPM / MPH on Home), hold 2 s on Peaks
// to reset them, hold 2 s on Diagnostics for Settings > Sensors.
//
// Settings: shift light on/off and brightness are saved in NVS (Settings screen,
// opened from Diagnostics with a 2 s hold while stopped).
//
// Not yet: shift RPM and units from settings, the last screen in NVS,
// sending the Sensors screen's changes to Node A, and the RTC. The switches
// on the Sensors screen move, but Save does not send anything yet.
//
// A failed boot check keeps the dash out of normal operation: the screen
// shows "BOOT CHECK FAILED" and the reason, no values are drawn, only the
// heartbeat (state 3 = fault) goes out, and the console repeats why.
//
// Tasks (periodic work uses vTaskDelayUntil; each task feeds the watchdog):
//   shift_light - 100 Hz: RPM pattern or red critical flash to the WS2812B strip
//   ui        - LVGL (the only task that touches it), alerts, buzzer, once per panel picture
//   can_rx    - drains the TWAI RX queue into the dash store
//   can_health- TWAI state changes and bus-off recovery, status line every 5 s
//   heartbeat - 0x702 once a second
#include <Arduino.h>
#include <Wire.h>

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>

#include <p914_can.h>
#include <p914_dash.h>
#include <p914_dash_ui.h>
#include <selftest.h>

#include "../node_a/i2c_bus.h"
#include "board_checks.h"
#include "boot_info.h"
#include "can_bus.h"
#include "config.h"
#include "dash_hw.h"
#include "lvgl_port.h"
#include "pins.h"
#include "settings_store.h"
#include "shift_leds.h"

#ifdef P914_HAS_CUSTOM_SPLASH
// Made at build time by tools/make_splash.py from Graphics/porsche_splash.png
// (a local file, never committed). Without it the "914" placeholder is shown.
extern "C" const lv_image_dsc_t p914_splash_image;
#endif

namespace {

using selftest::Outcome;

I2cBus g_i2c(Wire, "dash");
BootInfo g_boot;

// Written once in setup() before the tasks start.
bool g_blocked = false;
bool g_degraded = false;
bool g_can_ok = false;
bool g_display_ok = false;
char g_reason[96] = {};

// The dash store: written by can_rx, copied by the UI task. Shared through
// this spinlock; the UI works on its own copy and never draws under it.
portMUX_TYPE g_store_mux = portMUX_INITIALIZER_UNLOCKED;
dash::DashStore g_store;

// UI task only.
dash::DashStore g_snapshot;
dash::AlertEngine g_alerts;
dash::KnockBars g_knock;
dash::KnockPeaks g_knock_peaks;
dash::Peaks g_peaks;
dash::ViewSettings g_settings;
dash::DashView g_view;
dash_ui::DashUi g_ui;
dash::NeedleGlide g_needle(cfg::kNeedleGlideMs);
bool g_buzzer_on = false;

// Fuel blend entry (Settings > Fuel): the "set fuel" command to Node A. The
// can_rx task feeds the setter with every frame, the UI task starts and polls
// it, so both go through this spinlock.
portMUX_TYPE g_fuel_mux = portMUX_INITIALIZER_UNLOCKED;
dash::FuelSetter g_fuel_setter;
// UI task only.
dash_ui::Screen g_fuel_prev_screen = dash_ui::Screen::kHome;
dash::FuelSetter::State g_fuel_shown = dash::FuelSetter::State::kIdle;

// Alert state for the shift light: written by the UI task at 20 Hz, read by
// the shift_light task, shared through this spinlock.
portMUX_TYPE g_led_mux = portMUX_INITIALIZER_UNLOCKED;
dash::AlertView g_led_alerts;
dash::LightSettings g_lights;  // Settings screen; written by the UI task, read by shift_light
int64_t g_led_alerts_us = 0;
bool g_leds_ok = false;

void subscribeWatchdog(const char* task_name) {
  const esp_err_t err = esp_task_wdt_add(nullptr);
  if (err != ESP_OK) {
    Serial.printf("WARNING: task '%s' could not subscribe to the watchdog: %s\r\n", task_name,
                  esp_err_to_name(err));
  }
}

const char* screenName(dash_ui::Screen s) {
  switch (s) {
    case dash_ui::Screen::kHome: return "Home";
    case dash_ui::Screen::kCritical: return "Critical";
    case dash_ui::Screen::kTuning: return "Engine tuning";
    case dash_ui::Screen::kPeaks: return "Peaks";
    case dash_ui::Screen::kDiagnostics: return "Diagnostics";
    case dash_ui::Screen::kSettings: return "Settings";
    case dash_ui::Screen::kSensors: return "Settings > Sensors";
    case dash_ui::Screen::kFuel: return "Settings > Fuel";
    default: return "?";
  }
}

// Touch events, from inside lv_timer_handler() in the UI task.
void onUiEvent(dash_ui::UiEvent ev, void*) {
  using dash_ui::Screen;
  using dash_ui::UiEvent;
  switch (ev) {
    case UiEvent::kTap:
      g_alerts.acknowledge();
      break;
    case UiEvent::kLongPress:
      if (g_ui.current() == Screen::kPeaks) {
        g_peaks.reset();
        g_knock_peaks.reset(g_snapshot);
        Serial.println("[DASH] peaks reset");
      } else if (g_ui.current() == Screen::kDiagnostics) {
        // Settings only while stopped (docs/node_b_ui.md "Settings").
        if (g_snapshot.engineRunning(esp_timer_get_time())) {
          Serial.println("[DASH] Settings are locked while the engine is running");
        } else {
          g_ui.show(Screen::kSettings);
        }
      }
      break;
    case UiEvent::kSensorsSave:
      Serial.println("[DASH] Sensors: Save is not sent to Node A yet (later step)");
      g_ui.show(Screen::kSettings);
      break;
    case UiEvent::kSensorsCancel:
      g_ui.show(Screen::kSettings);
      break;
    case UiEvent::kFuelSave: {
      const int64_t now_us = esp_timer_get_time();
      if (!g_can_ok) {
        g_ui.setFuelStatus(dash_ui::FuelStatus::kNoAnswer);
      } else if (g_snapshot.engineRunning(now_us)) {
        // Same rule as the rest of Settings; Node A checks it too.
        g_ui.setFuelStatus(dash_ui::FuelStatus::kEngineRunning);
      } else {
        portENTER_CRITICAL(&g_fuel_mux);
        const bool started = g_fuel_setter.start(g_ui.fuelBlend(), now_us);
        portEXIT_CRITICAL(&g_fuel_mux);
        if (started) g_ui.setFuelStatus(dash_ui::FuelStatus::kSending);
      }
      break;
    }
    case UiEvent::kFuelCancel:
      g_ui.show(Screen::kSettings);
      break;
    case UiEvent::kLightsChanged:
      portENTER_CRITICAL(&g_led_mux);
      g_lights = g_ui.lights();
      portEXIT_CRITICAL(&g_led_mux);
      break;
    case UiEvent::kLightsCommit:
      if (!settings_store::saveLights(g_ui.lights())) {
        Serial.println("[DASH] could not save the shift light settings to NVS");
      }
      break;
    case UiEvent::kScreenChanged:
    case UiEvent::kSensorToggled:
      break;
  }
}

// Fuel screen: send the set-fuel command (and its repeats) and show how it
// went; open the screen on the blend Node A has saved. UI task, every cycle.
void serviceFuel() {
  const int64_t now_us = esp_timer_get_time();
  p914::CanFrame frame;
  portENTER_CRITICAL(&g_fuel_mux);
  const bool send = g_fuel_setter.poll(now_us, frame);
  const dash::FuelSetter::State state = g_fuel_setter.state();
  const p914::CmdResult result = g_fuel_setter.result();
  const bool known = g_fuel_setter.known();
  const fuel::Blend saved = g_fuel_setter.saved();
  portEXIT_CRITICAL(&g_fuel_mux);
  if (send) can_bus::transmit(frame);  // failures are counted by the driver

  const dash_ui::Screen screen = g_ui.current();
  if (screen == dash_ui::Screen::kFuel && g_fuel_prev_screen != dash_ui::Screen::kFuel) {
    g_ui.setFuelKnown(known);
    if (known) g_ui.setFuelBlend(saved);  // else keep the last edit or the defaults
    g_fuel_shown = state;                  // an old answer is not news
  }
  g_fuel_prev_screen = screen;

  if (state == g_fuel_shown) return;
  g_fuel_shown = state;
  using dash_ui::FuelStatus;
  switch (state) {
    case dash::FuelSetter::State::kSending: g_ui.setFuelStatus(FuelStatus::kSending); break;
    case dash::FuelSetter::State::kDone:
      g_ui.setFuelKnown(true);
      g_ui.setFuelStatus(FuelStatus::kSaved);
      Serial.println("[DASH] fuel blend saved on Node A");
      break;
    case dash::FuelSetter::State::kRefused:
      g_ui.setFuelStatus(result == p914::CmdResult::kEngineRunning ? FuelStatus::kEngineRunning
                                                                    : FuelStatus::kRefused);
      Serial.printf("[DASH] Node A refused the fuel blend: %s\r\n", p914::cmdResultName(result));
      break;
    case dash::FuelSetter::State::kNoAnswer:
      g_ui.setFuelStatus(FuelStatus::kNoAnswer);
      Serial.println("[DASH] Node A did not answer the fuel blend");
      break;
    case dash::FuelSetter::State::kIdle: break;
  }
}

// Copy the store, run the alert engine and the peaks, and hand the screens
// a fresh view. 20 Hz, the rate the alert rules are written for.
void refreshView() {
  const int64_t now_us = esp_timer_get_time();
  portENTER_CRITICAL(&g_store_mux);
  g_snapshot = g_store;
  portEXIT_CRITICAL(&g_store_mux);

  g_alerts.evaluate(g_snapshot, now_us);
  g_knock.update(g_snapshot, now_us);
  g_knock_peaks.update(g_snapshot, now_us);
  g_peaks.update(g_snapshot, now_us);

  dash::ViewSources src;
  src.store = &g_snapshot;
  src.alerts = &g_alerts;
  src.knock = &g_knock;
  src.knock_peaks = &g_knock_peaks;
  src.peaks = &g_peaks;
  src.settings = g_settings;
  if (g_can_ok) {
    const can_bus::Counters c = can_bus::counters();
    src.can.rx_frames = c.rx_frames;
    src.can.tx_frames = c.tx_queued;
    src.can.errors = c.bus_errors;
  }
  dash::buildView(src, now_us, g_view);
  portENTER_CRITICAL(&g_led_mux);
  g_led_alerts = g_view.alert;
  g_led_alerts_us = now_us;
  portEXIT_CRITICAL(&g_led_mux);
  if (g_view.rpm.has_value) g_view.rpm.fraction = g_needle.position();
  g_ui.update(g_view);

  if (g_view.alert.buzzer_on != g_buzzer_on && dash_hw::buzzer(g_i2c, g_view.alert.buzzer_on)) {
    g_buzzer_on = g_view.alert.buzzer_on;
  }
}

// The needle runs faster than the rest of the view: the newest RPM straight
// from the store, smoothed.
void refreshNeedle() {
  const int64_t now_us = esp_timer_get_time();
  portENTER_CRITICAL(&g_store_mux);
  const dash::Reading rpm = g_store.read(dash::Sig::kRpm, now_us);
  portEXIT_CRITICAL(&g_store_mux);
  const bool live = (rpm.state == p914::SignalState::kOk || rpm.state == p914::SignalState::kFault) &&
                    !isnan(rpm.value);
  const float fraction = live ? constrain(rpm.value / g_settings.gauge_max_rpm, 0.0f, 1.0f) : 0.0f;
  g_ui.moveNeedle(g_needle.update(live, fraction, now_us));
}

// Paced by the display, not by a timer: one pass per picture of the panel.
void uiTask(void*) {
  subscribeWatchdog("ui");
  if (!dash_hw::notifyOnVsync(xTaskGetCurrentTaskHandle())) {
    Serial.println("WARNING: no vsync signal, the screen is paced by a timer");
  }
  const int64_t splash_end_us = esp_timer_get_time() + static_cast<int64_t>(cfg::kSplashMs) * 1000;
  bool splash = true;
  int64_t next_view_us = 0;
  for (;;) {
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(cfg::kVsyncTimeoutMs));
    esp_task_wdt_reset();
    const int64_t now_us = esp_timer_get_time();
    if (splash && now_us >= splash_end_us) {
      splash = false;
      g_ui.hideSplash();
    }
    if (!g_blocked) {
      serviceFuel();
      refreshNeedle();
      if (now_us >= next_view_us) {
        next_view_us = now_us + static_cast<int64_t>(cfg::kViewPeriodMs) * 1000;
        refreshView();
      }
    }
    lv_timer_handler();
    lv_refr_now(nullptr);  // draw this pass's changes now, not at LVGL's next refresh timer
  }
}

// 100 Hz straight from the store, so the LEDs never wait on screen drawing.
// One start-up sweep, then the shift pattern (or the red critical flash).
void shiftLightTask(void*) {
  subscribeWatchdog("shift_light");
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(cfg::kShiftPeriodMs);
  dash::ShiftConfig shift_cfg;
  const int64_t start_us = esp_timer_get_time();
  const int64_t max_age_us = static_cast<int64_t>(cfg::kShiftAlertMaxAgeMs) * 1000;
  static dash::DashStore store;  // this task only; static to keep it off the small stack
  dash::LedFrame frame;
  uint32_t failures = 0;
  int64_t last_print_us = 0;
  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    esp_task_wdt_reset();
    const int64_t now_us = esp_timer_get_time();
    uint8_t level = shift_cfg.day_level;  // start-up sweep at full brightness
    if (!dash::bootSweep(shift_cfg, now_us - start_us, frame)) {
      dash::AlertView alerts;
      dash::LightSettings lights;
      portENTER_CRITICAL(&g_store_mux);
      store = g_store;
      portEXIT_CRITICAL(&g_store_mux);
      portENTER_CRITICAL(&g_led_mux);
      if (now_us - g_led_alerts_us <= max_age_us) alerts = g_led_alerts;
      lights = g_lights;
      portEXIT_CRITICAL(&g_led_mux);
      shift_cfg.enabled = lights.enabled;
      dash::shiftLight(shift_cfg, alerts, store, now_us, frame);
      // A critical alert always flashes at full brightness, whatever the
      // switch and slider say.
      level = alerts.leds_override ? 255 : dash::brightnessLevel(lights.brightness_pct);
    }
    dash::applyBrightness(frame, level, shift_cfg.max_current_ma);
    if (!shift_leds::show(frame)) {
      ++failures;
      if (now_us - last_print_us >= static_cast<int64_t>(cfg::kShiftErrorPrintMs) * 1000) {
        last_print_us = now_us;
        Serial.printf("[LEDS] write to the strip failed (%lu so far)\r\n",
                      static_cast<unsigned long>(failures));
      }
    }
  }
}

void canRxTask(void*) {
  subscribeWatchdog("can_rx");
  p914::CanFrame frame;
  for (;;) {
    esp_task_wdt_reset();
    if (!can_bus::receive(frame, cfg::kCanRxWaitMs)) continue;
    const int64_t now_us = esp_timer_get_time();
    portENTER_CRITICAL(&g_store_mux);
    g_store.onFrame(frame, now_us);
    portEXIT_CRITICAL(&g_store_mux);
    portENTER_CRITICAL(&g_fuel_mux);
    g_fuel_setter.onFrame(frame);
    portEXIT_CRITICAL(&g_fuel_mux);
  }
}

p914::NodeState nodeState() {
  if (g_blocked) return p914::NodeState::kFault;
  if (g_degraded) return p914::NodeState::kDegraded;
  return p914::NodeState::kRunning;
}

void heartbeatTask(void*) {
  subscribeWatchdog("heartbeat");
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(cfg::kHeartbeatIntervalMs);
  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    esp_task_wdt_reset();
    p914::Heartbeat hb;
    hb.uptime_s = static_cast<uint32_t>(esp_timer_get_time() / 1000000);
    hb.node_state = nodeState();
    hb.reset_reason = g_boot.reset_reason;
    hb.node_specific = cfg::kHeartbeatNodeSpecificNa;
    p914::CanFrame f;
    p914::packHeartbeat(cfg::kNodeId, hb, f);
    can_bus::transmit(f);  // failures are counted by the driver
  }
}

// CAN recovery and the 5 s status line (serial output stays well under 1 Hz).
void healthTask(void*) {
  subscribeWatchdog("can_health");
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(cfg::kCanHealthPeriodMs);
  const int64_t status_period_us = static_cast<int64_t>(cfg::kStatusPrintMs) * 1000;
  int64_t next_status_us = esp_timer_get_time() + status_period_us;
  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    esp_task_wdt_reset();
    if (g_can_ok) can_bus::service();
    const int64_t now_us = esp_timer_get_time();
    if (now_us < next_status_us) continue;
    next_status_us += status_period_us;

    if (g_blocked) {
      Serial.printf("[BOARD] boot check FAILED (%s): dash not running. Fix the board, then re-run "
                    "node_b_bringup.\r\n",
                    g_reason);
      continue;
    }
    bool engine_heard = false;
    portENTER_CRITICAL(&g_store_mux);
    engine_heard = g_store.heartbeatSeen(p914::kNodeEngine);
    portEXIT_CRITICAL(&g_store_mux);
    const can_bus::Counters c = can_bus::counters();
    const lvgl_port::DrawStats d = lvgl_port::takeDrawStats();
    Serial.printf("[DRAW] %lu frames in %lu s, avg %.1f ms, max %.1f ms\r\n",
                  static_cast<unsigned long>(d.frames),
                  static_cast<unsigned long>(cfg::kStatusPrintMs / 1000),
                  d.frames > 0 ? d.total_us / 1000.0 / d.frames : 0.0, d.max_us / 1000.0);
    Serial.printf("[DASH] screen=%s engine node=%s | CAN %s rx=%lu tx=%lu tx_fail=%lu "
                  "bus_err=%lu TEC=%lu REC=%lu\r\n",
                  screenName(g_ui.current()), engine_heard ? "heard" : "not heard",
                  g_can_ok ? can_bus::stateName(c.state) : "OFF",
                  static_cast<unsigned long>(c.rx_frames), static_cast<unsigned long>(c.tx_queued),
                  static_cast<unsigned long>(c.tx_failed + c.tx_unconfirmed),
                  static_cast<unsigned long>(c.bus_errors), static_cast<unsigned long>(c.tec),
                  static_cast<unsigned long>(c.rec));
  }
}

void startTask(TaskFunction_t fn, const char* name, uint32_t stack, UBaseType_t prio) {
  if (xTaskCreatePinnedToCore(fn, name, stack, nullptr, prio, nullptr, ARDUINO_RUNNING_CORE) !=
      pdPASS) {
    Serial.printf("FATAL: could not create task '%s'\r\n", name);
  }
}

void addReason(const char* text) {
  const size_t used = strlen(g_reason);
  snprintf(g_reason + used, sizeof(g_reason) - used, "%s%s", used > 0 ? " " : "", text);
}

// The dash parts of the boot check: I2C chips, display, backlight, touch.
// Returns false if any of them failed (the reason is added to g_reason).
bool dashHardwareCheck(bool& touch_ok) {
  touch_ok = false;
  Serial.println("--- Dash hardware ---");
  if (!g_i2c.begin(pins::kI2cSda, pins::kI2cScl, cfg::kI2cHz, cfg::kI2cTimeoutMs)) {
    dash_hw::printOutcome(Outcome::kFail, "i2c_chips", "could not start I2C on GPIO15/7");
    addReason("i2c");
    return false;
  }
  bool ok = true;
  if (dash_hw::checkI2cDevices(g_i2c) != Outcome::kPass) {
    addReason("i2c_chips");
    ok = false;
  }
  if (!dash_hw::expanderBegin(g_i2c)) {
    dash_hw::printOutcome(Outcome::kFail, "display", "needs the I/O expander (LCD reset and CS)");
    addReason("expander");
    return false;
  }
  g_display_ok = dash_hw::displayBegin(g_i2c) == Outcome::kPass;
  if (!g_display_ok) {
    addReason("display");
    ok = false;
  }
  if (!dash_hw::backlightBegin()) {
    dash_hw::printOutcome(Outcome::kFail, "backlight", "PWM on GPIO%u did not start",
                          pins::kLcdBacklight);
    addReason("backlight");
    ok = false;
  }
  touch_ok = dash_hw::touchBegin(g_i2c) == Outcome::kPass;
  if (!touch_ok) {
    addReason("touch");
    ok = false;
  }
  return ok;
}

}  // namespace

void setup() {
  Serial.begin(cfg::kSerialBaud);
  Serial.println();
  Serial.printf("=== P914 Node B - dash v%s (step 1: screens on the board) ===\r\n",
                cfg::kFirmwareVersion);
  Serial.printf("Chip: %s rev %d | Flash: %lu bytes | PSRAM: %lu bytes\r\n", ESP.getChipModel(),
                ESP.getChipRevision(), static_cast<unsigned long>(ESP.getFlashChipSize()),
                static_cast<unsigned long>(ESP.getPsramSize()));

  g_boot = readBootInfo();
  Serial.printf("Boot #%lu, reset reason: %s (%u)%s\r\n",
                static_cast<unsigned long>(g_boot.boot_count), resetReasonName(g_boot.reset_reason),
                g_boot.reset_reason,
                g_boot.nvs_ok ? "" : " - NVS unavailable, boot counter not saved");
  Serial.printf("Protocol version %u, node %u (B)\r\n", p914::kProtocolVersion, cfg::kNodeId);

  esp_task_wdt_add(nullptr);
  const selftest::Report board = board_checks::runBootCheck(g_boot);
  bool touch_ok = false;
  const bool dash_ok = dashHardwareCheck(touch_ok);
  esp_task_wdt_delete(nullptr);

  g_blocked = board.blocksLiveOperation() || !dash_ok;
  g_degraded = board.verdict() == p914::BoardVerdict::kPassWithWarnings;
  if (board.blocksLiveOperation()) {
    char list[96] = {};
    board_checks::listChecks(board.failMask(), list, sizeof(list));
    addReason(list);
  }

  const bool can_hw_ok = (board.failMask() & p914::board_check::kCanLoopback) == 0;
  if (can_hw_ok) {
    g_can_ok = can_bus::begin();
    Serial.printf("CAN: %s (%lu bit/s, TX=GPIO%u RX=GPIO%u, normal mode)\r\n",
                  g_can_ok ? "started" : "FAILED", static_cast<unsigned long>(cfg::kCanBitrate),
                  pins::kCanTx, pins::kCanRx);
  } else {
    Serial.println("CAN: NOT started - loopback check failed, staying off the bus (check the "
                   "GPIO19-GPIO20 jumper or the transceiver)");
  }

  g_store.begin(esp_timer_get_time());
  g_lights = settings_store::loadLights();
  Serial.printf("Shift light settings: %s, brightness %u%%\r\n", g_lights.enabled ? "on" : "off",
                g_lights.brightness_pct);

  if (g_display_ok) {
    lv_display_t* disp = lvgl_port::begin(g_i2c, touch_ok);
    if (disp == nullptr) {
      Serial.println("FATAL: no RAM for the LVGL draw buffer - screen stays black");
      g_display_ok = false;
    } else {
      g_ui.create(disp);
      g_ui.setHandler(onUiEvent, nullptr);
      g_ui.setLights(g_lights);
      char version[24] = {};
      snprintf(version, sizeof(version), "FIRMWARE %s", cfg::kFirmwareVersion);
#ifdef P914_HAS_CUSTOM_SPLASH
      g_ui.setSplashImage(&p914_splash_image);
#endif
      g_ui.showSplash(version);
      if (g_blocked) {
        char upper[sizeof(g_reason)] = {};
        for (size_t i = 0; i + 1 < sizeof(upper) && g_reason[i] != '\0'; ++i) {
          upper[i] = static_cast<char>(toupper(static_cast<unsigned char>(g_reason[i])));
        }
        g_ui.showBootFailure(upper);
      }
      lv_timer_handler();  // first frame before the backlight comes on
      dash_hw::backlight(cfg::kBacklightPercent);
    }
  }

  if (g_blocked) {
    Serial.printf("LIVE OPERATION BLOCKED by the boot check (%s). The screen shows the failure; "
                  "only the heartbeat (state 3 = fault) is sent.\r\n",
                  g_reason);
  } else {
    Serial.println("Dash running. Swipe left/right to change screen. With no engine node on the "
                   "bus every value shows grey dashes and an amber ENGINE NODE LOST banner.");
  }

  if (!g_blocked) {
    g_leds_ok = shift_leds::begin();
    Serial.printf("Shift light: %s (%u LEDs on GPIO%u)\r\n",
                  g_leds_ok ? "started" : "FAILED to start the RMT output",
                  static_cast<unsigned>(dash::kLedCount), pins::kLedData);
    if (g_leds_ok) {
      startTask(shiftLightTask, "shift_light", cfg::kShiftTaskStack, cfg::kShiftTaskPrio);
    }
  }
  if (g_display_ok) startTask(uiTask, "ui", cfg::kUiTaskStack, cfg::kUiTaskPrio);
  if (g_can_ok) {
    startTask(canRxTask, "can_rx", cfg::kCanRxTaskStack, cfg::kCanRxTaskPrio);
    startTask(heartbeatTask, "heartbeat", cfg::kHeartbeatTaskStack, cfg::kHeartbeatTaskPrio);
  }
  startTask(healthTask, "can_health", cfg::kCanHealthTaskStack, cfg::kCanHealthTaskPrio);
}

void loop() {
  // All work runs in tasks; free the Arduino loop task.
  vTaskDelete(nullptr);
}
