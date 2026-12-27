// touch_test.cpp - see touch_test.h. The finger is an ordinary LVGL pointer
// device, so every touch takes the same path as on the board: hit testing,
// gestures, long-press timing and the screens' own event handlers.
//
// What this cannot see: the board's touch chip, and what src/node_b/main.cpp
// does with an event (that file needs the board).
#include "touch_test.h"

#include <cstdio>
#include <vector>

#include "../config.h"

namespace {

using dash_ui::Screen;
using dash_ui::UiEvent;

struct Finger {
  int32_t x = 0;
  int32_t y = 0;
  bool down = false;
};

Finger g_finger;
std::vector<UiEvent> g_events;
dash_ui::DashUi* g_ui = nullptr;
uint32_t* g_tick = nullptr;
int g_checks = 0;
int g_failed = 0;

void readFinger(lv_indev_t*, lv_indev_data_t* data) {
  data->point.x = g_finger.x;
  data->point.y = g_finger.y;
  data->state = g_finger.down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

void onEvent(UiEvent ev, void*) { g_events.push_back(ev); }

void wait(uint32_t ms) {
  for (uint32_t t = 0; t < ms; t += 10) {
    *g_tick += 10;
    lv_timer_handler();
  }
}

void press(int32_t x, int32_t y, uint32_t ms) {
  g_finger = {x, y, true};
  wait(ms);
  g_finger.down = false;
  wait(100);
}

void tap(int32_t x, int32_t y) { press(x, y, 100); }

// The finger moves on every tick: a read that finds it unmoved resets LVGL's
// swipe distance.
void drag(int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
  constexpr int kSteps = 30;  // 300 ms from end to end
  g_finger = {x0, y0, true};
  wait(50);
  for (int i = 1; i <= kSteps; ++i) {
    g_finger.x = x0 + (x1 - x0) * i / kSteps;
    g_finger.y = y0 + (y1 - y0) * i / kSteps;
    wait(10);
  }
  wait(50);
  g_finger.down = false;
  wait(100);
}

void swipeLeft() { drag(360, 240, 120, 240); }
void swipeRight() { drag(120, 240, 360, 240); }

int count(UiEvent ev) {
  int n = 0;
  for (const UiEvent e : g_events) n += e == ev ? 1 : 0;
  return n;
}

void check(const char* what, bool ok) {
  ++g_checks;
  if (ok) return;
  ++g_failed;
  std::fprintf(stderr, "FAIL: %s (on screen %d, %zu events)\n", what,
               static_cast<int>(g_ui->current()), g_events.size());
}

void open(Screen s, const dash::DashView& v) {
  g_ui->show(s);
  g_ui->update(v);
  wait(100);
  g_events.clear();
}

void startupTests(const dash::DashView& v) {
  g_ui->setStartupSeconds(5);
  g_ui->hideSplash();
  g_ui->update(v);
  check("startup check opens after the splash", g_ui->current() == Screen::kStartup);
  wait(6000);
  check("startup check ends on Home by itself", g_ui->current() == Screen::kHome);

  g_ui->hideSplash();
  press(240, 240, cfg::kLongPressMs + 200);
  check("holding the startup check skips to Home", g_ui->current() == Screen::kHome);

  g_ui->hideSplash();
  for (int i = 0; i < g_ui->startupPages(); ++i) tap(240, 240);
  check("tapping through the startup check ends on Home", g_ui->current() == Screen::kHome);
}

void loopTests(const dash::DashView& v) {
  static constexpr Screen kLoop[] = {Screen::kHome, Screen::kCritical, Screen::kTuning,
                                     Screen::kPeaks, Screen::kDiagnostics};
  constexpr int n = static_cast<int>(Screen::kLoopCount);

  open(Screen::kHome, v);
  for (int i = 1; i <= n; ++i) {
    swipeLeft();
    check("swipe left goes to the next screen", g_ui->current() == kLoop[i % n]);
  }
  for (int i = n - 1; i >= 0; --i) {
    swipeRight();
    check("swipe right goes to the previous screen", g_ui->current() == kLoop[i]);
  }
  check("each swipe is reported once", count(UiEvent::kScreenChanged) == 2 * n);
  check("a swipe is not also a tap or a hold",
        count(UiEvent::kTap) == 0 && count(UiEvent::kLongPress) == 0);

  for (const Screen s : kLoop) {
    open(s, v);
    tap(240, 240);
    check("tap is reported on every screen", count(UiEvent::kTap) == 1);
    open(s, v);
    press(240, 240, cfg::kLongPressMs + 200);
    check("2 s hold is reported on every screen", count(UiEvent::kLongPress) == 1);
    open(s, v);
    press(240, 240, cfg::kLongPressMs - 500);
    check("a shorter hold is not a long press", count(UiEvent::kLongPress) == 0);
  }
}

int g_redraws = 0;

void onRedraw(lv_event_t*) { ++g_redraws; }

// The UI task updates the screen many times a second: nothing may be redrawn
// while the values have not changed.
void redrawTests(const dash::DashView& v) {
  open(Screen::kDiagnostics, v);
  g_ui->update(v);
  wait(100);
  lv_display_t* disp = lv_display_get_default();
  // LVGL asks for a refresh with one of these, depending on the render mode.
  lv_display_add_event_cb(disp, onRedraw, LV_EVENT_INVALIDATE_AREA, nullptr);
  lv_display_add_event_cb(disp, onRedraw, LV_EVENT_REFR_REQUEST, nullptr);
  g_redraws = 0;
  lv_obj_invalidate(lv_screen_active());
  check("the redraw counter sees a redraw", g_redraws > 0);
  wait(100);
  g_redraws = 0;
  g_ui->update(v);
  check("Diagnostics redraws nothing when nothing changed", g_redraws == 0);
  lv_display_remove_event_cb_with_user_data(disp, onRedraw, nullptr);
}

void alertTests(const dash::DashView& alert) {
  open(Screen::kHome, alert);
  tap(240, 240);
  check("tap reaches the dash through a critical alert", count(UiEvent::kTap) == 1);
}

void settingsTests(const dash::DashView& v) {
  g_ui->setLights(dash::LightSettings{});
  open(Screen::kSettings, v);
  swipeLeft();
  check("swipes do not leave Settings", g_ui->current() == Screen::kSettings);

  open(Screen::kSettings, v);
  const bool was_on = g_ui->lights().enabled;
  tap(175, 172);  // the box
  check("shift light checkbox toggles", g_ui->lights().enabled != was_on);
  check("shift light checkbox is saved", count(UiEvent::kLightsCommit) == 1);
  g_events.clear();
  tap(260, 172);  // its label
  check("tapping the shift light label toggles it back", g_ui->lights().enabled == was_on);
  check("shift light checkbox is saved again", count(UiEvent::kLightsCommit) == 1);

  g_events.clear();
  drag(240, 236, 110, 236);
  const int low = g_ui->lights().brightness_pct;
  drag(low < 50 ? 120 : 110, 236, 370, 236);
  check("brightness slider follows the finger", g_ui->lights().brightness_pct > low);
  check("brightness is saved when the finger lifts", count(UiEvent::kLightsCommit) >= 1);

  g_events.clear();
  drag(240, 122, 80, 122);
  const int dim = g_ui->lights().screen_pct;
  check("screen brightness stops at its minimum", dim == dash::kMinScreenPct);
  drag(100, 122, 370, 122);
  check("screen brightness slider follows the finger", g_ui->lights().screen_pct > dim);
  check("screen brightness is saved when the finger lifts", count(UiEvent::kLightsCommit) >= 1);

  drag(240, 304, 370, 304);
  const int long_check = g_ui->lights().startup_check_s;
  drag(370, 304, 110, 304);
  check("startup time slider follows the finger", g_ui->lights().startup_check_s < long_check);

  tap(130, 358);
  check("SENSORS button opens Sensors", g_ui->current() == Screen::kSensors);
  open(Screen::kSettings, v);
  tap(240, 358);
  check("FUEL button opens Fuel", g_ui->current() == Screen::kFuel);
  open(Screen::kSettings, v);
  tap(350, 358);
  check("WI-FI button opens Wi-Fi", g_ui->current() == Screen::kWifi);
  open(Screen::kSettings, v);
  tap(240, 410);
  check("Settings BACK returns to Diagnostics", g_ui->current() == Screen::kDiagnostics);
}

void sensorTests(const dash::DashView& v) {
  g_ui->setSensorSetup(dash_ui::SensorSetup{});
  open(Screen::kSensors, v);
  const uint16_t installed = g_ui->sensorSetup().installed;
  const uint8_t nodes = g_ui->sensorSetup().fitted_nodes;
  tap(100, 107);  // first box, RPM
  check("a sensor box toggles", g_ui->sensorSetup().installed != installed);
  tap(100, 317);  // first node box, SECURITY
  check("a node box toggles", g_ui->sensorSetup().fitted_nodes != nodes);
  check("each toggle is reported", count(UiEvent::kSensorToggled) == 2);
  tap(176, 388);
  check("RESET TO DEFAULT restores the boxes",
        g_ui->sensorSetup().installed == installed && g_ui->sensorSetup().fitted_nodes == nodes);
  g_events.clear();
  tap(324, 388);
  check("Sensors BACK is reported", count(UiEvent::kSensorsCancel) == 1);
  tap(240, 426);
  check("Sensors SAVE is reported", count(UiEvent::kSensorsSave) == 1);
}

void fuelTests(const dash::DashView& v) {
  g_ui->setFuelBlend(fuel::Blend{});
  open(Screen::kFuel, v);
  const fuel::Blend start = g_ui->fuelBlend();
  tap(364, 276);
  check("fuel 1 octane + adds one", g_ui->fuelBlend().fuel1_octane == start.fuel1_octane + 1);
  tap(224, 276);
  check("fuel 1 octane - takes one off", g_ui->fuelBlend().fuel1_octane == start.fuel1_octane);
  tap(224, 328);
  check("fuel 2 octane - takes one off",
        g_ui->fuelBlend().fuel2_octane == start.fuel2_octane - 1);
  drag(380, 218, 240, 218);
  check("fuel share slider changes the blend", g_ui->fuelBlend().fuel1_pct != start.fuel1_pct);
  g_events.clear();
  tap(304, 412);
  check("Fuel SAVE is reported", count(UiEvent::kFuelSave) == 1);
  tap(176, 412);
  check("Fuel BACK is reported", count(UiEvent::kFuelCancel) == 1);
}

void wifiTests(const dash::DashView& v) {
  g_ui->setWifi(dash::WifiView{});
  open(Screen::kWifi, v);
  tap(240, 148);
  check("Wi-Fi checkbox on is reported", count(UiEvent::kWifiOn) == 1);
  g_ui->setWifi(dash::WifiView{});  // Node A says it is still off
  check("showing Node A's answer is not a tap", count(UiEvent::kWifiOff) == 0);
  dash::WifiView on;
  on.on = true;
  g_ui->setWifi(on);
  tap(240, 148);
  check("Wi-Fi checkbox off is reported", count(UiEvent::kWifiOff) == 1);
  tap(240, 410);
  check("Wi-Fi BACK returns to Settings", g_ui->current() == Screen::kSettings);
}

}  // namespace

int runTouchTests(dash_ui::DashUi& ui, lv_display_t* disp, uint32_t& tick_ms,
                  const dash::DashView& normal, const dash::DashView& alert) {
  g_ui = &ui;
  g_tick = &tick_ms;
  ui.setHandler(onEvent, nullptr);

  lv_indev_t* indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev, readFinger);
  lv_indev_set_display(indev, disp);
  lv_indev_set_long_press_time(indev, cfg::kLongPressMs);

  startupTests(normal);
  loopTests(normal);
  alertTests(alert);
  redrawTests(normal);
  settingsTests(normal);
  sensorTests(normal);
  fuelTests(normal);
  wifiTests(normal);

  std::printf("Touch tests: %d checks, %d failed\n", g_checks, g_failed);
  return g_failed;
}
