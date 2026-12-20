// screen_critical.cpp - Screen 2, Critical: oil pressure and oil temp on top
// with side arcs; fuel pressure and CHT (hotter head) with bars; trans temp;
// and the two EGTs (bank 1 = cylinders 1-2, bank 2 = cylinders 3-4). Values
// take the amber or red of their own alert. Design: critical-screen.jpeg
// (James 2026-12-20). A sensor that is not fitted hides its tile.
#include <cstdint>
#include <cstdio>

#include "screens.h"

namespace dash_ui {
namespace detail {
namespace {

enum class Icon : uint8_t { kOilCan, kThermometer, kFuelPump, kEngine, kGear };

// Small line icons, 28 px square, drawn in the label grey.
void drawIcon(lv_layer_t* layer, const lv_area_t& area, void* ctx) {
  const auto kind = static_cast<Icon>(reinterpret_cast<uintptr_t>(ctx));
  const int32_t x = area.x1;
  const int32_t y = area.y1;
  const lv_color_t c = hex(colour::kLabel);
  auto line = [&](int32_t x1, int32_t y1, int32_t x2, int32_t y2, int32_t w = 2) {
    drawLine(layer, {x + x1, y + y1}, {x + x2, y + y2}, w, c);
  };
  switch (kind) {
    case Icon::kOilCan:
      line(4, 12, 4, 22); line(4, 22, 18, 22); line(18, 22, 18, 12); line(4, 12, 18, 12);
      line(18, 14, 26, 8); line(2, 8, 12, 8); line(12, 8, 12, 12);
      drawArc(layer, x + 24, y + 22, 2, 2, 0, 360, c);
      break;
    case Icon::kThermometer:
      line(11, 4, 11, 17); line(17, 4, 17, 17); line(11, 4, 17, 4);
      drawArc(layer, x + 14, y + 20, 5, 3, 0, 360, c);
      line(14, 9, 14, 18, 3);
      line(3, 27, 25, 27);
      break;
    case Icon::kFuelPump:
      line(4, 4, 4, 25); line(4, 4, 16, 4); line(16, 4, 16, 25); line(2, 25, 18, 25);
      line(6, 8, 14, 8); line(14, 8, 14, 13); line(6, 13, 14, 13); line(6, 8, 6, 13);
      line(16, 10, 22, 14); line(22, 14, 22, 22); line(22, 22, 25, 22);
      break;
    case Icon::kEngine:
      line(4, 10, 4, 22); line(4, 22, 22, 22); line(22, 22, 22, 10); line(4, 10, 22, 10);
      line(8, 5, 18, 5); line(13, 5, 13, 10); line(1, 14, 4, 14); line(22, 14, 26, 14);
      line(9, 15, 17, 15, 3);
      break;
    case Icon::kGear:
      drawArc(layer, x + 14, y + 14, 8, 2, 0, 360, c);
      drawArc(layer, x + 14, y + 14, 3, 2, 0, 360, c);
      for (int k = 0; k < 8; ++k) {
        const lv_point_precise_t a = polar(x + 14.0f, y + 14.0f, 9.0f, k * 45.0f);
        const lv_point_precise_t b = polar(x + 14.0f, y + 14.0f, 13.0f, k * 45.0f);
        drawLine(layer, a, b, 3, c);
      }
      break;
  }
}

lv_obj_t* icon(lv_obj_t* root, Icon kind, int32_t x, int32_t y) {
  return painter(root, x, y, 28, 28, &drawIcon,
                 reinterpret_cast<void*>(static_cast<uintptr_t>(kind)));
}

lv_obj_t* captionAt(lv_obj_t* root, const char* text, int32_t x, int32_t y) {
  lv_obj_t* l = label(root, &dash_text_18, colour::kLabel, text);
  lv_obj_align(l, LV_ALIGN_TOP_LEFT, x, y);
  return l;
}

SegBarConfig heatBar(int32_t width) {
  SegBarConfig c;
  c.width = width;
  c.height = 12;
  c.segments = 18;
  c.gap = 2;
  c.palette = Palette::kHeat;
  return c;
}

}  // namespace

void CriticalPage::createTile(lv_obj_t* root, Tile2& t, const char* cap, int32_t x, int32_t y,
                              int32_t bar_w, Icon2 ic, int32_t ix, int32_t iy) {
  t.caption = captionAt(root, cap, x, y);
  t.value.create(root, &dash_digits_44, &dash_text_18, 0, 0);
  lv_obj_align(t.value.row, LV_ALIGN_TOP_LEFT, x, y + 18);
  if (bar_w > 0) {
    t.has_bar = true;
    t.bar.create(root, x + bar_w / 2 - kCentre, y + 80 - kCentre, heatBar(bar_w));
  }
  if (ic != Icon2::kNone) t.icon = icon(root, static_cast<Icon>(ic), ix, iy);
}

void CriticalPage::create(lv_obj_t* parent, DashUi&) {
  makeRoot(parent);
  tickRing(root);

  // Side arcs for oil pressure (left) and oil temp (right).
  SegArcConfig left;
  left.radius = 186;
  left.width = 12;
  left.start_deg = 178.0f;  // fills upwards
  left.sweep_deg = 50.0f;
  left.segments = 10;
  left.gap_deg = 1.5f;
  left.palette = Palette::kCool;
  oil_arc_.create(root, kCentre, kCentre, left);
  SegArcConfig right = left;
  right.start_deg = 362.0f;
  right.sweep_deg = -50.0f;
  right.palette = Palette::kHeat;
  oil_temp_arc_.create(root, kCentre, kCentre, right);

  createTile(root, oil_, "OIL PRESS", 156, 80, 0, Icon2::kOilCan, 120, 134);
  createTile(root, oil_temp_, "OIL TEMP", 258, 80, 0, Icon2::kThermometer, 332, 134);
  createTile(root, fuel_press_, "FUEL PRESS", 92, 170, 124, Icon2::kFuelPump, 224, 236);
  createTile(root, cht_, "CHT", 258, 170, 116, Icon2::kEngine, 380, 236);
  createTile(root, trans_, "TRANS TEMP", 92, 260, 124, Icon2::kGear, 224, 326);

  // EGT, one per bank of two cylinders.
  egt_caption_ = label(root, &dash_text_18, colour::kLabel, "EXHAUST TEMP (EGT)", 0, 120);
  egt_b1_label_ = label(root, &dash_text_18, colour::kLabel, "B1:", -104, 148);
  egt1_.create(root, &dash_text_24, &dash_text_18, -50, 148);
  egt_b2_label_ = label(root, &dash_text_18, colour::kLabel, "B2:", 28, 148);
  egt2_.create(root, &dash_text_24, &dash_text_18, 82, 148);
  egt_divider_ = plain(root);
  lv_obj_set_size(egt_divider_, 2, 26);
  lv_obj_align(egt_divider_, LV_ALIGN_CENTER, -6, 148);
  lv_obj_set_style_bg_color(egt_divider_, hex(colour::kPanelBorder), 0);
  lv_obj_set_style_bg_opa(egt_divider_, LV_OPA_COVER, 0);
}

bool CriticalPage::hasContent(const dash::DashView& v) const {
  return v.oil.visible || v.oil_temp.visible || v.fuel_press.visible || v.cht.visible ||
         v.trans_temp.visible || v.egt.visible || v.egt2.visible;
}

void CriticalPage::setTile(Tile2& t, const dash::ValueView& v, const char* unit) {
  setVisible(t.caption, v.visible);
  setVisible(t.value.row, v.visible);
  if (t.icon != nullptr) setVisible(t.icon, v.visible);
  if (t.has_bar) setVisible(t.bar.obj(), v.visible);
  if (!v.visible) return;
  t.value.set(v, unit);
  if (t.has_bar) t.bar.set(v.fraction, -1.0f, v.has_value);
}

void CriticalPage::update(const dash::DashView& v) {
  setTile(oil_, v.oil, v.press_unit);
  setTile(oil_temp_, v.oil_temp, v.temp_unit);
  setTile(fuel_press_, v.fuel_press, v.press_unit);
  setTile(cht_, v.cht, v.temp_unit);
  setTile(trans_, v.trans_temp, v.temp_unit);

  char cap[8];
  if (v.cht_head != 0) {
    std::snprintf(cap, sizeof(cap), "CHT %u", static_cast<unsigned>(v.cht_head));
  } else {
    std::snprintf(cap, sizeof(cap), "CHT");
  }
  setText(cht_.caption, cap);

  setVisible(oil_arc_.obj(), v.oil.visible);
  oil_arc_.set(v.oil.fraction, -1.0f, v.oil.has_value);
  setVisible(oil_temp_arc_.obj(), v.oil_temp.visible);
  oil_temp_arc_.set(v.oil_temp.fraction, -1.0f, v.oil_temp.has_value);

  const bool any_egt = v.egt.visible || v.egt2.visible;
  setVisible(egt_caption_, any_egt);
  setVisible(egt_b1_label_, v.egt.visible);
  setVisible(egt1_.row, v.egt.visible);
  setVisible(egt_b2_label_, v.egt2.visible);
  setVisible(egt2_.row, v.egt2.visible);
  setVisible(egt_divider_, v.egt.visible && v.egt2.visible);
  if (v.egt.visible) egt1_.set(v.egt, v.temp_unit);
  if (v.egt2.visible) egt2_.set(v.egt2, v.temp_unit);
}

}  // namespace detail
}  // namespace dash_ui
