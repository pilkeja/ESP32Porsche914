// screen_fuel.cpp - Settings > Fuel: the blend that is written into every log.
// Fuel 1 (default octane 110) and fuel 2 (default octane 93) with a slider for
// fuel 1's share and a stepper for each octane number. Nothing is sent until
// Save; the application sends it to Node A (0x602, command 2) and reports the
// answer back with setFuelStatus(). BACK leaves the screen without sending. Opened from Settings only when the car is
// stopped. docs/node_b_ui.md "Fuel blend".
#include <stdio.h>

#include "screens.h"

namespace dash_ui {
namespace detail {
namespace {

constexpr int kShareStep = 5;  // the slider moves in 5 % steps

}  // namespace

lv_obj_t* FuelPage::stepButton(lv_obj_t* parent, const char* text, int32_t x, int32_t y) {
  lv_obj_t* b = lv_button_create(parent);
  lv_obj_set_size(b, 52, 40);
  lv_obj_align(b, LV_ALIGN_CENTER, x, y);
  lv_obj_set_style_radius(b, 12, 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_set_style_bg_color(b, hex(colour::kBg), 0);
  lv_obj_set_style_border_color(b, hex(colour::kPanelBorder), 0);
  lv_obj_set_style_border_width(b, 2, 0);
  label(b, &dash_text_24, colour::kText, text);
  lv_obj_add_event_cb(b, &FuelPage::onStep, LV_EVENT_CLICKED, this);
  return b;
}

void FuelPage::create(lv_obj_t* parent, DashUi& ui) {
  ui_ = &ui;
  makeRoot(parent);

  blend_text_ = label(root, &dash_text_32, colour::kText, "", 0, -128);
  estimate_ = label(root, &dash_text_18, colour::kAccent, "", 0, -92);

  label(root, &dash_text_18, colour::kLabel, "FUEL 1 SHARE", -86, -54);
  share_ = label(root, &dash_text_18, colour::kText, "100%", 92, -54);
  slider_ = lv_slider_create(root);
  lv_obj_set_size(slider_, 300, 18);
  lv_obj_align(slider_, LV_ALIGN_CENTER, 0, -22);
  lv_slider_set_range(slider_, 0, 100 / kShareStep);
  lv_obj_set_style_bg_color(slider_, hex(colour::kUnlit), LV_PART_MAIN);
  lv_obj_set_style_bg_color(slider_, hex(colour::kGreen), LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(slider_, hex(colour::kText), LV_PART_KNOB);
  lv_obj_set_style_pad_all(slider_, 8, LV_PART_KNOB);  // bigger knob for a finger
  lv_obj_add_event_cb(slider_, &FuelPage::onSlider, LV_EVENT_VALUE_CHANGED, this);

  static const char* const kRowName[2] = {"FUEL 1 OCTANE", "FUEL 2 OCTANE"};
  for (int i = 0; i < 2; ++i) {
    const int32_t y = 36 + i * 52;
    label(root, &dash_text_18, colour::kLabel, kRowName[i], -138, y);
    minus_[i] = stepButton(root, "-", -16, y);
    octane_[i] = label(root, &dash_text_32, colour::kText, "", 54, y);
    plus_[i] = stepButton(root, "+", 124, y);
  }

  status_ = label(root, &dash_text_18, colour::kLabel, "", 0, 128);
  cancel_ = actionButton(root, "BACK", -64, 172, false);
  save_ = actionButton(root, "SAVE", 64, 172, true);
  lv_obj_add_event_cb(cancel_, &FuelPage::onButton, LV_EVENT_CLICKED, this);
  lv_obj_add_event_cb(save_, &FuelPage::onButton, LV_EVENT_CLICKED, this);

  setBlend(fuel::Blend{});
}

void FuelPage::show(const fuel::Blend& blend) {
  char text[40];
  fuel::formatBlend(blend, text, sizeof(text));
  setText(blend_text_, text);
  const uint16_t est = fuel::estimateOctaneX10(blend);
  snprintf(text, sizeof(text), "ABOUT %u.%u OCTANE", static_cast<unsigned>(est / 10u),
           static_cast<unsigned>(est % 10u));
  setText(estimate_, text);
  snprintf(text, sizeof(text), "%u%%", static_cast<unsigned>(blend.fuel1_pct));
  setText(share_, text);
  lv_slider_set_value(slider_, blend.fuel1_pct / kShareStep, LV_ANIM_OFF);
  snprintf(text, sizeof(text), "%u", static_cast<unsigned>(blend.fuel1_octane));
  setText(octane_[0], text);
  snprintf(text, sizeof(text), "%u", static_cast<unsigned>(blend.fuel2_octane));
  setText(octane_[1], text);
}

void FuelPage::setBlend(const fuel::Blend& blend) {
  show(blend);
  setStatus(FuelStatus::kEditing);
}

void FuelPage::setKnown(bool known) {
  known_ = known;
  setStatus(status_state_);
}

void FuelPage::setStatus(FuelStatus status) {
  status_state_ = status;
  const char* text = "";
  uint32_t c = colour::kLabel;
  switch (status) {
    case FuelStatus::kEditing:
      text = known_ ? "SAVED ON THE ENGINE NODE" : "NOT SET YET: LOGS SAY SO";
      break;
    case FuelStatus::kSending: text = "SAVING..."; break;
    case FuelStatus::kSaved: text = "SAVED: GOES INTO THE LOGS"; c = colour::kGreen; break;
    case FuelStatus::kEngineRunning: text = "ENGINE RUNNING: NOT SAVED"; c = colour::kAmber; break;
    case FuelStatus::kRefused: text = "ENGINE NODE REFUSED IT"; c = colour::kAmber; break;
    case FuelStatus::kNoAnswer: text = "ENGINE NODE DID NOT ANSWER"; c = colour::kAmber; break;
  }
  setText(status_, text);
  setColour(status_, hex(c));
}

void FuelPage::onSlider(lv_event_t* e) {
  auto* self = static_cast<FuelPage*>(lv_event_get_user_data(e));
  fuel::Blend b = self->ui_->fuelBlend();
  b.fuel1_pct = static_cast<uint8_t>(lv_slider_get_value(self->slider_) * kShareStep);
  self->ui_->fuelFromScreen(b);
  self->show(self->ui_->fuelBlend());
}

void FuelPage::onStep(lv_event_t* e) {
  auto* self = static_cast<FuelPage*>(lv_event_get_user_data(e));
  lv_obj_t* target = static_cast<lv_obj_t*>(lv_event_get_target(e));
  fuel::Blend b = self->ui_->fuelBlend();
  for (int i = 0; i < 2; ++i) {
    const int delta = target == self->plus_[i] ? +1 : target == self->minus_[i] ? -1 : 0;
    if (delta == 0) continue;
    uint8_t& octane = i == 0 ? b.fuel1_octane : b.fuel2_octane;
    const int next = static_cast<int>(octane) + delta;
    if (next >= p914::kFuelOctaneMin && next <= p914::kFuelOctaneMax) {
      octane = static_cast<uint8_t>(next);
    }
  }
  self->ui_->fuelFromScreen(b);
  self->show(self->ui_->fuelBlend());
}

void FuelPage::onButton(lv_event_t* e) {
  auto* self = static_cast<FuelPage*>(lv_event_get_user_data(e));
  lv_obj_t* target = static_cast<lv_obj_t*>(lv_event_get_target(e));
  self->ui_->emit(target == self->save_ ? UiEvent::kFuelSave : UiEvent::kFuelCancel);
}

}  // namespace detail
}  // namespace dash_ui
