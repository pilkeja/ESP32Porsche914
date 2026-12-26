#include "widgets.h"

#include <cmath>

namespace dash_ui {
namespace {

float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

bool changed(float a, float b) { return std::fabs(a - b) > 0.0005f; }

}  // namespace

// --- SegArc ------------------------------------------------------------------

void SegArc::create(lv_obj_t* parent, int32_t cx, int32_t cy, const SegArcConfig& cfg) {
  cfg_ = cfg;
  const int32_t half = cfg.radius + 2;
  obj_ = painter(parent, cx - half, cy - half, half * 2, half * 2, &SegArc::draw, this);
}

void SegArc::set(float fill, float marker, bool live) {
  fill = clamp01(fill);
  if (!changed(fill, fill_) && !changed(marker, marker_) && live == live_) return;
  fill_ = fill;
  marker_ = marker;
  live_ = live;
  lv_obj_invalidate(obj_);
}

void SegArc::draw(lv_layer_t* layer, const lv_area_t& area, void* ctx) {
  const SegArc& a = *static_cast<const SegArc*>(ctx);
  const SegArcConfig& c = a.cfg_;
  const int32_t cx = (area.x1 + area.x2 + 1) / 2;
  const int32_t cy = (area.y1 + area.y2 + 1) / 2;
  const float step = c.sweep_deg / c.segments;
  const float gap = step > 0.0f ? c.gap_deg : -c.gap_deg;
  const size_t lit = a.live_ ? static_cast<size_t>(std::lround(a.fill_ * c.segments)) : 0;
  const float mid_radius = static_cast<float>(c.radius) - c.width / 2.0f;

  for (uint16_t i = 0; i < c.segments; ++i) {
    const float t = (i + 0.5f) / c.segments;
    float s = c.start_deg + step * i + gap / 2.0f;
    float e = c.start_deg + step * (i + 1) - gap / 2.0f;
    if (e < s) {
      const float tmp = s;
      s = e;
      e = tmp;
    }
    lv_color_t col;
    if (c.fill && i < lit) {
      col = paletteColour(c.palette, t, c.red_from);
    } else if (c.palette == Palette::kRpm && t >= c.red_from) {
      col = hex(colour::kRedDim);
    } else {
      col = hex(colour::kUnlit);
    }
    drawArc(layer, cx, cy, c.radius, c.width, s, e, col);
  }

  if (a.live_ && a.marker_ >= 0.0f) {
    const float deg = c.start_deg + c.sweep_deg * clamp01(a.marker_);
    const lv_point_precise_t p1 = polar(cx, cy, mid_radius - c.width * 0.9f, deg);
    const lv_point_precise_t p2 = polar(cx, cy, mid_radius + c.width * 0.9f, deg);
    drawLine(layer, p1, p2, 9, hex(colour::kAmber), LV_OPA_30, true);
    drawLine(layer, p1, p2, 4, hex(colour::kAmber), LV_OPA_COVER, true);
  }
}

// --- SegBar ------------------------------------------------------------------

void SegBar::create(lv_obj_t* parent, int32_t x, int32_t y, const SegBarConfig& cfg) {
  cfg_ = cfg;
  const int32_t pad = 6;  // room for the marker above and below
  const int32_t w = cfg.width;
  const int32_t h = cfg.height + pad * 2;
  obj_ = painter(parent, 0, 0, w, h, &SegBar::draw, this);
  lv_obj_align(obj_, LV_ALIGN_CENTER, x, y);
}

void SegBar::set(float fill, float marker, bool live) {
  fill = clamp01(fill);
  if (!changed(fill, fill_) && !changed(marker, marker_) && live == live_) return;
  fill_ = fill;
  marker_ = marker;
  live_ = live;
  lv_obj_invalidate(obj_);
}

void SegBar::draw(lv_layer_t* layer, const lv_area_t& area, void* ctx) {
  const SegBar& b = *static_cast<const SegBar*>(ctx);
  const SegBarConfig& c = b.cfg_;
  const int32_t top = area.y1 + 6;
  const float pitch = static_cast<float>(c.width + c.gap) / c.segments;
  const size_t lit =
      b.live_ ? (c.colours == BarColours::kKnock ? dash::knockSegmentsLit(b.fill_, c.segments)
                                                 : static_cast<size_t>(std::lround(b.fill_ * c.segments)))
              : 0;
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.radius = 2;
  for (uint16_t i = 0; i < c.segments; ++i) {
    lv_area_t s;
    s.x1 = area.x1 + static_cast<int32_t>(std::lround(i * pitch));
    s.x2 = area.x1 + static_cast<int32_t>(std::lround((i + 1) * pitch)) - c.gap - 1;
    s.y1 = top;
    s.y2 = top + c.height - 1;
    if (i < lit) {
      if (c.colours == BarColours::kKnock) {
        switch (dash::knockSegmentColour(i, c.segments)) {
          case dash::KnockBarColour::kGreen: d.bg_color = hex(0x7FD69A); break;
          case dash::KnockBarColour::kAmber: d.bg_color = hex(colour::kAmber); break;
          case dash::KnockBarColour::kRed: d.bg_color = hex(0xFF2A1A); break;
        }
      } else {
        d.bg_color = paletteColour(c.palette, (i + 0.5f) / c.segments);
      }
    } else {
      d.bg_color = hex(colour::kUnlit);
    }
    lv_draw_rect(layer, &d, &s);
  }
  if (b.live_ && b.marker_ >= 0.0f) {
    const float x = area.x1 + clamp01(b.marker_) * (c.width - 3) + 1.5f;
    lv_point_precise_t p1;
    lv_point_precise_t p2;
    p1.x = static_cast<lv_value_precise_t>(x);
    p1.y = static_cast<lv_value_precise_t>(area.y1 + 1);
    p2.x = p1.x;
    p2.y = static_cast<lv_value_precise_t>(area.y2 - 1);
    drawLine(layer, p1, p2, 3, hex(colour::kAmber));
  }
}

// --- Shield ------------------------------------------------------------------

void Shield::create(lv_obj_t* parent) {
  obj_ = painter(parent, 0, 0, 28, 32, &Shield::draw, this);
  setVisible(obj_, false);
}

void Shield::set(dash::SecurityIcon icon) {
  if (icon == icon_) return;
  icon_ = icon;
  setVisible(obj_, icon != dash::SecurityIcon::kHidden);
  lv_obj_invalidate(obj_);
}

void Shield::draw(lv_layer_t* layer, const lv_area_t& area, void* ctx) {
  using dash::SecurityIcon;
  const Shield& sh = *static_cast<const Shield*>(ctx);
  lv_color_t body;
  bool outline = false;
  switch (sh.icon_) {
    case SecurityIcon::kArmed: body = hex(colour::kGreen); break;
    case SecurityIcon::kImmobilized:
    case SecurityIcon::kBlockPending: body = hex(colour::kRed); break;
    case SecurityIcon::kAttention: body = hex(colour::kAmber); break;
    case SecurityIcon::kDisarmed:
      body = hex(colour::kLabel);
      outline = true;
      break;
    case SecurityIcon::kWaiting: body = hex(colour::kDim); break;
    case SecurityIcon::kHidden:
    default: return;
  }

  // Shield: raised centre on the top edge, straight shoulders and sides, curving
  // in to a point at the bottom. Filled as a fan of triangles round the middle.
  const int32_t x = area.x1;
  const int32_t y = area.y1;
  static constexpr float kShield[][2] = {
      {14.0f, 0.5f}, {20.0f, 2.8f}, {26.5f, 4.0f}, {26.5f, 14.0f}, {25.0f, 19.0f},
      {21.5f, 24.5f}, {14.0f, 31.5f}, {6.5f, 24.5f}, {3.0f, 19.0f}, {1.5f, 14.0f},
      {1.5f, 4.0f}, {8.0f, 2.8f},
  };
  constexpr size_t kN = sizeof(kShield) / sizeof(kShield[0]);
  auto shape = [&](float scale, lv_color_t c) {
    const float mx = 14.0f, my = 15.0f;
    auto at = [&](size_t i) {
      lv_point_precise_t p;
      p.x = static_cast<lv_value_precise_t>(x + mx + (kShield[i][0] - mx) * scale + 0.5f);
      p.y = static_cast<lv_value_precise_t>(y + my + (kShield[i][1] - my) * scale + 0.5f);
      return p;
    };
    for (size_t i = 0; i < kN; ++i) {
      lv_draw_triangle_dsc_t t;
      lv_draw_triangle_dsc_init(&t);
      t.color = c;
      t.p[0].x = static_cast<lv_value_precise_t>(x + mx);
      t.p[0].y = static_cast<lv_value_precise_t>(y + my);
      t.p[1] = at(i);
      t.p[2] = at((i + 1) % kN);
      lv_draw_triangle(layer, &t);
    }
  };
  shape(1.0f, body);
  if (outline) shape(0.74f, hex(colour::kTab));

  const lv_color_t mark = hex(0x000000);
  auto pt = [&](float px, float py) {
    lv_point_precise_t p;
    p.x = static_cast<lv_value_precise_t>(x + px);
    p.y = static_cast<lv_value_precise_t>(y + py);
    return p;
  };
  switch (sh.icon_) {
    case SecurityIcon::kArmed:  // tick
      drawLine(layer, pt(8, 14), pt(12.5f, 19), 3, mark, LV_OPA_COVER, true);
      drawLine(layer, pt(12.5f, 19), pt(20, 9), 3, mark, LV_OPA_COVER, true);
      break;
    case SecurityIcon::kImmobilized:
    case SecurityIcon::kBlockPending: {  // padlock
      drawArc(layer, x + 14, y + 12, 5, 2, 180.0f, 360.0f, mark);
      lv_draw_rect_dsc_t r;
      lv_draw_rect_dsc_init(&r);
      r.bg_color = mark;
      r.radius = 1;
      lv_area_t lock = {x + 8, y + 12, x + 19, y + 20};
      lv_draw_rect(layer, &r, &lock);
      if (sh.icon_ == SecurityIcon::kBlockPending) {
        drawLine(layer, pt(14, 14), pt(14, 16), 2, hex(colour::kRed));
        drawLine(layer, pt(14, 18), pt(14, 18.5f), 2, hex(colour::kRed));
      }
      break;
    }
    case SecurityIcon::kAttention:  // "!"
      drawLine(layer, pt(14, 7), pt(14, 16), 3, mark, LV_OPA_COVER, true);
      drawLine(layer, pt(14, 21), pt(14, 21.5f), 3, mark, LV_OPA_COVER, true);
      break;
    default:
      break;
  }
}

// --- Wi-Fi symbol ------------------------------------------------------------

void WifiSymbol::create(lv_obj_t* parent) {
  obj_ = painter(parent, 0, 0, 28, 24, &WifiSymbol::draw, this);
  setVisible(obj_, false);
}

void WifiSymbol::set(dash::WifiIcon icon) {
  if (icon == icon_) return;
  icon_ = icon;
  setVisible(obj_, icon != dash::WifiIcon::kHidden);
  lv_obj_invalidate(obj_);
}

void WifiSymbol::draw(lv_layer_t* layer, const lv_area_t& area, void* ctx) {
  const WifiSymbol& w = *static_cast<const WifiSymbol*>(ctx);
  const lv_color_t c = hex(w.icon_ == dash::WifiIcon::kWaiting     ? colour::kAmber
                           : w.icon_ == dash::WifiIcon::kConnected ? colour::kGreen
                                                                   : colour::kText);
  const int32_t cx = area.x1 + 14;
  const int32_t cy = area.y1 + 20;
  drawArc(layer, cx, cy, 3, 3, 0.0f, 360.0f, c);
  drawArc(layer, cx, cy, 11, 3, 222.0f, 318.0f, c);
  drawArc(layer, cx, cy, 18, 3, 222.0f, 318.0f, c);
}

// --- Cellular signal ---------------------------------------------------------

void CellBars::create(lv_obj_t* parent, int32_t x, int32_t y) {
  obj_ = painter(parent, 0, 0, 22, 16, &CellBars::draw, this);
  lv_obj_align(obj_, LV_ALIGN_CENTER, x, y);
  setVisible(obj_, false);
}

void CellBars::set(uint8_t bars) {
  if (bars == bars_) return;
  bars_ = bars;
  setVisible(obj_, bars != dash::kCellUnknown);
  lv_obj_invalidate(obj_);
}

void CellBars::draw(lv_layer_t* layer, const lv_area_t& area, void* ctx) {
  const CellBars& b = *static_cast<const CellBars*>(ctx);
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.radius = 1;
  for (int32_t i = 0; i < 4; ++i) {
    lv_area_t s;
    s.x1 = area.x1 + i * 6;
    s.x2 = s.x1 + 3;
    s.y1 = area.y1 + (3 - i) * 4;
    s.y2 = area.y2;
    d.bg_color = hex(i >= b.bars_ ? colour::kDim : b.bars_ == 1 ? colour::kAmber : colour::kText);
    lv_draw_rect(layer, &d, &s);
  }
}

// --- Tick ring ---------------------------------------------------------------

namespace {

void drawTickRing(lv_layer_t* layer, const lv_area_t& area, void*) {
  const float cx = (area.x1 + area.x2 + 1) / 2.0f;
  const float cy = (area.y1 + area.y2 + 1) / 2.0f;
  // Thin red circle just inside the edge.
  drawArc(layer, static_cast<int32_t>(cx), static_cast<int32_t>(cy), 222, 2, 0.0f, 359.9f,
          hex(colour::kRed), LV_OPA_70);
  // 12 red major ticks (every 30 degrees) with 2 grey minor ticks between.
  for (int i = 0; i < 36; ++i) {
    const float deg = i * 10.0f;
    if (i % 3 == 0) {
      drawLine(layer, polar(cx, cy, 204, deg), polar(cx, cy, 228, deg), 5, hex(colour::kRed));
    } else {
      drawLine(layer, polar(cx, cy, 208, deg), polar(cx, cy, 218, deg), 2,
               hex(colour::kTickMinor));
    }
  }
}

}  // namespace

lv_obj_t* tickRing(lv_obj_t* parent) {
  return painter(parent, 0, 0, kScreenSize, kScreenSize, &drawTickRing, nullptr);
}

}  // namespace dash_ui
