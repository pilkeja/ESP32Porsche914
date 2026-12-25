// screen_sensors.cpp - Settings > Sensors: one switch per sensor channel
// (installed or not) and per optional node (fitted or not). Opened from
// Settings only when the car is stopped. Changes are kept here until Save;
// the application then sends them to Node A (0x602) and stores the fitted
// nodes in Node B's NVS. docs/node_b_ui.md "Installed sensors";
// design sensor-settings.jpeg.
#include "screens.h"

namespace dash_ui {
namespace detail {
namespace {

// Channel order is p914::sensor_channel (without the 5 V supply monitor), which
// matches the first 14 dash::Sig values.
const char* const kChannelName[] = {"RPM",       "THROTTLE",   "MAP",      "OIL PRESS",
                                    "FUEL PRESS", "AFR",       "CHT CYL 1-2", "CHT CYL 3-4",
                                    "EGT CYL 1-2", "BATTERY",   "FUEL LEVEL", "OIL TEMP",
                                    "TRANS TEMP", "EGT CYL 3-4"};
constexpr uint8_t kNodeIds[] = {p914::kNodeSecurity, p914::kNodeGps, p914::kNodeKnock,
                                p914::kNodeChassis};
const char* const kNodeName[] = {"SECURITY", "GPS", "KNOCK", "CHASSIS"};

// Bit of channel i in SensorSetup::installed. Bit 12 is the 5 V supply monitor
// (not shown), so trans temp and EGT cylinders 3-4 use bits 13 and 14.
uint8_t channelBit(size_t i) { return static_cast<uint8_t>(i < 12 ? i : i + 1); }  // bit 12 = 5 V monitor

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

// Plain text that takes a tap (RESET, BACK).
lv_obj_t* textButton(lv_obj_t* parent, const char* text, int32_t x, int32_t y) {
  lv_obj_t* b = lv_button_create(parent);
  lv_obj_set_size(b, LV_SIZE_CONTENT, 34);
  lv_obj_align(b, LV_ALIGN_CENTER, x, y);
  lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_set_style_border_width(b, 0, 0);
  label(b, &dash_text_18, colour::kNav, text);
  return b;
}

}  // namespace

void SensorsPage::create(lv_obj_t* parent, DashUi& ui) {
  ui_ = &ui;
  makeRoot(parent);
  tickRing(root);

  status_ = label(root, &dash_text_18, colour::kAccent, "", 0, -154);
  for (size_t i = 0; i < kChannels; ++i) {
    box_[i] = checkbox(root, kChannelName[i]);
    const int32_t col = static_cast<int32_t>(i % 2);
    const int32_t row = static_cast<int32_t>(i / 2);
    lv_obj_align(box_[i], LV_ALIGN_TOP_LEFT, col == 0 ? 92 : 256, 98 + row * 26);
    lv_obj_add_event_cb(box_[i], &SensorsPage::onToggle, LV_EVENT_VALUE_CHANGED, this);
  }
  label(root, &dash_text_18, colour::kAccent, "NODES", 0, 52);
  for (size_t i = 0; i < kNodes; ++i) {
    node_box_[i] = checkbox(root, kNodeName[i]);
    lv_obj_align(node_box_[i], LV_ALIGN_TOP_LEFT, i % 2 == 0 ? 92 : 256,
                 308 + static_cast<int32_t>(i / 2) * 28);
    lv_obj_add_event_cb(node_box_[i], &SensorsPage::onToggle, LV_EVENT_VALUE_CHANGED, this);
  }
  reset_ = textButton(root, "RESET TO DEFAULT", -64, 148);
  cancel_ = textButton(root, "BACK", 84, 148);
  save_ = actionButton(root, "SAVE & APPLY", 0, 186, true);
  lv_obj_set_size(save_, 176, 34);
  lv_obj_add_event_cb(reset_, &SensorsPage::onButton, LV_EVENT_CLICKED, this);
  lv_obj_add_event_cb(cancel_, &SensorsPage::onButton, LV_EVENT_CLICKED, this);
  lv_obj_add_event_cb(save_, &SensorsPage::onButton, LV_EVENT_CLICKED, this);
  setStatus(SaveStatus::kEditing);
}

void SensorsPage::onToggle(lv_event_t* e) {
  auto* self = static_cast<SensorsPage*>(lv_event_get_user_data(e));
  lv_obj_t* target = static_cast<lv_obj_t*>(lv_event_get_target(e));
  for (size_t i = 0; i < kChannels; ++i) {
    if (self->box_[i] == target) self->ui_->toggleSensor(channelBit(i));
  }
  for (size_t i = 0; i < kNodes; ++i) {
    if (self->node_box_[i] == target) self->ui_->toggleNode(kNodeIds[i]);
  }
}

void SensorsPage::onButton(lv_event_t* e) {
  auto* self = static_cast<SensorsPage*>(lv_event_get_user_data(e));
  lv_obj_t* target = static_cast<lv_obj_t*>(lv_event_get_target(e));
  if (target == self->reset_) {
    self->ui_->resetSensors();
  } else {
    self->ui_->emit(target == self->save_ ? UiEvent::kSensorsSave : UiEvent::kSensorsCancel);
  }
}

void SensorsPage::setSetup(const SensorSetup& s) {
  for (size_t i = 0; i < kChannels; ++i) {
    lv_obj_set_checked(box_[i], ((s.installed >> channelBit(i)) & 1u) != 0);
  }
  for (size_t i = 0; i < kNodes; ++i) {
    lv_obj_set_checked(node_box_[i], ((s.fitted_nodes >> kNodeIds[i]) & 1u) != 0);
  }
  setStatus(SaveStatus::kEditing);
}

void SensorsPage::setKnown(bool known) {
  known_ = known;
  setStatus(status_state_);
}

void SensorsPage::setStatus(SaveStatus status) {
  status_state_ = status;
  const char* text = "";
  uint32_t c = colour::kAmber;
  switch (status) {
    case SaveStatus::kEditing:
      text = known_ ? "SENSORS (TAP TO TOGGLE)" : "WAITING FOR ENGINE NODE";
      if (known_) c = colour::kAccent;
      break;
    case SaveStatus::kSending: text = "SAVING..."; c = colour::kLabel; break;
    case SaveStatus::kSaved: text = "SAVED"; c = colour::kGreen; break;
    case SaveStatus::kEngineRunning: text = "ENGINE RUNNING: NOT SAVED"; break;
    case SaveStatus::kRefused: text = "ENGINE NODE REFUSED IT"; break;
    case SaveStatus::kNoAnswer: text = "ENGINE NODE DID NOT ANSWER"; break;
  }
  setText(status_, text);
  setColour(status_, hex(c));
}

void SensorsPage::update(const dash::DashView& v) {
  // Live state as the text colour: white OK, amber fault or silent, grey
  // when not installed (helps when wiring in a new sensor).
  for (size_t i = 0; i < kChannels; ++i) {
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
