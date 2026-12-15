// screen_sensors.cpp - Settings > Sensors: one switch per sensor channel
// (installed or not) and per optional node (fitted or not). Opened from
// Settings only when the car is stopped. Changes are kept here until Save;
// the application then sends them to Node A (0x602, M5) and stores the
// fitted nodes in Node B's NVS. docs/node_b_ui.md "Installed sensors";
// design sensor-settings.jpeg.
#include "screens.h"

namespace dash_ui {
namespace detail {
namespace {

// Channel order is p914::sensor_channel, which matches dash::Sig for the
// first 12 channels.
const char* const kChannelName[] = {"RPM",       "THROTTLE",   "MAP",      "OIL PRESS",
                                    "FUEL PRESS", "AFR",       "CHT 1",    "CHT 2",
                                    "EGT",        "BATTERY",   "FUEL LEVEL", "OIL TEMP"};
constexpr uint8_t kNodeIds[] = {p914::kNodeGps, p914::kNodeKnock, p914::kNodeChassis};
const char* const kNodeName[] = {"GPS", "KNOCK", "CHASSIS"};

lv_obj_t* checkbox(lv_obj_t* parent, const char* text) {
  lv_obj_t* cb = lv_checkbox_create(parent);
  lv_checkbox_set_text_static(cb, text);
  lv_obj_set_style_text_font(cb, &dash_text_18, 0);
  lv_obj_set_style_text_color(cb, hex(colour::kText), 0);
  lv_obj_set_style_pad_column(cb, 10, 0);
  lv_obj_set_style_border_color(cb, hex(colour::kGreen), LV_PART_INDICATOR);
  lv_obj_set_style_border_width(cb, 2, LV_PART_INDICATOR);
  lv_obj_set_style_radius(cb, 4, LV_PART_INDICATOR);
  lv_obj_set_style_bg_opa(cb, LV_OPA_TRANSP, LV_PART_INDICATOR);
  // Part and state are different enum types: combine them as a selector
  // (C++20 deprecates bitwise operations between two enum types).
  const lv_style_selector_t checked = static_cast<lv_style_selector_t>(LV_PART_INDICATOR) |
                                      static_cast<lv_style_selector_t>(LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(cb, hex(colour::kGreen), checked);
  lv_obj_set_style_bg_opa(cb, LV_OPA_COVER, checked);
  lv_obj_set_style_border_color(cb, hex(colour::kDim), LV_PART_INDICATOR);
  lv_obj_set_style_border_color(cb, hex(colour::kGreen), checked);
  lv_obj_set_style_text_color(cb, hex(0x000000), checked);
  return cb;
}

lv_obj_t* button(lv_obj_t* parent, const char* text, int32_t x, int32_t y, bool primary) {
  lv_obj_t* b = lv_button_create(parent);
  lv_obj_set_size(b, 116, 40);
  lv_obj_align(b, LV_ALIGN_CENTER, x, y);
  lv_obj_set_style_radius(b, 12, 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_set_style_bg_color(b, hex(primary ? colour::kTab : colour::kBg), 0);
  lv_obj_set_style_border_color(b, hex(primary ? colour::kGreen : colour::kPanelBorder), 0);
  lv_obj_set_style_border_width(b, 2, 0);
  label(b, &dash_text_18, primary ? colour::kGreen : colour::kLabel, text);
  return b;
}

}  // namespace

void SensorsPage::create(lv_obj_t* parent, DashUi& ui) {
  ui_ = &ui;
  makeRoot(parent);
  lv_obj_t* ring = plain(root);
  lv_obj_set_size(ring, 452, 452);
  lv_obj_center(ring);
  lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_color(ring, hex(colour::kRed), 0);
  lv_obj_set_style_border_width(ring, 2, 0);
  lv_obj_set_style_border_opa(ring, LV_OPA_70, 0);

  label(root, &dash_text_18, colour::kAccent, "INSTALLED SENSORS (TAP TO TOGGLE)", 0, -158);
  for (size_t i = 0; i < kChannels; ++i) {
    box_[i] = checkbox(root, kChannelName[i]);
    const int32_t col = static_cast<int32_t>(i % 2);
    const int32_t row = static_cast<int32_t>(i / 2);
    lv_obj_align(box_[i], LV_ALIGN_TOP_LEFT, col == 0 ? 96 : 254, 104 + row * 34);
    lv_obj_add_event_cb(box_[i], &SensorsPage::onToggle, LV_EVENT_VALUE_CHANGED, this);
  }
  label(root, &dash_text_18, colour::kAccent, "FITTED NODES", 0, 74);
  for (size_t i = 0; i < kNodes; ++i) {
    node_box_[i] = checkbox(root, kNodeName[i]);
    lv_obj_align(node_box_[i], LV_ALIGN_TOP_LEFT, 82 + static_cast<int32_t>(i) * 112, 330);
    lv_obj_add_event_cb(node_box_[i], &SensorsPage::onToggle, LV_EVENT_VALUE_CHANGED, this);
  }
  lv_obj_t* cancel = button(root, "CANCEL", -64, 150, false);
  lv_obj_t* save = button(root, "SAVE", 64, 150, true);
  lv_obj_add_event_cb(cancel, &SensorsPage::onButton, LV_EVENT_CLICKED, this);
  lv_obj_add_event_cb(save, &SensorsPage::onButton, LV_EVENT_CLICKED, this);
  lv_obj_set_user_data(save, save);  // marks the save button
}

void SensorsPage::onToggle(lv_event_t* e) {
  auto* self = static_cast<SensorsPage*>(lv_event_get_user_data(e));
  lv_obj_t* target = static_cast<lv_obj_t*>(lv_event_get_target(e));
  for (size_t i = 0; i < kChannels; ++i) {
    if (self->box_[i] == target) self->ui_->toggleSensor(static_cast<uint8_t>(i));
  }
  for (size_t i = 0; i < kNodes; ++i) {
    if (self->node_box_[i] == target) self->ui_->toggleNode(kNodeIds[i]);
  }
}

void SensorsPage::onButton(lv_event_t* e) {
  auto* self = static_cast<SensorsPage*>(lv_event_get_user_data(e));
  lv_obj_t* target = static_cast<lv_obj_t*>(lv_event_get_target(e));
  self->ui_->emit(lv_obj_get_user_data(target) == target ? UiEvent::kSensorsSave
                                                          : UiEvent::kSensorsCancel);
}

void SensorsPage::setSetup(const SensorSetup& s) {
  for (size_t i = 0; i < kChannels; ++i) {
    lv_obj_set_checked(box_[i], ((s.installed >> i) & 1u) != 0);
  }
  for (size_t i = 0; i < kNodes; ++i) {
    lv_obj_set_checked(node_box_[i], ((s.fitted_nodes >> kNodeIds[i]) & 1u) != 0);
  }
}

void SensorsPage::update(const dash::DashView& v) {
  // Live state as the text colour: white OK, amber fault or silent, grey
  // when not installed (helps when wiring in a new sensor).
  for (size_t i = 0; i < kChannels && i < dash::kSigCount; ++i) {
    uint32_t c = colour::kText;
    switch (v.sig_state[i]) {
      case p914::SignalState::kOk: c = colour::kText; break;
      case p914::SignalState::kStale:
      case p914::SignalState::kFault: c = colour::kAmber; break;
      case p914::SignalState::kNotFitted: c = colour::kStale; break;
    }
    if (!lv_obj_is_checked(box_[i])) c = colour::kStale;
    setColour(box_[i], hex(c));
  }
}

}  // namespace detail
}  // namespace dash_ui
