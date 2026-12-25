// screen_wifi.cpp - Settings > Wi-Fi: the garage Wi-Fi switch. Node A owns the
// radio and its rules; this screen asks, and shows what Node A answers and
// the network to join. docs/node_b_ui.md "Garage Wi-Fi".
#include "screens.h"

namespace dash_ui {
namespace detail {

void WifiPage::create(lv_obj_t* parent, DashUi& ui) {
  ui_ = &ui;
  makeRoot(parent);
  tickRing(root);

  switch_ = lv_switch_create(root);
  lv_obj_set_size(switch_, 112, 36);
  lv_obj_set_ext_click_area(switch_, 16);
  lv_obj_align(switch_, LV_ALIGN_CENTER, 0, -92);
  lv_obj_set_style_bg_color(switch_, hex(colour::kUnlit), LV_PART_MAIN);
  // Part and state are different enum types: combine them as a selector.
  const lv_style_selector_t checked = static_cast<lv_style_selector_t>(LV_PART_INDICATOR) |
                                      static_cast<lv_style_selector_t>(LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(switch_, hex(colour::kUnlit), LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(switch_, hex(colour::kGreen), checked);
  lv_obj_set_style_bg_color(switch_, hex(colour::kText), LV_PART_KNOB);
  lv_obj_add_event_cb(switch_, &WifiPage::onSwitch, LV_EVENT_VALUE_CHANGED, this);

  headline_ = label(root, &dash_text_32, colour::kText, "", 0, -26);
  detail_ = label(root, &dash_text_18, colour::kLabel, "", 0, 16);
  network_ = label(root, &dash_text_32, colour::kText, "", 0, 70);

  back_ = actionButton(root, "BACK", 0, 170, true);
  lv_obj_add_event_cb(back_, &WifiPage::onBack, LV_EVENT_CLICKED, this);
}

void WifiPage::setView(const dash::WifiView& v) {
  if (v.on != lv_obj_has_state(switch_, LV_STATE_CHECKED)) {
    if (v.on) {
      lv_obj_add_state(switch_, LV_STATE_CHECKED);
    } else {
      lv_obj_remove_state(switch_, LV_STATE_CHECKED);
    }
  }
  setText(headline_, v.headline);
  setColour(headline_, hex(v.tone == dash::WifiTone::kGood      ? colour::kGreen
                           : v.tone == dash::WifiTone::kWarning ? colour::kAmber
                                                                : colour::kText));
  setText(detail_, v.detail);
  setText(network_, v.network);
}

void WifiPage::onSwitch(lv_event_t* e) {
  auto* self = static_cast<WifiPage*>(lv_event_get_user_data(e));
  self->ui_->emit(lv_obj_has_state(self->switch_, LV_STATE_CHECKED) ? UiEvent::kWifiOn
                                                                   : UiEvent::kWifiOff);
}

void WifiPage::onBack(lv_event_t* e) {
  static_cast<WifiPage*>(lv_event_get_user_data(e))->ui_->show(Screen::kSettings);
}

}  // namespace detail
}  // namespace dash_ui
