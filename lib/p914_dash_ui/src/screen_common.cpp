// screen_common.cpp - Shared parts of the dash pages: value labels and buttons.
#include "screens.h"

namespace dash_ui {
namespace detail {

void Value::create(lv_obj_t* parent, const lv_font_t* num_font, const lv_font_t* unit_font,
                   int32_t x, int32_t y) {
  row = plain(parent);
  lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(row, 6, 0);
  lv_obj_align(row, LV_ALIGN_CENTER, x, y);

  num = lv_label_create(row);
  lv_obj_set_style_text_font(num, num_font, 0);
  lv_obj_set_style_text_color(num, hex(colour::kStale), 0);
  lv_label_set_text(num, "---");

  // Line the unit up with the digits' baseline, not the bottom of the box.
  const int32_t lift = num_font->base_line - unit_font->base_line;
  unit = lv_label_create(row);
  lv_obj_set_style_text_font(unit, unit_font, 0);
  lv_obj_set_style_text_color(unit, hex(colour::kLabel), 0);
  lv_obj_set_style_translate_y(unit, -lift, 0);
  lv_label_set_text(unit, "");

  bang = lv_label_create(row);
  lv_obj_set_style_text_font(bang, unit_font, 0);
  lv_obj_set_style_text_color(bang, hex(colour::kAmber), 0);
  lv_obj_set_style_translate_y(bang, -lift, 0);
  lv_label_set_text(bang, "!");
  setVisible(bang, false);
}

void Value::set(const dash::ValueView& v, const char* unit_text) {
  setText(num, v.text);
  setColour(num, toneColour(v.tone));
  setText(unit, v.has_value ? unit_text : "");
  setVisible(unit, v.has_value && unit_text[0] != '\0');
  setVisible(bang, v.tone == dash::Tone::kFault);
}

lv_obj_t* settingCheckbox(lv_obj_t* parent, const char* text) {
  lv_obj_t* cb = lv_checkbox_create(parent);
  lv_checkbox_set_text_static(cb, text);
  lv_obj_set_style_text_font(cb, &dash_text_18, LV_PART_MAIN);
  lv_obj_set_style_text_color(cb, hex(colour::kAccent), LV_PART_MAIN);
  lv_obj_set_style_pad_column(cb, 12, LV_PART_MAIN);
  // The dash fonts have no tick symbol: take it from the LVGL default font.
  lv_obj_set_style_text_font(cb, LV_FONT_DEFAULT, LV_PART_INDICATOR);
  lv_obj_set_style_pad_all(cb, 6, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(cb, hex(colour::kUnlit), LV_PART_INDICATOR);
  lv_obj_set_style_border_color(cb, hex(colour::kText), LV_PART_INDICATOR);
  // Part and state are different enum types: combine them as a selector.
  const lv_style_selector_t checked = static_cast<lv_style_selector_t>(LV_PART_INDICATOR) |
                                      static_cast<lv_style_selector_t>(LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(cb, hex(colour::kGreen), checked);
  lv_obj_set_style_border_color(cb, hex(colour::kGreen), checked);
  lv_obj_set_style_text_color(cb, hex(colour::kBg), checked);
  lv_obj_set_ext_click_area(cb, 16);  // still an easy finger target
  return cb;
}

lv_obj_t* actionButton(lv_obj_t* parent, const char* text, int32_t x, int32_t y, bool primary) {
  lv_obj_t* b = lv_button_create(parent);
  lv_obj_set_size(b, 116, 40);
  lv_obj_align(b, LV_ALIGN_CENTER, x, y);
  lv_obj_set_style_radius(b, 12, 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_set_style_bg_color(b, hex(primary ? colour::kTab : colour::kBg), 0);
  lv_obj_set_style_border_color(b, hex(colour::kNav), 0);
  lv_obj_set_style_border_width(b, 2, 0);
  label(b, &dash_text_18, colour::kNav, text);
  return b;
}

lv_obj_t* Page::makeRoot(lv_obj_t* parent) {
  root = plain(parent);
  lv_obj_set_size(root, kScreenSize, kScreenSize);
  lv_obj_set_pos(root, 0, 0);
  return root;
}

}  // namespace detail
}  // namespace dash_ui
