// screen_settings.cpp - Settings: shift light on/off switch and brightness
// slider, and the way on to Settings > Sensors and Settings > Fuel. Opened from Diagnostics with a
// 2 s hold, only when the car is stopped (the application checks that).
// Changes apply live (kLightsChanged) and are saved when the finger comes off
// the slider or the switch is flipped (kLightsCommit).
// docs/node_b_ui.md "Settings".
#include <stdio.h>

#include "screens.h"

namespace dash_ui {
namespace detail {

void SettingsPage::create(lv_obj_t* parent, DashUi& ui) {
  ui_ = &ui;
  makeRoot(parent);

  label(root, &dash_text_18, colour::kAccent, "SHIFT LIGHT", 0, -118);
  switch_ = lv_switch_create(root);
  lv_obj_set_size(switch_, 84, 42);
  lv_obj_align(switch_, LV_ALIGN_CENTER, 0, -72);
  lv_obj_set_style_bg_color(switch_, hex(colour::kUnlit), LV_PART_MAIN);
  lv_obj_set_style_bg_color(switch_, hex(colour::kGreen), LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(switch_, hex(colour::kText), LV_PART_KNOB);
  // Part and state are different enum types: combine them as a selector.
  const lv_style_selector_t checked = static_cast<lv_style_selector_t>(LV_PART_INDICATOR) |
                                      static_cast<lv_style_selector_t>(LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(switch_, hex(colour::kGreen), checked);
  lv_obj_add_event_cb(switch_, &SettingsPage::onSwitch, LV_EVENT_VALUE_CHANGED, this);

  label(root, &dash_text_18, colour::kAccent, "BRIGHTNESS", 0, -8);
  percent_ = label(root, &dash_text_24, colour::kText, "100%", 0, 24);
  slider_ = lv_slider_create(root);
  lv_obj_set_size(slider_, 280, 18);
  lv_obj_align(slider_, LV_ALIGN_CENTER, 0, 66);
  lv_slider_set_range(slider_, dash::kMinBrightnessPct, dash::kMaxBrightnessPct);
  lv_obj_set_style_bg_color(slider_, hex(colour::kUnlit), LV_PART_MAIN);
  lv_obj_set_style_bg_color(slider_, hex(colour::kGreen), LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(slider_, hex(colour::kText), LV_PART_KNOB);
  lv_obj_set_style_pad_all(slider_, 8, LV_PART_KNOB);  // bigger knob for a finger
  lv_obj_add_event_cb(slider_, &SettingsPage::onSlider, LV_EVENT_VALUE_CHANGED, this);
  lv_obj_add_event_cb(slider_, &SettingsPage::onSlider, LV_EVENT_RELEASED, this);

  sensors_button_ = actionButton(root, "SENSORS", -64, 112, false);
  fuel_button_ = actionButton(root, "FUEL", 64, 112, false);
  back_button_ = actionButton(root, "BACK", 0, 164, true);
  lv_obj_add_event_cb(sensors_button_, &SettingsPage::onButton, LV_EVENT_CLICKED, this);
  lv_obj_add_event_cb(fuel_button_, &SettingsPage::onButton, LV_EVENT_CLICKED, this);
  lv_obj_add_event_cb(back_button_, &SettingsPage::onButton, LV_EVENT_CLICKED, this);

  setLights(dash::LightSettings{});
}

void SettingsPage::showPercent(int pct) {
  char text[8];
  snprintf(text, sizeof(text), "%d%%", pct);
  setText(percent_, text);
}

void SettingsPage::setLights(const dash::LightSettings& lights) {
  if (lights.enabled) {
    lv_obj_add_state(switch_, LV_STATE_CHECKED);
  } else {
    lv_obj_remove_state(switch_, LV_STATE_CHECKED);
  }
  lv_slider_set_value(slider_, lights.brightness_pct, LV_ANIM_OFF);
  showPercent(lights.brightness_pct);
}

void SettingsPage::onSwitch(lv_event_t* e) {
  auto* self = static_cast<SettingsPage*>(lv_event_get_user_data(e));
  self->ui_->lightsFromScreen(lv_obj_has_state(self->switch_, LV_STATE_CHECKED),
                              lv_slider_get_value(self->slider_), true);
}

void SettingsPage::onSlider(lv_event_t* e) {
  auto* self = static_cast<SettingsPage*>(lv_event_get_user_data(e));
  const int pct = lv_slider_get_value(self->slider_);
  self->showPercent(pct);
  self->ui_->lightsFromScreen(lv_obj_has_state(self->switch_, LV_STATE_CHECKED), pct,
                              lv_event_get_code(e) == LV_EVENT_RELEASED);
}

void SettingsPage::onButton(lv_event_t* e) {
  auto* self = static_cast<SettingsPage*>(lv_event_get_user_data(e));
  lv_obj_t* target = static_cast<lv_obj_t*>(lv_event_get_target(e));
  self->ui_->show(target == self->sensors_button_ ? Screen::kSensors
                  : target == self->fuel_button_  ? Screen::kFuel
                                                  : Screen::kDiagnostics);
}

}  // namespace detail
}  // namespace dash_ui
