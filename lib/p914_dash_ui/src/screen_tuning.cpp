// screen_tuning.cpp - Screen 3, Engine tuning: big AFR with its lean/rich
// arc, MAP and TPS bars, the two knock bars and RPM.
// docs/node_b_ui.md "Screens and navigation" and "Knock display"; design
// engine-tuning.jpeg.
#include <cstdio>

#include "screens.h"

namespace dash_ui {
namespace detail {
namespace {

constexpr float kAfrMin = 10.0f;
constexpr float kAfrMax = 18.0f;
constexpr float kStoich = 14.7f;
constexpr float kAfrStart = 205.0f;
constexpr float kAfrSweep = 130.0f;
constexpr int32_t kAfrRadius = 168;

void drawAfrScale(lv_layer_t* layer, const lv_area_t& area, void*) {
  const float cx = (area.x1 + area.x2 + 1) / 2.0f;
  const float cy = (area.y1 + area.y2 + 1) / 2.0f;
  const float stoich = (kStoich - kAfrMin) / (kAfrMax - kAfrMin);
  const float sdeg = kAfrStart + kAfrSweep * stoich;
  drawLine(layer, polar(cx, cy, kAfrRadius - 22, sdeg), polar(cx, cy, kAfrRadius + 4, sdeg), 3,
           hex(colour::kText));
  const lv_point_precise_t sp = polar(cx, cy, kAfrRadius - 36, sdeg);
  drawText(layer, "14.7", &dash_text_18, hex(colour::kText), static_cast<int32_t>(sp.x),
           static_cast<int32_t>(sp.y));
  const lv_point_precise_t lo = polar(cx, cy, kAfrRadius - 40, kAfrStart + 4);
  drawText(layer, "RICH", &dash_text_18, hex(colour::kDim), static_cast<int32_t>(lo.x) + 6,
           static_cast<int32_t>(lo.y));
  const lv_point_precise_t hi = polar(cx, cy, kAfrRadius - 40, kAfrStart + kAfrSweep - 4);
  drawText(layer, "LEAN", &dash_text_18, hex(colour::kDim), static_cast<int32_t>(hi.x) - 6,
           static_cast<int32_t>(hi.y));
  const lv_point_precise_t a = polar(cx, cy, kAfrRadius + 2, kAfrStart - 8);
  drawText(layer, "10", &dash_text_18, hex(colour::kLabel), static_cast<int32_t>(a.x),
           static_cast<int32_t>(a.y));
  const lv_point_precise_t b = polar(cx, cy, kAfrRadius + 2, kAfrStart + kAfrSweep + 8);
  drawText(layer, "18", &dash_text_18, hex(colour::kLabel), static_cast<int32_t>(b.x),
           static_cast<int32_t>(b.y));
}

}  // namespace

void TuningPage::create(lv_obj_t* parent, DashUi&) {
  makeRoot(parent);
  tickRing(root);

  SegArcConfig ac;
  ac.radius = kAfrRadius;
  ac.width = 16;
  ac.start_deg = kAfrStart;
  ac.sweep_deg = kAfrSweep;
  ac.segments = 26;
  ac.gap_deg = 1.2f;
  ac.palette = Palette::kAfr;
  afr_arc_.create(root, kCentre, kCentre, ac);
  painter(root, 0, 0, kScreenSize, kScreenSize, &drawAfrScale, nullptr);

  afr_caption_ = label(root, &dash_text_18, colour::kAccent, "AIR / FUEL", 0, -106);
  afr_.create(root, &dash_digits_64, &dash_text_18, 0, -64);

  SegBarConfig bar;
  bar.width = 130;
  bar.height = 12;
  bar.segments = 16;
  bar.gap = 2;
  bar.palette = Palette::kHeat;
  map_.create(root, 150, 96, "MAP", &dash_digits_44, &dash_text_18, -2, &bar, 34);
  lv_obj_align(map_.box, LV_ALIGN_CENTER, -78, 8);
  SegBarConfig tbar = bar;
  tbar.palette = Palette::kCool;
  tps_.create(root, 150, 96, "THROTTLE", &dash_digits_44, &dash_text_18, -2, &tbar, 34);
  lv_obj_align(tps_.box, LV_ALIGN_CENTER, 78, 8);

  // Knock: one bar per bank, 0 to 2x the threshold, threshold in the middle.
  static const char* const kCaption[dash::kKnockBanks] = {"KNOCK 1-2", "KNOCK 3-4"};
  for (size_t b = 0; b < dash::kKnockBanks; ++b) {
    const int32_t x = b == 0 ? -78 : 78;
    knock_box_[b] = plain(root);
    lv_obj_set_size(knock_box_[b], 150, 50);
    lv_obj_align(knock_box_[b], LV_ALIGN_CENTER, x, 88);
    knock_caption_[b] = label(knock_box_[b], &dash_text_18, colour::kLabel, kCaption[b], -22, -12);
    knock_val_[b] = label(knock_box_[b], &dash_text_18, colour::kStale, "---", 52, -12);
    SegBarConfig kb;
    kb.width = 130;
    kb.height = 10;
    kb.segments = 16;
    kb.gap = 2;
    kb.colours = BarColours::kKnock;
    knock_bar_[b].create(knock_box_[b], 0, 12, kb);
  }

  rpm_.create(root, &dash_digits_44, &dash_text_18, 0, 146);
}

bool TuningPage::hasContent(const dash::DashView& v) const {
  return v.afr.visible || v.map.visible || v.tps.visible || v.knock[0].visible ||
         v.knock[1].visible || v.rpm.visible;
}

void TuningPage::update(const dash::DashView& v) {
  setVisible(afr_arc_.obj(), v.afr.visible);
  setVisible(afr_caption_, v.afr.visible);
  setVisible(afr_.row, v.afr.visible);
  afr_arc_.set(v.afr.fraction, v.afr.fraction, v.afr.has_value);
  afr_.set(v.afr, "AFR");

  map_.set(v.map, v.map_unit);
  tps_.set(v.tps, "%");

  for (size_t b = 0; b < dash::kKnockBanks; ++b) {
    const dash::KnockBar& k = v.knock[b];
    setVisible(knock_box_[b], k.visible);
    if (!k.visible) continue;
    knock_bar_[b].set(k.fill, k.peak, !k.dashes);
    setText(knock_val_[b], v.knock_text[b]);
    lv_color_t c = hex(colour::kStale);
    if (!k.dashes) {
      switch (k.colour) {
        case dash::KnockBarColour::kGreen: c = hex(colour::kText); break;
        case dash::KnockBarColour::kAmber: c = hex(colour::kAmber); break;
        case dash::KnockBarColour::kRed: c = hex(colour::kRed); break;
      }
    }
    setColour(knock_val_[b], c);
  }

  setVisible(rpm_.row, v.rpm.visible);
  rpm_.set(v.rpm, "RPM");
}

}  // namespace detail
}  // namespace dash_ui
