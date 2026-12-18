// screen_home.cpp - Screen 1, Home: RPM arc with shift zone, big RPM (or
// MPH after a tap), the other one under it, fuel level and battery.
// docs/node_b_ui.md "Layout of the busy screens"; design home-gauges.jpeg.
#include <cmath>
#include <cstdio>

#include "screens.h"

namespace dash_ui {
namespace detail {
namespace {

constexpr float kArcStart = 135.0f;  // 0 RPM, bottom left
constexpr float kArcSweep = 270.0f;  // to max RPM, bottom right
constexpr int32_t kArcRadius = 190;
constexpr int32_t kArcWidth = 20;

}  // namespace

void HomePage::create(lv_obj_t* parent, DashUi&) {
  makeRoot(parent);

  SegArcConfig ac;
  ac.radius = kArcRadius;
  ac.width = kArcWidth;
  ac.start_deg = kArcStart;
  ac.sweep_deg = kArcSweep;
  ac.segments = 56;
  ac.gap_deg = 1.3f;
  ac.palette = Palette::kRpm;
  ac.red_from = shift_;
  arc_.create(root, kCentre, kCentre, ac);
  dial_ = painter(root, 0, 0, kScreenSize, kScreenSize, &HomePage::drawDial, this);

  big_.create(root, &dash_digits_110, &dash_text_24, 0, -14);
  big_unit_ = label(root, &dash_text_24, colour::kRed, "RPM", 0, 46);
  small_.create(root, &dash_digits_44, &dash_text_18, 0, 84);
  no_fix_ = label(root, &dash_text_18, colour::kStale, "NO GPS FIX", 0, 84);
  setVisible(no_fix_, false);

  fuel_.create(root, &dash_digits_44, &dash_text_18, -62, 124);
  SegBarConfig fb;
  fb.width = 84;
  fb.height = 8;
  fb.segments = 10;
  fb.gap = 2;
  fb.palette = Palette::kCool;
  fuel_bar_.create(root, -62, 150, fb);
  fuel_caption_ = label(root, &dash_text_18, colour::kLabel, "FUEL", -62, 168);

  batt_.create(root, &dash_digits_44, &dash_text_18, 62, 124);
  batt_caption_ = label(root, &dash_text_18, colour::kLabel, "BATTERY", 62, 158);
}

void HomePage::drawDial(lv_layer_t* layer, const lv_area_t& area, void* ctx) {
  const HomePage& p = *static_cast<const HomePage*>(ctx);
  const float cx = (area.x1 + area.x2 + 1) / 2.0f;
  const float cy = (area.y1 + area.y2 + 1) / 2.0f;
  const float max_k = p.max_rpm_ / 1000.0f;

  // Ticks outside the arc: every 250 RPM, a long one each 1000, red in the
  // shift zone.
  const int quarters = static_cast<int>(std::lround(max_k * 4.0f));
  for (int q = 0; q <= quarters; ++q) {
    const float t = q / (max_k * 4.0f);
    const float deg = kArcStart + kArcSweep * t;
    const bool major = q % 4 == 0;
    const bool red = t >= p.shift_ - 0.001f;
    const lv_color_t c = red ? hex(colour::kRed) : (major ? hex(colour::kText) : hex(colour::kTickMinor));
    drawLine(layer, polar(cx, cy, kArcRadius + 5, deg),
             polar(cx, cy, kArcRadius + (major ? 22 : 13), deg), major ? 4 : 2, c);
    // Numbers 1 to 7 inside the arc; the ends are left bare so the fuel and
    // battery tiles have room.
    if (major && q != 0 && q != quarters) {
      char txt[12];
      std::snprintf(txt, sizeof(txt), "%d", q / 4);
      const lv_point_precise_t lp = polar(cx, cy, kArcRadius - kArcWidth - 22, deg);
      drawText(layer, txt, &dash_text_24, red ? hex(colour::kRed) : hex(colour::kText),
               static_cast<int32_t>(lp.x), static_cast<int32_t>(lp.y));
    }
  }

  // Needle: parked at zero when RPM has no reading.
  const float deg = kArcStart + kArcSweep * (p.needle_live_ ? p.needle_ : 0.0f);
  const lv_point_precise_t n1 = polar(cx, cy, 136, deg);
  const lv_point_precise_t n2 = polar(cx, cy, kArcRadius + 2, deg);
  const lv_color_t nc = p.needle_live_ ? hex(0xFF3B30) : hex(colour::kStale);
  drawLine(layer, n1, n2, 14, nc, LV_OPA_20, true);
  drawLine(layer, n1, n2, 5, nc, LV_OPA_COVER, true);
}

void HomePage::update(const dash::DashView& v) {
  if (std::fabs(v.shift_fraction - shift_) > 0.001f || v.gauge_max_rpm != max_rpm_) {
    shift_ = v.shift_fraction;
    max_rpm_ = v.gauge_max_rpm;
    lv_obj_invalidate(dial_);
  }
  arc_.set(v.rpm.fraction, -1.0f, v.rpm.has_value);
  const float needle = v.rpm.has_value ? v.rpm.fraction : 0.0f;
  if (std::fabs(needle - needle_) > 0.0005f || v.rpm.has_value != needle_live_) {
    needle_ = needle;
    needle_live_ = v.rpm.has_value;
    lv_obj_invalidate(dial_);
  }

  // Speed: dashes until Node C is fitted; "NO GPS FIX" until it has a fix.
  dash::ValueView speed = v.speed;
  speed.visible = true;
  const bool rpm_big = v.home_big == dash::HomeBig::kRpm;
  const dash::ValueView& big = rpm_big ? v.rpm : speed;
  const dash::ValueView& small = rpm_big ? speed : v.rpm;
  big_.set(big, "");
  setText(big_unit_, rpm_big ? "RPM" : v.speed_unit);

  const bool show_no_fix = rpm_big && v.gps_fitted && !v.gps_fix;
  setVisible(no_fix_, show_no_fix);
  setVisible(small_.row, !show_no_fix);
  small_.set(small, rpm_big ? v.speed_unit : "RPM");

  setVisible(fuel_.row, v.fuel_level.visible);
  setVisible(fuel_caption_, v.fuel_level.visible);
  setVisible(fuel_bar_.obj(), v.fuel_level.visible);
  fuel_.set(v.fuel_level, "%");
  fuel_bar_.set(v.fuel_level.fraction, -1.0f, v.fuel_level.has_value);

  setVisible(batt_.row, v.battery.visible);
  setVisible(batt_caption_, v.battery.visible);
  batt_.set(v.battery, "V");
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
