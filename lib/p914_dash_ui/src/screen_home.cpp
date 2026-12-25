// screen_home.cpp - Screen 1, Home: a gradient RPM dial with the needle, a red
// ring in the middle with MPH inside it, and fuel, oil temp, CHT and charging
// on the right. Design: docs/graphics/home-gauges.jpeg (state 1 only, James
// 2026-12-20). The dial is turned so the shift point (6500 RPM) is at 12
// o'clock.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>

#include "screens.h"

namespace dash_ui {
namespace detail {
namespace {

constexpr float kFaceSweep = 270.0f;   // round the left and over the top to 1:30
constexpr int32_t kTickOuter = 222;
constexpr int32_t kMajorInner = 198;
constexpr int32_t kMinorInner = 209;
constexpr int32_t kBandOuter = 197;
constexpr int32_t kBandInner = 121;
constexpr int32_t kNumberR = 172;
constexpr int32_t kRingR = 68;
// Needle: solid core and soft glow (half widths), and where it starts and ends.
constexpr float kNeedleHalf = 3.0f;
constexpr float kNeedleGlowHalf = 8.0f;
constexpr float kNeedleFrom = kBandInner + 6.0f;
constexpr float kNeedleTo = kTickOuter - 4.0f;
// Room round the slice the needle moved over, for its glow and round ends.
constexpr int32_t kSweepPad = 11;

#ifndef P914_DASH_RENDER
// Board build: the dial's three pictures come from LVGL's pool. Keep room for
// them and the screens.
static_assert(LV_MEM_SIZE >= 3 * kScreenSize * kScreenSize * 2 + 256 * 1024,
              "LV_MEM_SIZE is too small for the Home dial's pictures");
#endif

// Gradient along the face, as in the design: pale mint, light green, yellow,
// orange, red at `red_from`.
lv_color_t gradient(float t, float red_from) {
  struct Stop {
    float at;
    uint32_t rgb;
  };
  static constexpr Stop kStops[] = {
      {0.00f, 0x8FDBA9}, {0.72f, 0xAEE26C}, {0.80f, 0xFFD21F},
      {0.90f, 0xFF8C1A}, {0.97f, 0xFF2424}, {1.00f, 0xFF1010},
  };
  const float u = red_from > 0.0f ? t / red_from : t;
  const float x = u < 0.0f ? 0.0f : (u > 1.0f ? 1.0f : u);
  for (size_t i = 1; i < sizeof(kStops) / sizeof(kStops[0]); ++i) {
    if (x <= kStops[i].at) {
      const float k = (x - kStops[i - 1].at) / (kStops[i].at - kStops[i - 1].at);
      return mix(hex(kStops[i - 1].rgb), hex(kStops[i].rgb), k);
    }
  }
  return hex(kStops[sizeof(kStops) / sizeof(kStops[0]) - 1].rgb);
}

uint16_t blend565(uint16_t under, uint16_t over, float opacity) {
  const int32_t k = static_cast<int32_t>(opacity * 256.0f);
  const auto channel = [k](int32_t u, int32_t o) { return u + (((o - u) * k) >> 8); };
  const int32_t r = channel(under >> 11, over >> 11);
  const int32_t g = channel((under >> 5) & 0x3F, (over >> 5) & 0x3F);
  const int32_t b = channel(under & 0x1F, over & 0x1F);
  return static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

}  // namespace

// Paints the lit gradient fan into `face`: pale at the low end through yellow
// and orange to red, brightest at the outer edge and fading to the middle.
// Pixels outside the fan are the dark track colour.
void HomePage::paintGradient(lv_draw_buf_t* face) {
  const float red = red_from_;
  const float c0 = kScreenSize / 2.0f;
  auto* px = reinterpret_cast<uint16_t*>(face->data);
  const uint32_t stride = face->header.stride / 2;
  const lv_color_t bg = hex(0x0B0D0F);
  for (int32_t y = 0; y < kScreenSize; ++y) {
    for (int32_t x = 0; x < kScreenSize; ++x) {
      const float dx = x + 0.5f - c0;
      const float dy = y + 0.5f - c0;
      const float r = std::sqrt(dx * dx + dy * dy);
      lv_color_t out = bg;
      if (r > kBandInner - 1 && r < kBandOuter + 1) {
        float deg = std::atan2(dy, dx) * 57.29578f;
        if (deg < 0.0f) deg += 360.0f;
        float rel = deg - start_deg_;
        if (rel < 0.0f) rel += 360.0f;
        if (rel <= kFaceSweep) {
          const float edge = std::fmin(std::fmin(r - (kBandInner - 1), (kBandOuter + 1) - r), 1.0f);
          const float k = (r - kBandInner) / static_cast<float>(kBandOuter - kBandInner);
          const float strength = (0.40f + 0.60f * k * (2.0f - k)) * edge;
          out = mix(bg, gradient(rel / kFaceSweep, red), strength < 0.0f ? 0.0f : strength);
        }
      }
      px[y * stride + x] = lv_color_to_u16(out);
    }
  }
}

void HomePage::create(lv_obj_t* parent, DashUi&) {
  makeRoot(parent);
  for (lv_draw_buf_t** buf : {&lit_, &unlit_, &frame_}) {
    *buf = lv_draw_buf_create(kScreenSize, kScreenSize, LV_COLOR_FORMAT_RGB565, 0);
    LV_ASSERT_MALLOC(*buf);
  }
  canvas_ = lv_canvas_create(root);  // only a tool to draw into the faces, never shown
  lv_obj_set_hidden(canvas_, true);
  dial_ = painter(root, 0, 0, kScreenSize, kScreenSize, &HomePage::drawDial, this);
  lv_obj_add_event_cb(dial_, &HomePage::dialCovers, LV_EVENT_COVER_CHECK, nullptr);
  paintFaces();
  composeAll();

  // Inside the red ring.
  centre_num_ = label(root, &dash_digits_44, colour::kStale, "---", 0, -8);
  centre_unit_ = label(root, &dash_text_18, colour::kRed, "MPH", 0, 30);
  caption_ = label(root, &dash_text_18, colour::kDim, "RPM x1000", 0, 100);

  // Right-hand column in the gap of the dial: caption over value.
  constexpr int32_t kColX = 182;
  constexpr int32_t kRowY[kRows] = {-100, -48, 4, 56};
  static const char* const kCaps[kRows] = {"FUEL", "OIL TEMP", "CHT", "BATTERY"};
  for (int i = 0; i < kRows; ++i) {
    row_caption_[i] = label(root, &dash_text_18, colour::kLabel, kCaps[i], kColX, kRowY[i]);
    row_value_[i] = label(root, &dash_text_24, colour::kStale, "--", kColX, kRowY[i] + 22);
  }
}

// Everything on the dial that does not move, drawn on top of the gradient that
// paintGradient() left in `face`. The unlit face hides the gradient under the
// dark track.
void HomePage::paintFace(lv_draw_buf_t* face, bool lit) {
  lv_canvas_set_draw_buf(canvas_, face);
  lv_layer_t canvas_layer;
  lv_canvas_init_layer(canvas_, &canvas_layer);
  lv_layer_t* layer = &canvas_layer;
  constexpr int32_t icx = kScreenSize / 2;
  constexpr int32_t icy = kScreenSize / 2;
  constexpr float cx = kScreenSize / 2.0f;
  constexpr float cy = kScreenSize / 2.0f;
  const float red = red_from_;
  const float start = start_deg_;
  const float end = start + kFaceSweep;

  if (!lit) {
    drawArc(layer, icx, icy, kBandOuter + 1, kBandOuter - kBandInner + 2, start, end,
            hex(0x0B0D0F));
  }
  drawArc(layer, icx, icy, kBandOuter, 2, start, end, hex(0x1D2125));
  drawArc(layer, icx, icy, kBandInner + 2, 2, start, end, hex(0x1D2125));

  // Dark disc and red ring in the middle.
  drawArc(layer, icx, icy, kRingR - 1, kRingR - 1, 0, 360, hex(0x050506));
  drawArc(layer, icx, icy, kRingR + 4, 9, 0, 360, hex(colour::kRed), 50);
  drawArc(layer, icx, icy, kRingR + 1, 3, 0, 360, hex(colour::kRed));

  // Ticks and numbers.
  const float max_value = max_rpm_ / 1000.0f;
  const float major = 1.0f;
  const int minors = 5;
  const int count = static_cast<int>(std::floor(max_value / major * minors + 0.001f));
  for (int i = 0; i <= count; ++i) {
    const float value = static_cast<float>(i) * major / minors;
    const float t = value / max_value;
    const float deg = start + kFaceSweep * t;
    const bool is_major = i % minors == 0;
    const bool in_red = t >= red - 0.001f;
    const lv_color_t c = in_red ? hex(colour::kRed) : (is_major ? hex(colour::kText) : hex(0x70767E));
    drawLine(layer, polar(cx, cy, kTickOuter, deg),
             polar(cx, cy, is_major ? kMajorInner : kMinorInner, deg), is_major ? 5 : 2, c);
    if (is_major) {
      char txt[12];
      std::snprintf(txt, sizeof(txt), "%d", static_cast<int>(std::lround(value)));
      const lv_point_precise_t lp = polar(cx, cy, kNumberR, deg);
      // Black on the gradient, for contrast.
      const lv_color_t nc =
          lit ? hex(0x000000) : (in_red ? hex(colour::kRed) : hex(colour::kText));
      drawText(layer, txt, &dash_text_32, nc, static_cast<int32_t>(lp.x),
               static_cast<int32_t>(lp.y));
    }
  }

  lv_canvas_finish_layer(canvas_, &canvas_layer);
}

// The two finished faces. Slow (LVGL draws every part), so only at boot and
// when the scale or the shift point changes, never per frame.
void HomePage::paintFaces() {
  paintGradient(lit_);
  std::memcpy(unlit_->data, lit_->data, lit_->data_size);
  paintFace(lit_, true);
  paintFace(unlit_, false);
}

// Builds the picture on screen inside `box` (dial pixels): the lit face up to
// the needle, the unlit face past it, and the needle on top. One pass over the
// pixels, so a needle move costs a few milliseconds.
void HomePage::compose(const lv_area_t& box) {
  constexpr float kC = kScreenSize / 2.0f;
  constexpr float kRad = 3.14159265f / 180.0f;
  const float sweep = live_ ? kFaceSweep * fill_ : 0.0f;
  const float sx = std::cos(start_deg_ * kRad);
  const float sy = std::sin(start_deg_ * kRad);
  const float nx = std::cos((start_deg_ + sweep) * kRad);
  const float ny = std::sin((start_deg_ + sweep) * kRad);
  const bool any_lit = sweep > 0.01f;
  const bool over_half = sweep > 180.0f;
  const uint16_t needle = lv_color_to_u16(live_ ? hex(0xFF4A4A) : hex(colour::kStale));

  const uint32_t stride = frame_->header.stride / 2;
  const auto* lit = reinterpret_cast<const uint16_t*>(lit_->data);
  const auto* unlit = reinterpret_cast<const uint16_t*>(unlit_->data);
  auto* out = reinterpret_cast<uint16_t*>(frame_->data);
  for (int32_t y = box.y1; y <= box.y2; ++y) {
    const float py = static_cast<float>(y) + 0.5f - kC;
    float px = static_cast<float>(box.x1) + 0.5f - kC;
    const size_t row = static_cast<size_t>(y) * stride;
    for (int32_t x = box.x1; x <= box.x2; ++x, px += 1.0f) {
      // Cross products: which side of the 0 RPM line and of the needle this
      // pixel is on. `side` is also its distance from the needle's centre line.
      const float side = nx * py - ny * px;
      const bool after_start = sx * py - sy * px >= 0.0f;
      const bool before_needle = side < 0.0f;
      const bool on = any_lit && (over_half ? (after_start || before_needle)
                                            : (after_start && before_needle));
      uint16_t c = on ? lit[row + x] : unlit[row + x];

      float d = std::fabs(side);
      if (d < kNeedleGlowHalf + 0.5f) {
        const float along = nx * px + ny * py;
        const float past = std::fmax(kNeedleFrom - along, along - kNeedleTo);
        if (past > 0.0f) d = std::sqrt(d * d + past * past);  // round ends
        if (d < kNeedleGlowHalf + 0.5f) {
          c = blend565(c, needle, 0.2f * std::fmin(kNeedleGlowHalf + 0.5f - d, 1.0f));
          if (d < kNeedleHalf + 0.5f) {
            c = blend565(c, needle, std::fmin(kNeedleHalf + 0.5f - d, 1.0f));
          }
        }
      }
      out[row + x] = c;
    }
  }
}

void HomePage::composeAll() {
  compose({0, 0, kScreenSize - 1, kScreenSize - 1});
  lv_obj_invalidate(dial_);
}

void HomePage::drawDial(lv_layer_t* layer, const lv_area_t& area, void* ctx) {
  const HomePage& p = *static_cast<const HomePage*>(ctx);
  lv_draw_image_dsc_t id;
  lv_draw_image_dsc_init(&id);
  id.src = p.frame_;
  lv_area_t ia = area;
  lv_draw_image(layer, &id, &ia);
}

// The dial is a full-screen picture without holes: LVGL can skip everything
// behind it.
void HomePage::dialCovers(lv_event_t* e) { lv_event_set_cover_res(e, LV_COVER_RES_COVER); }

// Redraw only the part of the dial between two needle positions. The whole
// face is far too slow to follow the engine.
void HomePage::sweepNeedle(float from_fill, float to_fill) {
  constexpr float kStepDeg = 5.0f;  // fine enough for the arc's bulge to stay inside the pad
  constexpr float kC = kScreenSize / 2.0f;
  constexpr int32_t kMax = kScreenSize - 1;
  const float a = start_deg_ + kFaceSweep * std::fmin(from_fill, to_fill);
  const float b = start_deg_ + kFaceSweep * std::fmax(from_fill, to_fill);
  const int steps = static_cast<int>(std::ceil((b - a) / kStepDeg)) + 1;
  lv_area_t box = {kMax, kMax, 0, 0};
  for (int i = 0; i <= steps; ++i) {
    const float deg = a + (b - a) * static_cast<float>(i) / static_cast<float>(steps);
    for (const int32_t r : {kBandInner, kTickOuter}) {
      const lv_point_precise_t p = polar(kC, kC, static_cast<float>(r), deg);
      const int32_t x = static_cast<int32_t>(p.x);
      const int32_t y = static_cast<int32_t>(p.y);
      box.x1 = LV_MIN(box.x1, LV_MAX(x - kSweepPad, 0));
      box.y1 = LV_MIN(box.y1, LV_MAX(y - kSweepPad, 0));
      box.x2 = LV_MAX(box.x2, LV_MIN(x + kSweepPad, kMax));
      box.y2 = LV_MAX(box.y2, LV_MIN(y + kSweepPad, kMax));
    }
  }
  fill_ = to_fill;
  compose(box);
  lv_area_t dial;
  lv_obj_get_coords(dial_, &dial);
  lv_area_move(&box, dial.x1, dial.y1);
  lv_obj_invalidate_area(dial_, &box);
}

void HomePage::moveNeedle(float fill) {
  if (!live_ || std::fabs(fill - fill_) <= 0.0002f) return;
  sweepNeedle(fill_, fill);
}

void HomePage::update(const dash::DashView& v) {
  const float fill = v.rpm.has_value ? v.rpm.fraction : 0.0f;
  const bool face_changed = v.rpm.has_value != live_ ||
                            std::fabs(v.shift_fraction - red_from_) > 0.001f ||
                            v.gauge_max_rpm != max_rpm_;
  if (!face_changed) {
    moveNeedle(fill);
  } else {
    const bool repaint = std::fabs(v.shift_fraction - red_from_) > 0.001f ||
                         v.gauge_max_rpm != max_rpm_;
    fill_ = fill;
    live_ = v.rpm.has_value;
    red_from_ = v.shift_fraction;
    max_rpm_ = v.gauge_max_rpm;
    start_deg_ = 270.0f - kFaceSweep * red_from_;
    if (repaint) paintFaces();
    composeAll();
  }

  // Inside the ring: speed, dashes until Node C is fitted and has a fix.
  setText(centre_num_, v.speed.text);
  setColour(centre_num_, toneColour(v.speed.tone));
  setText(centre_unit_, v.speed_unit);
  const bool no_fix = v.gps_fitted && !v.gps_fix;
  setText(caption_, no_fix ? "NO GPS FIX" : "RPM x1000");

  const dash::ValueView* rows[kRows] = {&v.fuel_level, &v.oil_temp, &v.cht, &v.battery};
  const char* units[kRows] = {"%", v.temp_unit, v.temp_unit, "V"};
  char txt[24];
  for (int i = 0; i < kRows; ++i) {
    const bool show = rows[i]->visible;
    setVisible(row_caption_[i], show);
    setVisible(row_value_[i], show);
    if (!show) continue;
    std::snprintf(txt, sizeof(txt), "%s%s", rows[i]->text, rows[i]->has_value ? units[i] : "");
    setText(row_value_[i], txt);
    setColour(row_value_[i], toneColour(rows[i]->tone));
  }
  // Name the pair the CHT line shows.
  setText(row_caption_[2], v.cht_head == 2 ? "CHT 3-4" : "CHT 1-2");
  // Colour rule: captions grey and values white; amber or red only for a
  // problem. The battery caption names the charging state.
  setColour(row_caption_[3], hex(colour::kLabel));
  switch (v.charge) {
    case dash::Charge::kCharging:
      setText(row_caption_[3], "CHARGING");
      break;
    case dash::Charge::kNotCharging:
      setText(row_caption_[3], "NO CHARGE");  // the column fits no more
      setColour(row_caption_[3], hex(colour::kAmber));
      break;
    case dash::Charge::kEngineOff:
    case dash::Charge::kUnknown:
      setText(row_caption_[3], "BATTERY");
      break;
  }
}

}  // namespace detail
}  // namespace dash_ui
