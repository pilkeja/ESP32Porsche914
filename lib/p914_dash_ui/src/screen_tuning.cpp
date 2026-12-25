// screen_tuning.cpp - Screen 3, Engine tuning: AFR on a rich-to-lean arc with
// the big number under it, and MAP and throttle with bars. Knock moved to the
// Peaks screen (James 2026-12-20). Design: engine-tuning.jpeg.
#include <cstdio>
#include <cstring>

#include "screens.h"

namespace dash_ui {
namespace detail {
namespace {

constexpr float kAfrMin = 10.0f;
constexpr float kAfrMax = 18.0f;
constexpr float kStoich = 14.7f;
constexpr float kAfrStart = 205.0f;
constexpr float kAfrSweep = 130.0f;
constexpr int32_t kAfrRadius = 146;
constexpr int32_t kAfrWidth = 18;

void drawAfrScale(lv_layer_t* layer, const lv_area_t& area, void*) {
  const float cx = (area.x1 + area.x2 + 1) / 2.0f;
  const float cy = (area.y1 + area.y2 + 1) / 2.0f;
  const float stoich = (kStoich - kAfrMin) / (kAfrMax - kAfrMin);
  const float sdeg = kAfrStart + kAfrSweep * stoich;
  // Stoichiometric tick across the arc, with its number above and name below.
  drawLine(layer, polar(cx, cy, kAfrRadius - kAfrWidth - 4, sdeg),
           polar(cx, cy, kAfrRadius + 5, sdeg), 3, hex(colour::kText));
  const lv_point_precise_t top = polar(cx, cy, kAfrRadius + 20, sdeg);
  drawText(layer, "14.7", &dash_text_18, hex(colour::kText), static_cast<int32_t>(top.x),
           static_cast<int32_t>(top.y));
  const lv_point_precise_t st = polar(cx, cy, kAfrRadius - kAfrWidth - 16, sdeg);
  drawText(layer, "STOICH", &dash_text_18, hex(colour::kDim), static_cast<int32_t>(st.x),
           static_cast<int32_t>(st.y));
  // RICH and LEAN under the two ends, 10.0 and 18.0 outside them.
  const lv_point_precise_t lo = polar(cx, cy, kAfrRadius - kAfrWidth - 18, kAfrStart + 8);
  drawText(layer, "RICH", &dash_text_18, hex(colour::kDim), static_cast<int32_t>(lo.x) + 8,
           static_cast<int32_t>(lo.y));
  const lv_point_precise_t hi = polar(cx, cy, kAfrRadius - kAfrWidth - 18, kAfrStart + kAfrSweep - 8);
  drawText(layer, "LEAN", &dash_text_18, hex(colour::kDim), static_cast<int32_t>(hi.x) - 8,
           static_cast<int32_t>(hi.y));
  const lv_point_precise_t a = polar(cx, cy, kAfrRadius + 8, kAfrStart - 6);
  drawText(layer, "10.0", &dash_text_18, hex(colour::kText), static_cast<int32_t>(a.x) - 16,
           static_cast<int32_t>(a.y) + 6);
  const lv_point_precise_t b = polar(cx, cy, kAfrRadius + 8, kAfrStart + kAfrSweep + 6);
  drawText(layer, "18.0", &dash_text_18, hex(colour::kText), static_cast<int32_t>(b.x) + 16,
           static_cast<int32_t>(b.y) + 6);
}

SegBarConfig wideBar(Palette p) {
  SegBarConfig c;
  c.width = 146;
  c.height = 12;
  c.segments = 18;
  c.gap = 2;
  c.palette = p;
  return c;
}

}  // namespace

void TuningPage::createReading(lv_obj_t* root, Reading& r, const char* name, const char* abbr,
                               int32_t x, Palette p) {
  r.bar.create(root, x, 46, wideBar(p));
  r.name = label(root, &dash_text_18, colour::kLabel, name, x, 74);
  r.abbr = label(root, &dash_text_18, colour::kDim, abbr, x, 92);
  r.value.create(root, &dash_digits_44, &dash_text_18, x, 124);
  r.range = label(root, &dash_text_18, colour::kDim, "", x, 156);
}

void TuningPage::setReading(Reading& r, const dash::ValueView& v, const char* unit,
                            const char* range) {
  setVisible(r.bar.obj(), v.visible);
  setVisible(r.name, v.visible);
  setVisible(r.abbr, v.visible);
  setVisible(r.value.row, v.visible);
  setVisible(r.range, v.visible);
  if (!v.visible) return;
  r.bar.set(v.fraction, v.has_value ? v.fraction : -1.0f, v.has_value);
  r.value.set(v, unit);
  setText(r.range, range);
}

void TuningPage::create(lv_obj_t* parent, DashUi&) {
  makeRoot(parent);
  tickRing(root);

  SegArcConfig ac;
  ac.radius = kAfrRadius;
  ac.width = kAfrWidth;
  ac.start_deg = kAfrStart;
  ac.sweep_deg = kAfrSweep;
  ac.segments = 26;
  ac.gap_deg = 1.2f;
  ac.palette = Palette::kAfr;
  afr_arc_.create(root, kCentre, kCentre, ac);
  afr_scale_ = painter(root, 0, 0, kScreenSize, kScreenSize, &drawAfrScale, nullptr);

  afr_caption_ = label(root, &dash_text_18, colour::kLabel, "AIR / FUEL", 0, -72);
  afr_.create(root, &dash_digits_64, &dash_text_18, 0, -28);
  afr_unit_ = label(root, &dash_text_18, colour::kAccent, "AFR", 0, 14);

  createReading(root, map_, "MANIFOLD PRESS", "MAP", -91, Palette::kHeat);
  createReading(root, tps_, "THROTTLE POS", "TPS", 91, Palette::kCool);
  empty_ = label(root, &dash_text_24, colour::kDim, "NO SENSORS FITTED", 0, 0);
}

void TuningPage::update(const dash::DashView& v) {
  setVisible(empty_, !(v.afr.visible || v.map.visible || v.tps.visible));
  setVisible(afr_arc_.obj(), v.afr.visible);
  setVisible(afr_scale_, v.afr.visible);
  setVisible(afr_caption_, v.afr.visible);
  setVisible(afr_.row, v.afr.visible);
  setVisible(afr_unit_, v.afr.visible);
  afr_arc_.set(v.afr.fraction, v.afr.fraction, v.afr.has_value);
  afr_.set(v.afr, "");

  const bool psi = std::strcmp(v.map_unit, "PSI") == 0;
  setReading(map_, v.map, v.map_unit, psi ? "0 - 15 PSI" : "0 - 105 KPA");
  setReading(tps_, v.tps, "%", "0 - 100 %");
}

}  // namespace detail
}  // namespace dash_ui
