// screen_home.cpp - Screen 1, Home: a gradient dial with the needle, a red
// ring in the middle with the other reading inside it, fuel and battery on the
// right, and a TAP TO SWAP tab. Design: docs/graphics/home-gauges.jpeg.
// State 1 = RPM outside / MPH inside, state 2 (after a tap) = MPH outside /
// RPM inside.
#include <cmath>
#include <cstdio>

#include "screens.h"

namespace dash_ui {
namespace detail {
namespace {

constexpr float kFaceStart = 45.0f;    // 0 at the lower right (4:30)
constexpr float kFaceSweep = 270.0f;   // round the left and over the top to 1:30
constexpr int32_t kBezelR = 236;
constexpr int32_t kTickOuter = 222;
constexpr int32_t kMajorInner = 198;
constexpr int32_t kMinorInner = 209;
constexpr int32_t kBandOuter = 197;
constexpr int32_t kBandInner = 121;
constexpr int32_t kNumberR = 172;
constexpr int32_t kRingR = 68;
constexpr float kMphMax = 140.0f;
constexpr float kMphRedFrom = 0.74f;   // colour only: the gradient turns red near 100

// Gradient along the face, as in the design: pale mint, light green, yellow,
// orange, red at `red_from`.
lv_color_t gradient(float t, float red_from) {
  struct Stop {
    float at;
    uint32_t rgb;
  };
  static constexpr Stop kStops[] = {
      {0.00f, 0xB4DDC9}, {0.48f, 0xCDEBC2}, {0.62f, 0xFFD21F},
      {0.80f, 0xFF8C1A}, {0.94f, 0xFF2424}, {1.00f, 0xFF1010},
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
  const float red = rpm_outside_ ? red_from_ : kMphRedFrom;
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
        float rel = deg - kFaceStart;
        if (rel < 0.0f) rel += 360.0f;
        if (rel <= kFaceSweep) {
          const float edge = std::fmin(std::fmin(r - (kBandInner - 1), (kBandOuter + 1) - r), 1.0f);
          const float k = (r - kBandInner) / static_cast<float>(kBandOuter - kBandInner);
          const float strength = (0.30f + 0.70f * k * (2.0f - k)) * edge;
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

  // Fuel, right side.
  fuel_num_ = label(root, &dash_text_24, colour::kText, "--", 168, 10);
  SegBarConfig fb;
  fb.width = 70;
  fb.height = 7;
  fb.segments = 10;
  fb.gap = 2;
  fb.palette = Palette::kCool;
  fuel_bar_.create(root, 126, 36, fb);
  fuel_caption_ = label(root, &dash_text_18, colour::kLabel, "FUEL", 190, 36);

  // Battery.
  batt_icon_ = painter(root, kCentre + 88, kCentre + 58, 30, 34, &HomePage::drawBattery, this);
  batt_num_ = label(root, &dash_text_24, colour::kText, "--", 168, 72);
  batt_caption_ = label(root, &dash_text_18, colour::kLabel, "BATTERY", 172, 98);

  // TAP TO SWAP tab, bottom centre.
  painter(root, kCentre - 74, 436, 148, 30, &HomePage::drawTab, this);
  label(root, &dash_text_18, colour::kLabel, "TAP TO SWAP", 12, 211);
}

void HomePage::drawBattery(lv_layer_t* layer, const lv_area_t& area, void*) {
  const int32_t x = area.x1;
  const int32_t y = area.y1;
  const lv_color_t line = hex(colour::kLabel);
  // Body and nub.
  drawArc(layer, x + 15, y + 19, 9, 18, 0, 360,
          hex(0x14171A));
  drawLine(layer, {x + 6, y + 8}, {x + 24, y + 8}, 2, line);
  drawLine(layer, {x + 6, y + 31}, {x + 24, y + 31}, 2, line);
  drawLine(layer, {x + 6, y + 8}, {x + 6, y + 31}, 2, line);
  drawLine(layer, {x + 24, y + 8}, {x + 24, y + 31}, 2, line);
  drawLine(layer, {x + 11, y + 4}, {x + 19, y + 4}, 4, line);
  // Charging bolt.
  const lv_color_t g = hex(colour::kGreen);
  drawLine(layer, {x + 17, y + 11}, {x + 11, y + 21}, 3, g, LV_OPA_COVER, true);
  drawLine(layer, {x + 11, y + 21}, {x + 19, y + 21}, 3, g, LV_OPA_COVER, true);
  drawLine(layer, {x + 19, y + 21}, {x + 13, y + 30}, 3, g, LV_OPA_COVER, true);
}

void HomePage::drawTab(lv_layer_t* layer, const lv_area_t& area, void*) {
  const float cx = (area.x1 + area.x2 + 1) / 2;
  const float cy = (area.y1 + area.y2 + 1) / 2;
  lv_draw_rect_dsc_t r;
  lv_draw_rect_dsc_init(&r);
  r.radius = 13;
  r.bg_color = hex(colour::kTab);
  r.bg_opa = LV_OPA_COVER;
  r.border_color = hex(colour::kPanelBorder);
  r.border_width = 2;
  lv_area_t a = area;
  lv_draw_rect(layer, &r, &a);
  // Swap icon: two arcs with arrow heads, left of the text.
  const lv_color_t c = hex(colour::kLabel);
  const int32_t ix = static_cast<int32_t>(cx) - 54;
  const int32_t iy = static_cast<int32_t>(cy);
  drawArc(layer, ix, iy, 7, 2, 200, 340, c);
  drawArc(layer, ix, iy, 7, 2, 20, 160, c);
  drawLine(layer, {ix + 7, iy - 5}, {ix + 7, iy + 0}, 2, c);
  drawLine(layer, {ix + 7, iy + 0}, {ix + 2, iy - 1}, 2, c);
  drawLine(layer, {ix - 7, iy + 5}, {ix - 7, iy + 0}, 2, c);
  drawLine(layer, {ix - 7, iy + 0}, {ix - 2, iy + 1}, 2, c);
}

void HomePage::drawDial(lv_layer_t* layer, const lv_area_t& area, void* ctx) {
  const HomePage& p = *static_cast<const HomePage*>(ctx);
  const int32_t icx = (area.x1 + area.x2 + 1) / 2;
  const int32_t icy = (area.y1 + area.y2 + 1) / 2;
  const float cx = static_cast<float>(icx);
  const float cy = static_cast<float>(icy);
  const bool rpm = p.rpm_outside_;
  const float red = rpm ? p.red_from_ : kMphRedFrom;
  const float end = kFaceStart + kFaceSweep;

  // Bezel.
  drawArc(layer, icx, icy, kBezelR, 3, 0, 360, hex(0x2C3036));
  drawArc(layer, icx, icy, kBezelR - 7, 2, 0, 360, hex(0x15181B));

  // The gradient fan is a picture made once per face (see paintBand); the
  // part past the needle is covered with the dark track.
  const float needle_deg = kFaceStart + kFaceSweep * (p.live_ ? p.fill_ : 0.0f);
  if (p.band_ != nullptr) {
    lv_draw_image_dsc_t id;
    lv_draw_image_dsc_init(&id);
    id.src = p.band_;
    lv_area_t ia = area;
    lv_draw_image(layer, &id, &ia);
  }
  const int32_t track_w = kBandOuter - kBandInner + 2;
  drawArc(layer, icx, icy, kBandOuter + 1, track_w, p.live_ ? needle_deg : kFaceStart, end,
          hex(0x0B0D0F));
  drawArc(layer, icx, icy, kBandOuter, 2, kFaceStart, end, hex(0x1D2125));
  drawArc(layer, icx, icy, kBandInner + 2, 2, kFaceStart, end, hex(0x1D2125));

  // Dark disc and red ring in the middle.
  drawArc(layer, icx, icy, kRingR - 1, kRingR - 1, 0, 360, hex(0x050506));
  drawArc(layer, icx, icy, kRingR + 4, 9, 0, 360, hex(colour::kRed), 50);
  drawArc(layer, icx, icy, kRingR + 1, 3, 0, 360, hex(colour::kRed));

  // Ticks and numbers.
  const float max_value = rpm ? p.max_rpm_ / 1000.0f : kMphMax;
  const float major = rpm ? 1.0f : 20.0f;
  const int minors = 5;
  const int count = static_cast<int>(std::floor(max_value / major * minors + 0.001f));
  for (int i = 0; i <= count; ++i) {
    const float value = static_cast<float>(i) * major / minors;
    const float t = value / max_value;
    const float deg = kFaceStart + kFaceSweep * t;
    const bool is_major = i % minors == 0;
    const bool in_red = rpm && t >= red - 0.001f;
    const lv_color_t c = in_red ? hex(colour::kRed) : (is_major ? hex(colour::kText) : hex(0x70767E));
    drawLine(layer, polar(cx, cy, kTickOuter, deg),
             polar(cx, cy, is_major ? kMajorInner : kMinorInner, deg), is_major ? 5 : 2, c);
    if (is_major) {
      char txt[12];
      std::snprintf(txt, sizeof(txt), "%d", static_cast<int>(std::lround(value)));
      const lv_point_precise_t lp = polar(cx, cy, kNumberR, deg);
      drawText(layer, txt, &dash_text_32, in_red ? hex(colour::kRed) : hex(colour::kText),
               static_cast<int32_t>(lp.x), static_cast<int32_t>(lp.y));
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
  const bool rpm_out = v.home_big == dash::HomeBig::kRpm;
  const dash::ValueView& outer = rpm_out ? v.rpm : v.speed;
  const dash::ValueView& inner = rpm_out ? v.speed : v.rpm;

  const float fill = outer.has_value ? outer.fraction : 0.0f;
  if (rpm_out != rpm_outside_ || std::fabs(fill - fill_) > 0.0005f || outer.has_value != live_ ||
      std::fabs(v.shift_fraction - red_from_) > 0.001f || v.gauge_max_rpm != max_rpm_) {
    const bool repaint = rpm_out != rpm_outside_ || std::fabs(v.shift_fraction - red_from_) > 0.001f;
    rpm_outside_ = rpm_out;
    fill_ = fill;
    live_ = outer.has_value;
    red_from_ = v.shift_fraction;
    max_rpm_ = v.gauge_max_rpm;
    if (repaint) paintBand();
    lv_obj_invalidate(dial_);
  }

  // Inside the ring: the other reading. Dashes until it has a value.
  dash::ValueView shown = inner;
  shown.visible = true;
  setText(centre_num_, shown.text);
  setColour(centre_num_, toneColour(shown.tone));
  setText(centre_unit_, rpm_out ? v.speed_unit : "RPM");

  const bool no_fix = rpm_out && v.gps_fitted && !v.gps_fix;
  setText(caption_, no_fix ? "NO GPS FIX" : (rpm_out ? "RPM x1000" : v.speed_unit));

  setVisible(fuel_num_, v.fuel_level.visible);
  setVisible(fuel_caption_, v.fuel_level.visible);
  setVisible(fuel_bar_.obj(), v.fuel_level.visible);
  char txt[16];
  std::snprintf(txt, sizeof(txt), "%s%%", v.fuel_level.text);
  setText(fuel_num_, txt);
  setColour(fuel_num_, toneColour(v.fuel_level.tone));
  fuel_bar_.set(v.fuel_level.fraction, -1.0f, v.fuel_level.has_value);

  setVisible(batt_icon_, v.battery.visible);
  setVisible(batt_num_, v.battery.visible);
  setVisible(batt_caption_, v.battery.visible);
  std::snprintf(txt, sizeof(txt), "%sV", v.battery.text);
  setText(batt_num_, txt);
  setColour(batt_num_, toneColour(v.battery.tone));
  switch (v.charge) {
    case dash::Charge::kCharging:
      setText(batt_caption_, "CHARGING");
      setColour(batt_caption_, hex(colour::kGreen));
      break;
    case dash::Charge::kNotCharging:
      setText(batt_caption_, "NOT CHARGING");
      setColour(batt_caption_, hex(colour::kAmber));
      break;
    case dash::Charge::kEngineOff:
      setText(batt_caption_, "BATTERY");
      setColour(batt_caption_, hex(colour::kLabel));
      break;
    case dash::Charge::kUnknown:
      setText(batt_caption_, "BATTERY");
      setColour(batt_caption_, hex(colour::kStale));
      break;
  }
}

}  // namespace detail
}  // namespace dash_ui
