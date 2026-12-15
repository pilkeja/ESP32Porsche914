// screen_critical.cpp - Screen 2, Critical: oil pressure and oil temp large
// on top; fuel pressure, CHT (hotter head) and EGT smaller below. Each tile
// turns amber or red with its own alert. Not-fitted tiles are hidden and
// the row reflows. docs/node_b_ui.md "Layout of the busy screens"; design
// critical-screen.jpeg.
#include <cstdio>

#include "screens.h"

namespace dash_ui {
namespace detail {
namespace {

constexpr int32_t kTopY = -82;
constexpr int32_t kBottomY = 62;

SegBarConfig smallBar(Palette p) {
  SegBarConfig c;
  c.width = 96;
  c.height = 10;
  c.segments = 12;
  c.gap = 2;
  c.palette = p;
  return c;
}

// Spread the visible tiles of a row evenly.
void layoutRow(Tile* const* tiles, size_t n, int32_t y, int32_t pitch) {
  size_t shown = 0;
  for (size_t i = 0; i < n; ++i) {
    if (!lv_obj_is_hidden(tiles[i]->box)) ++shown;
  }
  int32_t x = -static_cast<int32_t>(shown > 0 ? shown - 1 : 0) * pitch / 2;
  for (size_t i = 0; i < n; ++i) {
    if (lv_obj_is_hidden(tiles[i]->box)) continue;
    lv_obj_align(tiles[i]->box, LV_ALIGN_CENTER, x, y);
    x += pitch;
  }
}

}  // namespace

void CriticalPage::create(lv_obj_t* parent, DashUi&) {
  makeRoot(parent);
  tickRing(root);

  // Side arcs for the two big values, as in the design.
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

  oil_.create(root, 144, 112, "OIL PRESS", &dash_digits_64, &dash_text_24, 12, nullptr, 0);
  oil_temp_.create(root, 144, 112, "OIL TEMP", &dash_digits_64, &dash_text_24, 12, nullptr, 0);

  const SegBarConfig fuel_bar = smallBar(Palette::kCool);
  const SegBarConfig heat_bar = smallBar(Palette::kHeat);
  fuel_press_.create(root, 116, 118, "FUEL", &dash_digits_44, &dash_text_18, 0, &fuel_bar, 38);
  cht_.create(root, 116, 118, "CHT", &dash_digits_44, &dash_text_18, 0, &heat_bar, 38);
  egt_.create(root, 116, 118, "EGT", &dash_digits_44, &dash_text_18, 0, &heat_bar, 38);
}

bool CriticalPage::hasContent(const dash::DashView& v) const {
  return v.oil.visible || v.oil_temp.visible || v.fuel_press.visible || v.cht.visible ||
         v.egt.visible;
}

void CriticalPage::update(const dash::DashView& v) {
  oil_.set(v.oil, v.press_unit);
  oil_temp_.set(v.oil_temp, v.temp_unit);
  fuel_press_.set(v.fuel_press, v.press_unit);
  cht_.set(v.cht, v.temp_unit);
  egt_.set(v.egt, v.temp_unit);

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

  Tile* const top[] = {&oil_, &oil_temp_};
  layoutRow(top, 2, kTopY, 150);
  Tile* const bottom[] = {&fuel_press_, &cht_, &egt_};
  layoutRow(bottom, 3, kBottomY, 122);
}

}  // namespace detail
}  // namespace dash_ui
