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
detail::SettingsPage g_settings;
detail::FuelPage g_fuel;
detail::Overlay g_overlay;

detail::Page* const g_pages[static_cast<size_t>(Screen::kCount)] = {
    &g_home, &g_critical, &g_tuning, &g_peaks, &g_diag, &g_settings, &g_sensors, &g_fuel};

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
      break;
    case LV_EVENT_GESTURE: {
      const lv_dir_t dir = lv_indev_get_gesture_dir(lv_indev_active());
      if (dir == LV_DIR_LEFT) {
        g_swiped = true;
        ui->step(+1);
      } else if (dir == LV_DIR_RIGHT) {
        g_swiped = true;
        ui->step(-1);
      }
      break;
    }
    case LV_EVENT_SHORT_CLICKED:
      if (!g_swiped) ui->emit(UiEvent::kTap);
      break;
    case LV_EVENT_LONG_PRESSED:
      if (!g_swiped) ui->emit(UiEvent::kLongPress);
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
  label(g_failure, &dash_text_32, colour::kRed, "BOOT CHECK FAILED", 0, -50);
  g_failure_reason = label(g_failure, &dash_text_24, colour::kText, "", 0, 0);
  lv_obj_set_width(g_failure_reason, 320);
  lv_obj_set_style_text_align(g_failure_reason, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(g_failure_reason, LV_LABEL_LONG_MODE_WRAP);
  label(g_failure, &dash_text_18, colour::kLabel, "DASH NOT RUNNING", 0, 70);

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

void DashUi::step(int dir) {
  if (current_ >= Screen::kLoopCount) return;  // settings screens: buttons only
  const int n = static_cast<int>(Screen::kLoopCount);
  int i = static_cast<int>(current_);
  // Skip screens with nothing fitted (Home always has RPM).
  for (int tries = 0; tries < n; ++tries) {
    i = (i + dir + n) % n;
    if (!have_view_ || g_pages[i]->hasContent(last_)) break;
  }
  show(static_cast<Screen>(i));
  emit(UiEvent::kScreenChanged);
}

void DashUi::setSensorSetup(const SensorSetup& setup) {
  sensors_ = setup;
  g_sensors.setSetup(sensors_);
}

void DashUi::toggleSensor(uint8_t channel) {
  sensors_.installed = static_cast<uint16_t>(sensors_.installed ^ (1u << channel));
  emit(UiEvent::kSensorToggled);
}

void DashUi::toggleNode(uint8_t node) {
  sensors_.fitted_nodes = static_cast<uint8_t>(sensors_.fitted_nodes ^ (1u << node));
  emit(UiEvent::kSensorToggled);
}

void DashUi::setLights(const dash::LightSettings& lights) {
  lights_.enabled = lights.enabled;
  lights_.brightness_pct = dash::clampBrightnessPct(lights.brightness_pct);
  g_settings.setLights(lights_);
}

void DashUi::lightsFromScreen(bool enabled, int brightness_pct, bool commit) {
  lights_.enabled = enabled;
  lights_.brightness_pct = dash::clampBrightnessPct(brightness_pct);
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
  g_fuel.setStatus(FuelStatus::kEditing);
}

void DashUi::setFuelStatus(FuelStatus status) { g_fuel.setStatus(status); }

void DashUi::setFuelKnown(bool known) { g_fuel.setKnown(known); }

void DashUi::showSplash(const char* version) {
  setText(g_splash_version, version);
  setVisible(g_splash, true);
}

void DashUi::hideSplash() { setVisible(g_splash, false); }

void DashUi::showBootFailure(const char* reason) {
  setText(g_failure_reason, reason);
  setVisible(g_failure, true);
}

}  // namespace dash_ui
