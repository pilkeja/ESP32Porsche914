// dash_ui.h - Node B dash screens (LVGL 9). Implements the screens in
// docs/node_b_ui.md, in the style of James's designs in docs/graphics/.
//
// The UI only draws: every value, colour and alert comes ready-made in a
// dash::DashView (lib/p914_dash, native-tested). Touches are passed back as
// UiEvents; the application decides what they do (acknowledge alerts, swap
// RPM/MPH, reset peaks, save the screen in NVS).
//
// No Arduino or ESP-IDF headers: the same code runs on the board and in the
// PC screen renderer (env:node_b_render), which draws every screen to a PNG in
// CI so the look can be reviewed without hardware. Everything is created
// once in create(); update() changes only what changed, with no heap use
// outside LVGL's own pool. Call from the UI task only.
//
// Touch: swipe left/right changes screen, tap and long-press are reported.
// The board's touch input device must set lv_indev_set_long_press_time(indev,
// 2000) so a long-press is the spec's 2 s.
#pragma once

#include <lvgl.h>
#include <stddef.h>
#include <stdint.h>

#include <fuel_blend.h>
#include <p914_dash.h>

namespace dash_ui {

constexpr int32_t kScreenSize = 480;  // round 480x480 panel

// The six swipeable screens, in order, then the screens off the loop.
enum class Screen : uint8_t {
  kHome,
  kCritical,
  kTuning,
  kPeaks,
  kDiagnostics,
  kLoopCount,       // screens before this are in the swipe loop
  kSettings = kLoopCount,  // Settings: screen and shift light brightness (only when stopped)
  kSensors,                // Settings > Sensors
  kFuel,                   // Settings > Fuel: the blend written into the logs
  kWifi,                   // Settings > Wi-Fi: Node A's garage Wi-Fi switch
  kStartup,                // startup check after the splash: not in the swipe loop
  kCount
};

enum class UiEvent : uint8_t {
  kTap,            // acknowledge alerts; on Home also swap RPM / MPH
  kLongPress,      // 2 s: reset peaks (Peaks) or open Settings (Diagnostics)
  kScreenChanged,  // swipe moved to another screen (save it in NVS)
  kSensorToggled,  // a switch on the Sensors screen changed (see sensorToggled())
  kSensorsSave,    // Save on the Sensors screen
  kSensorsCancel,  // Back on the Sensors screen (leave without sending)
  kLightsChanged,  // Settings switch or slider moved (see lights(); apply live)
  kLightsCommit,   // the finger came off the slider or the switch was flipped (save in NVS)
  kFuelSave,       // Save on the Fuel screen (send fuelBlend() to Node A)
  kFuelCancel,     // Back on the Fuel screen (leave without sending)
  kWifiOn,         // the Wi-Fi switch was turned on (ask Node A)
  kWifiOff,        // ... or off
};

// What the status line of the Fuel and Sensors screens says (set by the application).
enum class SaveStatus : uint8_t {
  kEditing,        // nothing sent yet
  kSending,        // waiting for Node A
  kSaved,          // Node A saved it
  kEngineRunning,  // refused: the engine turns
  kRefused,        // refused for another reason
  kNoAnswer,       // Node A did not answer
};

using UiHandler = void (*)(UiEvent ev, void* ctx);

// Sensors screen content: which channels are installed (bit per
// p914::sensor_channel) and which optional nodes are fitted (bit per node).
struct SensorSetup {
  uint16_t installed = 1u << p914::sensor_channel::kRpm;
  uint8_t fitted_nodes = 1u << p914::kNodeEngine;
};

class DashUi {
 public:
  // Build every screen on the display's active screen. Call once at boot.
  void create(lv_display_t* disp);
  void setHandler(UiHandler handler, void* ctx);

  // Copy the view onto the widgets. Call each UI frame (30 fps).
  void update(const dash::DashView& view);

  // Move only the RPM needle, between two update() calls (0..1 of the face).
  // Does nothing off the Home screen or without an RPM reading.
  void moveNeedle(float fraction);

  void show(Screen s);
  Screen current() const { return current_; }
  // Startup check list: number of pages, and which page is in view.
  int startupPages() const;
  void showStartupPage(int page);

  // Settings > Sensors: set the switches to Node A's list when the screen
  // opens (sends no event); kSensorsSave asks the application to send them.
  void setSensorSetup(const SensorSetup& setup);
  const SensorSetup& sensorSetup() const { return sensors_; }
  void setSensorStatus(SaveStatus status);
  // Node A's list has not been heard yet: the screen says so.
  void setSensorsKnown(bool known);

  // Settings screen: screen brightness, shift light on/off and brightness (kLightsChanged,
  // kLightsCommit). Set the saved values at boot with setLights().
  void setLights(const dash::LightSettings& lights);
  const dash::LightSettings& lights() const { return lights_; }

  // Settings > Fuel: the blend being edited. Set it to what Node A has saved
  // when the screen opens (setFuelBlend does not send an event); the screen's
  // buttons change it, and kFuelSave asks the application to send it.
  void setFuelBlend(const fuel::Blend& blend);
  const fuel::Blend& fuelBlend() const { return fuel_; }
  void setFuelStatus(SaveStatus status);
  // Node A has no blend saved yet: the screen says so.
  void setFuelKnown(bool known);

  // Settings > Wi-Fi: what Node A says about its garage Wi-Fi. Sends no event.
  void setWifi(const dash::WifiView& view);

  // Startup splash (3 s, cfg::kSplashMs): "914" and the firmware version, or
  // the owner's own picture. The picture is a 480x480 RGB565 image kept in
  // flash; it is made at build time from a local file that is never committed
  // (tools/make_splash.py). Call before showSplash().
  void setSplashImage(const lv_image_dsc_t* image);
  void showSplash(const char* version);
  // hideSplash() also starts the startup check: it pages through the node and
  // sensor list over kStartupMs, then goes to Home. A node LOST or a sensor
  // FAULT keeps it on the page with the problem until the screen is tapped.
  void hideSplash();
  // Length of the whole startup check in seconds (Settings screen, saved in
  // NVS by the application). Allowed 3..20; default 5.
  void setStartupSeconds(int seconds);
  int startupSeconds() const { return static_cast<int>(startup_ms_ / 1000); }
  // Boot check failed: red failure screen with the reason; the dash stays
  // out of normal operation.
  void showBootFailure(const char* reason);

  // Internal: called by the screens and the event handlers.
  void emit(UiEvent ev);
  const dash::DashView& lastView() const { return last_; }
  void step(int dir);  // swipe: +1 next, -1 previous
  void startupTick();             // 100 ms timer
  void startupPress();            // a touch on the screen
  void startupStep(int dir);      // startup check: +1 next page (tap, swipe left), -1 back (swipe right)
  void startupSkip();             // hold: leave the startup check for Home
  void toggleSensor(uint8_t channel);
  void toggleNode(uint8_t node);
  void resetSensors();  // RESET TO DEFAULT on the Sensors screen
  void lightsFromScreen(bool enabled, int brightness_pct, int startup_s, int screen_pct,
                        bool commit);
  void fuelFromScreen(const fuel::Blend& blend);

 private:
  uint32_t startup_ms_ = 5000;  // whole startup check, all pages (setting, default 5 s)
  void beginStartup();
  bool startupIssue(int* page) const;
  Screen current_ = Screen::kHome;
  bool startup_run_ = false;   // the automatic run is going
  bool startup_hold_ = false;  // run finished on a problem: waiting for a tap
  uint32_t startup_t0_ = 0;
  UiHandler handler_ = nullptr;
  void* handler_ctx_ = nullptr;
  dash::DashView last_;
  bool have_view_ = false;
  SensorSetup sensors_;
  dash::LightSettings lights_;
  fuel::Blend fuel_;
};

}  // namespace dash_ui
