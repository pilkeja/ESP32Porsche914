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
// Settings: screen brightness, shift light on/off and brightness are saved in NVS (Settings screen,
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
//   ui        - LVGL (the only task that touches it), alerts, buzzer, once per panel picture
//   can_rx    - drains the TWAI RX queue into the dash store
//   can_health- TWAI state changes and bus-off recovery, status line every 5 s
//   heartbeat - 0x702 once a second
//   motion    - g-forces and turn rates from the board's QMI8658, 0x401 / 0x402 at 50 Hz
//   update    - firmware updates through Node A (src/node_update); radio off otherwise
//   console   - USB commands for them (wifi pass set, ota status)
#include <Arduino.h>
#include <Wire.h>

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>

#include <ota_image.h>
#include <p914_build_stamp.h>
#include <p914_can.h>
#include <p914_dash.h>
#include <p914_dash_ui.h>
#include <selftest.h>

#include "../node_a/i2c_bus.h"
#include "../node_update/node_update.h"
#include "board_checks.h"
#include "../shared/boot_info.h"
#include "../shared/can_bus.h"
#include "../shared/mem_report.h"
#include "config.h"
#include "dash_hw.h"
#include "lvgl_port.h"
#include "motion_sensor.h"
#include "pins.h"
#include "settings_store.h"

#ifdef P914_HAS_CUSTOM_SPLASH
// Made at build time by tools/make_splash.py from Graphics/porsche_splash.png
// (a local file, never committed). Without it the "914" placeholder is shown.
extern "C" const lv_image_dsc_t p914_splash_image;
#endif

// A new firmware is confirmed by src/node_update after 60 s of clean running,
// not by Arduino-ESP32 at start; until then a reset brings the old one back.
extern "C" bool verifyRollbackLater() { return true; }

namespace {

using selftest::Outcome;

// Update files are accepted only for this node, this chip and a newer build.
constexpr ota::Record kImageRecord =
    ota::makeRecord("p914-node-b", "esp32s3", build_stamp::kUnixSeconds);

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
uint8_t g_backlight_pct = 0;  // what the backlight is driven with now

// Settings > Fuel and Settings > Sensors: the "set fuel" and "set installed"
// commands to Node A. The can_rx task feeds the setters with every frame, the
// UI task starts and polls them, so all of it goes through this spinlock.
portMUX_TYPE g_setter_mux = portMUX_INITIALIZER_UNLOCKED;
dash::FuelSetter g_fuel_setter;
dash::InstalledSetter g_installed_setter;
dash::WifiLink g_wifi_link;
// UI task only.
dash_ui::Screen g_fuel_prev_screen = dash_ui::Screen::kHome;
dash::FuelSetter::State g_fuel_shown = dash::FuelSetter::State::kIdle;
dash_ui::Screen g_sensors_prev_screen = dash_ui::Screen::kHome;
bool g_sensors_filled = false;  // the boxes show Node A's list
dash::InstalledSetter::State g_sensors_shown = dash::InstalledSetter::State::kIdle;

// The motion task's newest reading, for the 5 s status line.
portMUX_TYPE g_motion_mux = portMUX_INITIALIZER_UNLOCKED;
qmi8658::Tracker g_motion_shown(cfg::kMotionBadToFault);

// Sequence number of 0x400, the shift light frame to Node C. UI task only.
uint8_t g_shift_seq = 0;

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
    case dash_ui::Screen::kWifi: return "Settings > Wi-Fi";
    default: return "?";
  }
}

// Fitted nodes: the ones saved on the Sensors screen plus every node heard
// since power-on. can_rx adds the heard ones.
uint8_t fittedNodes() {
  portENTER_CRITICAL(&g_store_mux);
  const uint8_t mask = g_store.config().fitted_nodes;
  portEXIT_CRITICAL(&g_store_mux);
  return mask;
}

// Save on the Sensors screen: the fitted nodes are this board's own setting,
// the sensors go to Node A. serviceSensors() shows how it went.
void saveSensors() {
  const int64_t now_us = esp_timer_get_time();
  if (g_snapshot.engineRunning(now_us)) {
    // Same rule as the rest of Settings; Node A checks it too.
    g_ui.setSensorStatus(dash_ui::SaveStatus::kEngineRunning);
    return;
  }
  const dash_ui::SensorSetup setup = g_ui.sensorSetup();
  if (!settings_store::saveNodes(setup.fitted_nodes)) {
    Serial.println("[DASH] could not save the fitted nodes to NVS");
  }
  portENTER_CRITICAL(&g_store_mux);
  g_store.setFittedNodes(setup.fitted_nodes);  // a node still talking comes back by itself
  portEXIT_CRITICAL(&g_store_mux);
  portENTER_CRITICAL(&g_setter_mux);
  const bool started = g_installed_setter.save(setup.installed, now_us);
  portEXIT_CRITICAL(&g_setter_mux);
  if (started) g_sensors_shown = dash::InstalledSetter::State::kIdle;  // show this save's outcome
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
      saveSensors();
      break;
    case UiEvent::kSensorsCancel:
      g_ui.show(Screen::kSettings);
      break;
    case UiEvent::kFuelSave: {
      const int64_t now_us = esp_timer_get_time();
      if (!g_can_ok) {
        g_ui.setFuelStatus(dash_ui::SaveStatus::kNoAnswer);
      } else if (g_snapshot.engineRunning(now_us)) {
        // Same rule as the rest of Settings; Node A checks it too.
        g_ui.setFuelStatus(dash_ui::SaveStatus::kEngineRunning);
      } else {
        portENTER_CRITICAL(&g_setter_mux);
        const bool started = g_fuel_setter.start(g_ui.fuelBlend(), now_us);
        portEXIT_CRITICAL(&g_setter_mux);
        if (started) g_ui.setFuelStatus(dash_ui::SaveStatus::kSending);
      }
      break;
    }
    case UiEvent::kFuelCancel:
      g_ui.show(Screen::kSettings);
      break;
    case UiEvent::kWifiOn:
    case UiEvent::kWifiOff:
      portENTER_CRITICAL(&g_setter_mux);
      g_wifi_link.set(ev == UiEvent::kWifiOn, esp_timer_get_time());
      portEXIT_CRITICAL(&g_setter_mux);
      break;
    case UiEvent::kLightsCommit:
      if (!settings_store::saveLights(g_ui.lights())) {
        Serial.println("[DASH] could not save the settings to NVS");
      }
      break;
    case UiEvent::kScreenChanged:
    case UiEvent::kSensorToggled:
    case UiEvent::kLightsChanged:  // read from the screen with every 0x400
      break;
  }
}

// Fuel screen: send the set-fuel command (and its repeats) and show how it
// went; open the screen on the blend Node A has saved. UI task, every cycle.
void serviceFuel() {
  const int64_t now_us = esp_timer_get_time();
  p914::CanFrame frame;
  portENTER_CRITICAL(&g_setter_mux);
  const bool send = g_fuel_setter.poll(now_us, frame);
  const dash::FuelSetter::State state = g_fuel_setter.state();
  const p914::CmdResult result = g_fuel_setter.result();
  const bool known = g_fuel_setter.known();
  const fuel::Blend saved = g_fuel_setter.saved();
  portEXIT_CRITICAL(&g_setter_mux);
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
  using dash_ui::SaveStatus;
  switch (state) {
    case dash::FuelSetter::State::kSending: g_ui.setFuelStatus(SaveStatus::kSending); break;
    case dash::FuelSetter::State::kDone:
      g_ui.setFuelKnown(true);
      g_ui.setFuelStatus(SaveStatus::kSaved);
      Serial.println("[DASH] fuel blend saved on Node A");
      break;
    case dash::FuelSetter::State::kRefused:
      g_ui.setFuelStatus(result == p914::CmdResult::kEngineRunning ? SaveStatus::kEngineRunning
                                                                    : SaveStatus::kRefused);
      Serial.printf("[DASH] Node A refused the fuel blend: %s\r\n", p914::cmdResultName(result));
      break;
    case dash::FuelSetter::State::kNoAnswer:
      g_ui.setFuelStatus(SaveStatus::kNoAnswer);
      Serial.println("[DASH] Node A did not answer the fuel blend");
      break;
    case dash::FuelSetter::State::kIdle: break;
  }
}

// Sensors screen: send the set-installed command (and its repeats) and show
// how it went; open the screen on Node A's list. UI task, every cycle.
void serviceSensors() {
  using dash::InstalledSetter;
  using dash_ui::SaveStatus;
  const int64_t now_us = esp_timer_get_time();
  p914::CanFrame frame;
  portENTER_CRITICAL(&g_setter_mux);
  const bool send = g_installed_setter.poll(now_us, frame);
  const InstalledSetter::State state = g_installed_setter.state();
  const p914::CmdResult result = g_installed_setter.result();
  const bool known = g_installed_setter.known();
  const uint16_t installed = g_installed_setter.installedMask();
  portEXIT_CRITICAL(&g_setter_mux);
  if (send) can_bus::transmit(frame);  // failures are counted by the driver

  const auto showList = [&]() {
    dash_ui::SensorSetup setup;
    if (known) setup.installed = installed;
    setup.fitted_nodes = fittedNodes();
    g_ui.setSensorsKnown(known);
    g_ui.setSensorSetup(setup);
    g_sensors_filled = known;
  };

  const dash_ui::Screen screen = g_ui.current();
  const bool on_screen = screen == dash_ui::Screen::kSensors;
  if (on_screen && g_sensors_prev_screen != dash_ui::Screen::kSensors) {
    showList();
    g_sensors_shown = state;  // an old answer is not news
  } else if (on_screen && known && !g_sensors_filled) {
    showList();  // Node A's list arrived while the screen was open
  }
  g_sensors_prev_screen = screen;

  if (state == g_sensors_shown) return;
  g_sensors_shown = state;
  switch (state) {
    case InstalledSetter::State::kSending: g_ui.setSensorStatus(SaveStatus::kSending); break;
    case InstalledSetter::State::kDone:
      showList();
      g_ui.setSensorStatus(SaveStatus::kSaved);
      Serial.printf("[DASH] sensors saved on Node A, installed 0x%04X\r\n",
                    static_cast<unsigned>(installed));
      break;
    case InstalledSetter::State::kRefused:
      showList();  // nothing changed: back to Node A's list
      g_ui.setSensorStatus(result == p914::CmdResult::kEngineRunning ? SaveStatus::kEngineRunning
                                                                     : SaveStatus::kRefused);
      Serial.printf("[DASH] Node A refused the sensor change: %s\r\n",
                    p914::cmdResultName(result));
      break;
    case InstalledSetter::State::kNoAnswer:
      g_ui.setSensorStatus(SaveStatus::kNoAnswer);
      Serial.println("[DASH] Node A did not answer the sensor change");
      break;
    case InstalledSetter::State::kIdle: break;
  }
}

// The backlight follows the Settings slider as it moves.
void applyBacklight() {
  const uint8_t pct = dash::backlightPct(g_ui.lights().screen_pct,
                                         g_view.alert.ring == dash::Ring::kFlashing);
  if (pct == g_backlight_pct) return;
  g_backlight_pct = pct;
  dash_hw::backlight(pct);
}

// Wi-Fi screen: send the switch (and its repeats), ask Node A how it stands
// while the screen is open, and show it. UI task, every cycle.
void serviceWifi() {
  const int64_t now_us = esp_timer_get_time();
  const bool open = g_ui.current() == dash_ui::Screen::kWifi;
  p914::CanFrame frame;
  portENTER_CRITICAL(&g_setter_mux);
  const bool send = g_wifi_link.poll(now_us, open, frame);
  const dash::WifiLink link = g_wifi_link;
  portEXIT_CRITICAL(&g_setter_mux);
  if (send && g_can_ok) can_bus::transmit(frame);  // failures are counted by the driver
  if (open) g_ui.setWifi(dash::wifiView(link, now_us));
}

// The shift light strip hangs off Node C: tell it what only the dash knows.
void sendShiftLight() {
  if (!g_can_ok) return;
  const dash::LightSettings lights = g_ui.lights();
  p914::ShiftLightState state;
  state.enabled = lights.enabled;
  state.brightness_pct = lights.brightness_pct;
  state.alert_override = g_view.alert.leds_override;
  state.alert_red = g_view.alert.leds_red;
  state.seq = g_shift_seq++;
  p914::CanFrame frame;
  p914::packShiftLight(state, frame);
  can_bus::transmit(frame);  // failures are counted by the driver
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
  portENTER_CRITICAL(&g_setter_mux);
  src.wifi = g_wifi_link.icon(now_us);
  portEXIT_CRITICAL(&g_setter_mux);
  dash::buildView(src, now_us, g_view);
  sendShiftLight();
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
  dash::Periodic view_timer(cfg::kViewPeriodMs);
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
      serviceSensors();
      serviceWifi();
      refreshNeedle();
      if (view_timer.due(now_us)) refreshView();
    }
    lv_timer_handler();
    lv_refr_now(nullptr);  // draw this pass's changes now, not at LVGL's next refresh timer
    if (!g_blocked) applyBacklight();
  }
}

void canRxTask(void*) {
  subscribeWatchdog("can_rx");
  p914::CanFrame frame;
  uint8_t node = 0;
  p914::Heartbeat hb;
  for (;;) {
    esp_task_wdt_reset();
    if (!can_bus::receive(frame, cfg::kCanRxWaitMs)) continue;
    const int64_t now_us = esp_timer_get_time();
    portENTER_CRITICAL(&g_store_mux);
    g_store.onFrame(frame, now_us);
    // A node that talks is fitted, saved on the Sensors screen or not.
    if (p914::decodeHeartbeat(frame, node, hb) && node <= p914::kNodeMax) {
      g_store.setFittedNodes(
          static_cast<uint8_t>(g_store.config().fitted_nodes | (1u << node)));
    }
    portEXIT_CRITICAL(&g_store_mux);
    portENTER_CRITICAL(&g_setter_mux);
    g_fuel_setter.onFrame(frame);
    g_installed_setter.onFrame(frame);
    g_wifi_link.onFrame(frame, now_us);
    portEXIT_CRITICAL(&g_setter_mux);
    node_update::onFrame(frame);
  }
}

// This node's own evidence for an update: no RPM and no speed on the bus.
bool parked() {
  const int64_t now_us = esp_timer_get_time();
  portENTER_CRITICAL(&g_store_mux);
  const bool running = g_store.engineRunning(now_us);
  const p914::GpsStatus gps = g_store.gpsStatus();
  const bool gps_fresh = g_store.gpsStatusFresh(now_us);
  portEXIT_CRITICAL(&g_store_mux);
  const bool moving = gps_fresh && (gps.fix_type == 2 || gps.fix_type == 3) &&
                      gps.speed_kph_x10 != p914::kNaU16 &&
                      gps.speed_kph_x10 >= cfg::kUpdateMovingKphX10;
  return !running && !moving;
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

// G-forces and turn rates for Node A's log. Information only: the dash does not
// show them, raises no alert from them and does not need the sensor to run.
void motionTask(void*) {
  subscribeWatchdog("motion");
  MotionSensor sensor(g_i2c);
  uint8_t seq = 0;
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(cfg::kMotionPeriodMs);
  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    esp_task_wdt_reset();
    sensor.poll();
    const qmi8658::Tracker reading = sensor.tracker();
    portENTER_CRITICAL(&g_motion_mux);
    g_motion_shown = reading;
    portEXIT_CRITICAL(&g_motion_mux);

    // With nobody else on the bus nothing gets sent, and 100 frames a second
    // would take the few send slots from the heartbeat and the shift light.
    const can_bus::State bus = can_bus::counters().state;
    if (bus != can_bus::State::kRunning && bus != can_bus::State::kErrorWarning) continue;
    p914::MotionAxes accel = reading.accel();
    p914::MotionAxes gyro = reading.gyro();
    accel.seq = seq;
    gyro.seq = seq;
    ++seq;
    p914::CanFrame frame;
    p914::packAccel(accel, frame);
    can_bus::transmit(frame);  // failures are counted by the driver
    p914::packGyro(gyro, frame);
    can_bus::transmit(frame);
  }
}

void printMotion() {
  portENTER_CRITICAL(&g_motion_mux);
  const qmi8658::Tracker reading = g_motion_shown;
  portEXIT_CRITICAL(&g_motion_mux);
  const p914::MotionAxes a = reading.accel();
  const p914::MotionAxes g = reading.gyro();
  if (a.x == p914::kNaI16) {
    Serial.printf("[MOTION] no reading (%s)\r\n", p914::stateName(a.state));
    return;
  }
  Serial.printf("[MOTION] g x=%.2f y=%.2f z=%.2f (%s) | deg/s x=%.1f y=%.1f z=%.1f (%s)\r\n",
                a.x / 1000.0, a.y / 1000.0, a.z / 1000.0, p914::stateName(a.state), g.x / 10.0,
                g.y / 10.0, g.z / 10.0, p914::stateName(g.state));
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
    mem_report::print();
    printMotion();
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

  g_store.setFittedNodes(settings_store::loadNodes());
  g_store.begin(esp_timer_get_time());
  const dash::LightSettings lights = settings_store::loadLights();
  Serial.printf("Shift light settings (sent to Node C): %s, brightness %u%%\r\n",
                lights.enabled ? "on" : "off", lights.brightness_pct);
  Serial.printf("Screen brightness: %u%%\r\n", lights.screen_pct);

  if (g_display_ok) {
    lv_display_t* disp = lvgl_port::begin(g_i2c, touch_ok);
    if (disp == nullptr) {
      Serial.println("FATAL: no RAM for the LVGL draw buffer - screen stays black");
      g_display_ok = false;
    } else {
      g_ui.create(disp);
      g_ui.setHandler(onUiEvent, nullptr);
      g_ui.setLights(lights);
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
      // A failed boot check is shown at the default, whatever is saved.
      g_backlight_pct = g_blocked ? dash::kDefaultScreenPct : lights.screen_pct;
      dash_hw::backlight(g_backlight_pct);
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

  node_update::Config update;
  update.node = cfg::kNodeId;
  update.board_ok = !g_blocked;
  update.can_ok = g_can_ok;
  update.send = &can_bus::transmit;
  update.safe = &parked;
  node_update::begin(kImageRecord, update);

  if (g_display_ok) startTask(uiTask, "ui", cfg::kUiTaskStack, cfg::kUiTaskPrio);
  if (g_can_ok) {
    startTask(canRxTask, "can_rx", cfg::kCanRxTaskStack, cfg::kCanRxTaskPrio);
    startTask(heartbeatTask, "heartbeat", cfg::kHeartbeatTaskStack, cfg::kHeartbeatTaskPrio);
  }
  if (g_can_ok && !g_blocked) {
    startTask(motionTask, "motion", cfg::kMotionTaskStack, cfg::kMotionTaskPrio);
  }
  startTask(healthTask, "can_health", cfg::kCanHealthTaskStack, cfg::kCanHealthTaskPrio);
  startTask(node_update::task, "update", node_update::kTaskStack, node_update::kTaskPrio);
  startTask(node_update::consoleTask, "console", node_update::kConsoleStack,
            node_update::kTaskPrio);
}

void loop() {
  // All work runs in tasks; free the Arduino loop task.
  vTaskDelete(nullptr);
}
