#include "dash_ui.h"

#include "screens.h"

namespace dash_ui {
namespace {

// The UI is a single instance per display, created once at boot.
detail::HomePage g_home;
detail::CriticalPage g_critical;
detail::TuningPage g_tuning;
detail::PeaksPage g_peaks;
detail::DiagPage g_diag;
detail::SensorsPage g_sensors;
detail::StartupPage g_startup;
detail::SettingsPage g_settings;
detail::FuelPage g_fuel;
detail::WifiPage g_wifi;
detail::Overlay g_overlay;

detail::Page* const g_pages[static_cast<size_t>(Screen::kCount)] = {
    &g_home, &g_critical, &g_tuning, &g_peaks, &g_diag, &g_settings, &g_sensors, &g_fuel,
    &g_wifi, &g_startup};

lv_obj_t* g_splash = nullptr;
lv_obj_t* g_splash_version = nullptr;
lv_obj_t* g_failure = nullptr;
lv_obj_t* g_failure_reason = nullptr;
bool g_swiped = false;  // a swipe ends with a release: do not report it as a tap

detail::Page& page(Screen s) { return *g_pages[static_cast<size_t>(s)]; }

void screenEvent(lv_event_t* e) {
  auto* ui = static_cast<DashUi*>(lv_event_get_user_data(e));
  switch (lv_event_get_code(e)) {
    case LV_EVENT_PRESSED:
      g_swiped = false;
      ui->startupPress();
      break;
    case LV_EVENT_GESTURE: {
      const lv_dir_t dir = lv_indev_get_gesture_dir(lv_indev_active());
      const int d = dir == LV_DIR_LEFT ? +1 : (dir == LV_DIR_RIGHT ? -1 : 0);
      if (d != 0) {
        g_swiped = true;
        if (ui->current() == Screen::kStartup) {
          ui->startupStep(d);  // the startup check pages with the swipe, then ends
        } else {
          ui->step(d);
        }
      }
      break;
    }
    case LV_EVENT_SHORT_CLICKED:
      if (g_swiped) break;
      if (ui->current() == Screen::kStartup) {
        ui->startupStep(+1);
      } else {
        ui->emit(UiEvent::kTap);
      }
      break;
    case LV_EVENT_LONG_PRESSED:
      if (g_swiped) break;
      if (ui->current() == Screen::kStartup) {
        ui->startupSkip();
      } else {
        ui->emit(UiEvent::kLongPress);
      }
      break;
    default:
      break;
  }
}

lv_obj_t* fullScreen(lv_obj_t* parent, uint32_t bg) {
  lv_obj_t* o = plain(parent);
  lv_obj_set_size(o, kScreenSize, kScreenSize);
  lv_obj_set_style_bg_color(o, hex(bg), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_hidden(o, true);
  return o;
}

}  // namespace

namespace {
void startupTimerCb(lv_timer_t* t) {
  static_cast<DashUi*>(lv_timer_get_user_data(t))->startupTick();
}
}  // namespace

void DashUi::create(lv_display_t* disp) {
  lv_obj_t* scr = lv_display_get_screen_active(disp);
  lv_obj_remove_style_all(scr);
  lv_obj_set_style_bg_color(scr, hex(colour::kBg), 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
  lv_obj_set_scrollable(scr, false);
  lv_obj_add_event_cb(scr, screenEvent, LV_EVENT_ALL, this);

  for (detail::Page* p : g_pages) {
    p->create(scr, *this);
    setVisible(p->root, false);
  }
  g_sensors.setSetup(sensors_);
  g_settings.setLights(lights_);

  lv_obj_t* top = lv_display_get_layer_top(disp);
  g_overlay.create(top);

  // Splash: plain placeholder ("914" and the version). The owner's own
  // startup image is kept off GitHub.
  g_splash = fullScreen(top, colour::kBg);
  label(g_splash, &dash_digits_110, colour::kText, "914", 0, -30);
  lv_obj_t* bar = plain(g_splash);
  lv_obj_set_size(bar, 180, 4);
  lv_obj_align(bar, LV_ALIGN_CENTER, 0, 42);
  lv_obj_set_style_bg_color(bar, hex(colour::kRed), 0);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  label(g_splash, &dash_text_24, colour::kLabel, "TELEMETRY", 0, 72);
  g_splash_version = label(g_splash, &dash_text_18, colour::kDim, "", 0, 110);

  g_failure = fullScreen(top, 0x1A0000);
  lv_obj_set_style_radius(g_failure, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_color(g_failure, hex(colour::kRed), 0);
  lv_obj_set_style_border_width(g_failure, kRingWidth, 0);
  // The title stays put; the list of failed checks grows downwards under it,
  // with room for the longest one the board can build.
  label(g_failure, &dash_text_32, colour::kRed, "BOOT CHECK FAILED", 0, -105);
  g_failure_reason = label(g_failure, &dash_text_18, colour::kText, "", 0, 0);
  lv_obj_set_width(g_failure_reason, 320);
  // Placed inside the 48 px border, which the alignment counts from.
  lv_obj_align(g_failure_reason, LV_ALIGN_TOP_MID, 0, 120);
  lv_obj_set_style_text_align(g_failure_reason, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(g_failure_reason, LV_LABEL_LONG_MODE_WRAP);
  label(g_failure, &dash_text_18, colour::kLabel, "DASH NOT RUNNING", 0, 115);

  lv_timer_create(startupTimerCb, 100, this);
  show(current_);
}

void DashUi::setHandler(UiHandler handler, void* ctx) {
  handler_ = handler;
  handler_ctx_ = ctx;
}

void DashUi::emit(UiEvent ev) {
  if (handler_ != nullptr) handler_(ev, handler_ctx_);
}

void DashUi::update(const dash::DashView& view) {
  last_ = view;
  have_view_ = true;
  page(current_).update(last_);
  g_overlay.update(last_, current_, page(current_).title());
}

void DashUi::moveNeedle(float fraction) {
  if (current_ == Screen::kHome) g_home.moveNeedle(fraction);
}

void DashUi::show(Screen s) {
  if (s >= Screen::kCount) return;
  for (size_t i = 0; i < static_cast<size_t>(Screen::kCount); ++i) {
    setVisible(g_pages[i]->root, i == static_cast<size_t>(s));
  }
  current_ = s;
  if (have_view_) {
    page(current_).update(last_);
    g_overlay.update(last_, current_, page(current_).title());
  }
}

int DashUi::startupPages() const { return g_startup.pageCount(); }

void DashUi::showStartupPage(int page) { g_startup.showPage(page); }

void DashUi::step(int dir) {
  if (current_ >= Screen::kLoopCount) return;  // settings screens: buttons only
  const int n = static_cast<int>(Screen::kLoopCount);
  // Every screen stays in the loop, also with nothing fitted: it says so.
  const int i = (static_cast<int>(current_) + dir + n) % n;
  show(static_cast<Screen>(i));
  emit(UiEvent::kScreenChanged);
}

void DashUi::setSensorSetup(const SensorSetup& setup) {
  sensors_ = setup;
  g_sensors.setSetup(sensors_);
}

void DashUi::setSensorStatus(SaveStatus status) { g_sensors.setStatus(status); }

void DashUi::setSensorsKnown(bool known) { g_sensors.setKnown(known); }

void DashUi::toggleSensor(uint8_t channel) {
  sensors_.installed = static_cast<uint16_t>(sensors_.installed ^ (1u << channel));
  g_sensors.setStatus(SaveStatus::kEditing);
  emit(UiEvent::kSensorToggled);
}

void DashUi::resetSensors() {
  sensors_ = SensorSetup{};
  g_sensors.setSetup(sensors_);
  emit(UiEvent::kSensorToggled);
}

void DashUi::toggleNode(uint8_t node) {
  sensors_.fitted_nodes = static_cast<uint8_t>(sensors_.fitted_nodes ^ (1u << node));
  g_sensors.setStatus(SaveStatus::kEditing);
  emit(UiEvent::kSensorToggled);
}

void DashUi::setLights(const dash::LightSettings& lights) {
  lights_.enabled = lights.enabled;
  lights_.brightness_pct = dash::clampBrightnessPct(lights.brightness_pct);
  lights_.startup_check_s = dash::clampStartupCheckS(lights.startup_check_s);
  lights_.screen_pct = dash::clampScreenPct(lights.screen_pct);
  setStartupSeconds(lights_.startup_check_s);
  g_settings.setLights(lights_);
}

void DashUi::lightsFromScreen(bool enabled, int brightness_pct, int startup_s, int screen_pct,
                              bool commit) {
  lights_.enabled = enabled;
  lights_.brightness_pct = dash::clampBrightnessPct(brightness_pct);
  lights_.startup_check_s = dash::clampStartupCheckS(startup_s);
  lights_.screen_pct = dash::clampScreenPct(screen_pct);
  setStartupSeconds(lights_.startup_check_s);
  emit(UiEvent::kLightsChanged);
  if (commit) emit(UiEvent::kLightsCommit);
}

void DashUi::setFuelBlend(const fuel::Blend& blend) {
  if (!fuel::valid(blend)) return;
  fuel_ = blend;
  g_fuel.setBlend(fuel_);
}

void DashUi::fuelFromScreen(const fuel::Blend& blend) {
  if (!fuel::valid(blend)) return;
  fuel_ = blend;
  g_fuel.setStatus(SaveStatus::kEditing);
}

void DashUi::setFuelStatus(SaveStatus status) { g_fuel.setStatus(status); }

void DashUi::setFuelKnown(bool known) { g_fuel.setKnown(known); }

void DashUi::setWifi(const dash::WifiView& view) { g_wifi.setView(view); }

void DashUi::setSplashImage(const lv_image_dsc_t* image) {
  if (image == nullptr) return;
  lv_obj_clean(g_splash);  // drop the placeholder text
  g_splash_version = nullptr;
  lv_obj_t* img = lv_image_create(g_splash);
  lv_image_set_src(img, image);
  lv_obj_center(img);
}

void DashUi::showSplash(const char* version) {
  if (g_splash_version != nullptr) setText(g_splash_version, version);
  setVisible(g_splash, true);
}

void DashUi::hideSplash() {
  setVisible(g_splash, false);
  beginStartup();
}

void DashUi::setStartupSeconds(int seconds) {
  if (seconds < 3) seconds = 3;
  if (seconds > 20) seconds = 20;
  startup_ms_ = static_cast<uint32_t>(seconds) * 1000u;
}

void DashUi::beginStartup() {
  startup_run_ = true;
  startup_hold_ = false;
  startup_t0_ = lv_tick_get();
  g_startup.setHold(false);
  g_startup.showPage(0);
  show(Screen::kStartup);
}

bool DashUi::startupIssue(int* page) const {
  return have_view_ && g_startup.firstIssue(last_, page);
}

void DashUi::startupTick() {
  if (!startup_run_) return;
  if (current_ != Screen::kStartup) {
    startup_run_ = false;  // swiped away
    return;
  }
  const uint32_t elapsed = lv_tick_elaps(startup_t0_);
  const int n = g_startup.pageCount();
  if (elapsed < startup_ms_) {
    g_startup.showPage(static_cast<int>(elapsed * static_cast<uint32_t>(n) / startup_ms_));
    return;
  }
  startup_run_ = false;
  int page = 0;
  if (startupIssue(&page)) {
    startup_hold_ = true;
    g_startup.showPage(page);
    g_startup.setHold(true);
  } else {
    show(Screen::kHome);
    emit(UiEvent::kScreenChanged);
  }
}

// Touching the screen during the automatic run stops it, so the list can be
// read and paged by hand.
void DashUi::startupPress() {
  if (startup_run_ && current_ == Screen::kStartup) startup_run_ = false;
}

// Tap or swipe left on the startup check: next page; past the last page, or
// after a problem was shown, on to Home. Swipe right: previous page.
void DashUi::startupStep(int dir) {
  startup_run_ = false;
  const int page = g_startup.page();
  if (dir < 0) {
    if (startup_hold_) {
      startup_hold_ = false;
      g_startup.setHold(false);
    }
    g_startup.showPage(page - 1);
    return;
  }
  if (!startup_hold_ && page + 1 < g_startup.pageCount()) {
    g_startup.showPage(page + 1);
    return;
  }
  startupSkip();
}

void DashUi::startupSkip() {
  startup_run_ = false;
  startup_hold_ = false;
  g_startup.setHold(false);
  show(Screen::kHome);
  emit(UiEvent::kScreenChanged);
}

void DashUi::showBootFailure(const char* reason) {
  setText(g_failure_reason, reason);
  setVisible(g_failure, true);
}

}  // namespace dash_ui
