// screen_settings.cpp - Settings: screen brightness slider, shift light on/off
// checkbox and brightness slider, startup check time, and the way on to Settings > Sensors, Fuel and Wi-Fi. Opened from Diagnostics with a
// 2 s hold, only when the car is stopped (the application checks that).
// Changes apply live (kLightsChanged) and are saved when the finger comes off
// the slider or the box is tapped (kLightsCommit).
// docs/node_b_ui.md "Settings".
#include <stdio.h>

#include <initializer_list>

#include "screens.h"

namespace dash_ui {
namespace detail {

namespace {

lv_obj_t* styledSlider(lv_obj_t* root, int32_t y, int32_t lo, int32_t hi) {
  lv_obj_t* sl = lv_slider_create(root);
  lv_obj_set_size(sl, 280, 18);
  lv_obj_align(sl, LV_ALIGN_CENTER, 0, y);
  lv_slider_set_range(sl, lo, hi);
  lv_obj_set_style_bg_color(sl, hex(colour::kPanelBorder), LV_PART_MAIN);
  lv_obj_set_style_bg_color(sl, hex(colour::kGreen), LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(sl, hex(colour::kText), LV_PART_KNOB);
  lv_obj_set_style_pad_all(sl, 8, LV_PART_KNOB);  // bigger knob for a finger
  return sl;
}

}  // namespace

void SettingsPage::create(lv_obj_t* parent, DashUi& ui) {
  ui_ = &ui;
  makeRoot(parent);
  tickRing(root);

  screen_label_ = label(root, &dash_text_18, colour::kAccent, "SCREEN BRIGHTNESS", 0, -148);
  screen_slider_ = styledSlider(root, -118, dash::kMinScreenPct, dash::kMaxScreenPct);
  lv_obj_add_event_cb(screen_slider_, &SettingsPage::onSlider, LV_EVENT_VALUE_CHANGED, this);
  lv_obj_add_event_cb(screen_slider_, &SettingsPage::onSlider, LV_EVENT_RELEASED, this);

  // The label is part of the checkbox, so tapping the words works too.
  checkbox_ = lv_checkbox_create(root);
  lv_checkbox_set_text_static(checkbox_, "SHIFT LIGHT");
  lv_obj_set_style_text_font(checkbox_, &dash_text_18, LV_PART_MAIN);
  lv_obj_set_style_text_color(checkbox_, hex(colour::kAccent), LV_PART_MAIN);
  lv_obj_set_style_pad_column(checkbox_, 12, LV_PART_MAIN);
  // The dash fonts have no tick symbol: take it from the LVGL default font.
  lv_obj_set_style_text_font(checkbox_, LV_FONT_DEFAULT, LV_PART_INDICATOR);
  lv_obj_set_style_pad_all(checkbox_, 6, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(checkbox_, hex(colour::kUnlit), LV_PART_INDICATOR);
  lv_obj_set_style_border_color(checkbox_, hex(colour::kText), LV_PART_INDICATOR);
  // Part and state are different enum types: combine them as a selector.
  const lv_style_selector_t checked = static_cast<lv_style_selector_t>(LV_PART_INDICATOR) |
                                      static_cast<lv_style_selector_t>(LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(checkbox_, hex(colour::kGreen), checked);
  lv_obj_set_style_border_color(checkbox_, hex(colour::kGreen), checked);
  lv_obj_set_style_text_color(checkbox_, hex(colour::kBg), checked);
  lv_obj_set_ext_click_area(checkbox_, 16);  // still an easy finger target
  lv_obj_align(checkbox_, LV_ALIGN_CENTER, 0, -68);
  lv_obj_add_event_cb(checkbox_, &SettingsPage::onCheckbox, LV_EVENT_VALUE_CHANGED, this);

  percent_ = label(root, &dash_text_18, colour::kAccent, "SHIFT LIGHT BRIGHTNESS", 0, -32);
  slider_ = styledSlider(root, -4, dash::kMinBrightnessPct, dash::kMaxBrightnessPct);
  lv_obj_add_event_cb(slider_, &SettingsPage::onSlider, LV_EVENT_VALUE_CHANGED, this);
  lv_obj_add_event_cb(slider_, &SettingsPage::onSlider, LV_EVENT_RELEASED, this);

  startup_label_ = label(root, &dash_text_18, colour::kAccent, "STARTUP CHECK TIME", 0, 36);
  startup_slider_ = styledSlider(root, 64, dash::kMinStartupCheckS, dash::kMaxStartupCheckS);
  lv_obj_add_event_cb(startup_slider_, &SettingsPage::onSlider, LV_EVENT_VALUE_CHANGED, this);
  lv_obj_add_event_cb(startup_slider_, &SettingsPage::onSlider, LV_EVENT_RELEASED, this);

  sensors_button_ = actionButton(root, "SENSORS", -110, 118, false);
  fuel_button_ = actionButton(root, "FUEL", 0, 118, false);
  wifi_button_ = actionButton(root, "WI-FI", 110, 118, false);
  // Three in a row inside the red ring: a little narrower than elsewhere.
  for (lv_obj_t* b : {sensors_button_, fuel_button_, wifi_button_}) lv_obj_set_width(b, 100);
  back_button_ = actionButton(root, "BACK", 0, 170, true);
  lv_obj_add_event_cb(sensors_button_, &SettingsPage::onButton, LV_EVENT_CLICKED, this);
  lv_obj_add_event_cb(fuel_button_, &SettingsPage::onButton, LV_EVENT_CLICKED, this);
  lv_obj_add_event_cb(wifi_button_, &SettingsPage::onButton, LV_EVENT_CLICKED, this);
  lv_obj_add_event_cb(back_button_, &SettingsPage::onButton, LV_EVENT_CLICKED, this);

  setLights(dash::LightSettings{});
}

void SettingsPage::showValues(int pct, int startup_s, int screen_pct) {
  char text[40];
  snprintf(text, sizeof(text), "SCREEN BRIGHTNESS  %d%%", screen_pct);
  setText(screen_label_, text);
  snprintf(text, sizeof(text), "SHIFT LIGHT BRIGHTNESS  %d%%", pct);
  setText(percent_, text);
  snprintf(text, sizeof(text), "STARTUP CHECK TIME  %d s", startup_s);
  setText(startup_label_, text);
}

void SettingsPage::setLights(const dash::LightSettings& lights) {
  if (lights.enabled) {
    lv_obj_add_state(checkbox_, LV_STATE_CHECKED);
  } else {
    lv_obj_remove_state(checkbox_, LV_STATE_CHECKED);
  }
  lv_slider_set_value(slider_, lights.brightness_pct, LV_ANIM_OFF);
  lv_slider_set_value(startup_slider_, lights.startup_check_s, LV_ANIM_OFF);
  lv_slider_set_value(screen_slider_, lights.screen_pct, LV_ANIM_OFF);
  showValues(lights.brightness_pct, lights.startup_check_s, lights.screen_pct);
}

void SettingsPage::fromScreen(bool commit) {
  const int pct = lv_slider_get_value(slider_);
  const int secs = lv_slider_get_value(startup_slider_);
  const int screen = lv_slider_get_value(screen_slider_);
  showValues(pct, secs, screen);
  ui_->lightsFromScreen(lv_obj_has_state(checkbox_, LV_STATE_CHECKED), pct, secs, screen, commit);
}

void SettingsPage::onCheckbox(lv_event_t* e) {
  static_cast<SettingsPage*>(lv_event_get_user_data(e))->fromScreen(true);
}

void SettingsPage::onSlider(lv_event_t* e) {
  static_cast<SettingsPage*>(lv_event_get_user_data(e))
      ->fromScreen(lv_event_get_code(e) == LV_EVENT_RELEASED);
}

void SettingsPage::onButton(lv_event_t* e) {
  auto* self = static_cast<SettingsPage*>(lv_event_get_user_data(e));
  lv_obj_t* target = static_cast<lv_obj_t*>(lv_event_get_target(e));
  self->ui_->show(target == self->sensors_button_ ? Screen::kSensors
                  : target == self->fuel_button_  ? Screen::kFuel
                  : target == self->wifi_button_  ? Screen::kWifi
                                                  : Screen::kDiagnostics);
}

}  // namespace detail
}  // namespace dash_ui
