// screen_home.cpp - Screen 1, Home: a gradient RPM dial with the needle, a red
// ring in the middle with MPH inside it, and fuel, oil temp, CHT and charging
// on the right. Design: docs/graphics/home-gauges.jpeg (state 1 only, James
// 2026-12-20). The dial is turned so the shift point (6500 RPM) is at 12
// o'clock.
#include <cmath>
#include <cstdio>

#include "screens.h"

namespace dash_ui {
namespace detail {
namespace {

constexpr float kFaceSweep = 270.0f;   // round the left and over the top to 1:30
constexpr int32_t kBezelR = 236;
constexpr int32_t kTickOuter = 222;
constexpr int32_t kMajorInner = 198;
constexpr int32_t kMinorInner = 209;
constexpr int32_t kBandOuter = 197;
constexpr int32_t kBandInner = 121;
constexpr int32_t kNumberR = 172;
constexpr int32_t kRingR = 68;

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

}  // namespace

// Paints the lit gradient fan into band_: pale at the low end through yellow
// and orange to red, brightest at the outer edge and fading to the middle.
// Pixels outside the fan are the dark track colour. Done at boot and when the
// tap swaps the face, never per frame.
void HomePage::paintBand() {
  if (band_ == nullptr) return;
  const float red = red_from_;
  const float c0 = kScreenSize / 2.0f;
  auto* px = reinterpret_cast<uint16_t*>(band_->data);
  const uint32_t stride = band_->header.stride / 2;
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
  band_ = lv_draw_buf_create(kScreenSize, kScreenSize, LV_COLOR_FORMAT_RGB565, 0);
  paintBand();
  dial_ = painter(root, 0, 0, kScreenSize, kScreenSize, &HomePage::drawDial, this);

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

void HomePage::drawDial(lv_layer_t* layer, const lv_area_t& area, void* ctx) {
  const HomePage& p = *static_cast<const HomePage*>(ctx);
  const int32_t icx = (area.x1 + area.x2 + 1) / 2;
  const int32_t icy = (area.y1 + area.y2 + 1) / 2;
  const float cx = static_cast<float>(icx);
  const float cy = static_cast<float>(icy);
  const float red = p.red_from_;
  const float start = p.start_deg_;
  const float end = start + kFaceSweep;

  // Bezel.
  drawArc(layer, icx, icy, kBezelR, 3, 0, 360, hex(0x2C3036));
  drawArc(layer, icx, icy, kBezelR - 7, 2, 0, 360, hex(0x15181B));

  // The gradient fan is a picture made once per face (see paintBand); the
  // part past the needle is covered with the dark track.
  const float needle_deg = start + kFaceSweep * (p.live_ ? p.fill_ : 0.0f);
  if (p.band_ != nullptr) {
    lv_draw_image_dsc_t id;
    lv_draw_image_dsc_init(&id);
    id.src = p.band_;
    lv_area_t ia = area;
    lv_draw_image(layer, &id, &ia);
  }
  const int32_t track_w = kBandOuter - kBandInner + 2;
  drawArc(layer, icx, icy, kBandOuter + 1, track_w, p.live_ ? needle_deg : start, end,
          hex(0x0B0D0F));
  drawArc(layer, icx, icy, kBandOuter, 2, start, end, hex(0x1D2125));
  drawArc(layer, icx, icy, kBandInner + 2, 2, start, end, hex(0x1D2125));

  // Dark disc and red ring in the middle.
  drawArc(layer, icx, icy, kRingR - 1, kRingR - 1, 0, 360, hex(0x050506));
  drawArc(layer, icx, icy, kRingR + 4, 9, 0, 360, hex(colour::kRed), 50);
  drawArc(layer, icx, icy, kRingR + 1, 3, 0, 360, hex(colour::kRed));

  // Ticks and numbers.
  const float max_value = p.max_rpm_ / 1000.0f;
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
      // Black once the gradient has passed the number, for contrast.
      const bool passed = p.live_ && t <= p.fill_ + 0.001f;
      const lv_color_t nc =
          passed ? hex(0x000000) : (in_red ? hex(colour::kRed) : hex(colour::kText));
      drawText(layer, txt, &dash_text_32, nc, static_cast<int32_t>(lp.x),
               static_cast<int32_t>(lp.y));
    }
  }

  // Needle with a soft glow; parked at zero without a reading.
  const float deg = needle_deg;
  const lv_point_precise_t n1 = polar(cx, cy, kBandInner + 6, deg);
  const lv_point_precise_t n2 = polar(cx, cy, kTickOuter - 4, deg);
  const lv_color_t nc = p.live_ ? hex(0xFF4A4A) : hex(colour::kStale);
  drawLine(layer, n1, n2, 16, nc, LV_OPA_20, true);
  drawLine(layer, n1, n2, 6, nc, LV_OPA_COVER, true);
}

void HomePage::update(const dash::DashView& v) {
  const float fill = v.rpm.has_value ? v.rpm.fraction : 0.0f;
  if (std::fabs(fill - fill_) > 0.0005f || v.rpm.has_value != live_ ||
      std::fabs(v.shift_fraction - red_from_) > 0.001f || v.gauge_max_rpm != max_rpm_) {
    const bool repaint = std::fabs(v.shift_fraction - red_from_) > 0.001f;
    fill_ = fill;
    live_ = v.rpm.has_value;
    red_from_ = v.shift_fraction;
    max_rpm_ = v.gauge_max_rpm;
    start_deg_ = 270.0f - kFaceSweep * red_from_;
    if (repaint) paintBand();
    lv_obj_invalidate(dial_);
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
  // Colour rule: captions grey and values white; amber or red only for a
  // problem. The battery caption names the charging state.
  setColour(row_caption_[3], hex(colour::kLabel));
  switch (v.charge) {
    case dash::Charge::kCharging:
      setText(row_caption_[3], "CHARGING");
      break;
    case dash::Charge::kNotCharging:
      setText(row_caption_[3], "NOT CHARGING");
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
