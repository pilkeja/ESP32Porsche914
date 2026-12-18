// screen_common.cpp - Shared parts of the dash pages: value labels and tiles.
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

void Tile::create(lv_obj_t* parent, int32_t w, int32_t h, const char* caption_text,
                  const lv_font_t* num_font, const lv_font_t* unit_font, int32_t value_y,
                  const SegBarConfig* bar_cfg, int32_t bar_y) {
  box = plain(parent);
  lv_obj_set_size(box, w, h);
  lv_obj_set_style_radius(box, 10, 0);
  lv_obj_set_style_border_width(box, 2, 0);
  lv_obj_set_style_border_opa(box, LV_OPA_TRANSP, 0);
  caption = label(box, &dash_text_18, colour::kLabel, caption_text, 0, -h / 2 + 14);
  value.create(box, num_font, unit_font, 0, value_y);
  has_bar = bar_cfg != nullptr;
  if (has_bar) bar.create(box, 0, bar_y, *bar_cfg);
}

void Tile::set(const dash::ValueView& v, const char* unit_text) {
  setVisible(box, v.visible);
  if (!v.visible) return;
  value.set(v, unit_text);
  if (has_bar) bar.set(v.fraction, -1.0f, v.has_value);
  // The tile's border lights amber or red with its own alert.
  const bool alarm = v.has_value && (v.tone == dash::Tone::kWarning ||
                                     v.tone == dash::Tone::kCritical);
  lv_obj_set_style_border_color(box, toneColour(v.tone), 0);
  lv_obj_set_style_border_opa(box, alarm ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
}

lv_obj_t* actionButton(lv_obj_t* parent, const char* text, int32_t x, int32_t y, bool primary) {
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

lv_obj_t* Page::makeRoot(lv_obj_t* parent) {
  root = plain(parent);
  lv_obj_set_size(root, kScreenSize, kScreenSize);
  lv_obj_set_pos(root, 0, 0);
  return root;
}

}  // namespace detail
}  // namespace dash_ui
