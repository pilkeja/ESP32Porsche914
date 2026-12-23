// overlay.cpp - Parts drawn over every screen: title tab with the security
// shield, amber warning banner, page dots, and the critical-alert ring with
// its takeover. docs/node_b_ui.md "Alerts and takeovers" and "Security
// indicator".
#include <cstdio>

#include "screens.h"

namespace dash_ui {
namespace detail {
namespace {

void setBgColour(lv_obj_t* obj, lv_color_t c) {
  if (!lv_color_eq(lv_obj_get_style_bg_color(obj, LV_PART_MAIN), c)) {
    lv_obj_set_style_bg_color(obj, c, 0);
  }
}

}  // namespace

void Overlay::drawRing(lv_layer_t* layer, const lv_area_t& area, void* ctx) {
  const Overlay& o = *static_cast<const Overlay*>(ctx);
  if (!o.ring_on_) return;
  const int32_t cx = (area.x1 + area.x2 + 1) / 2;
  const int32_t cy = (area.y1 + area.y2 + 1) / 2;
  // Thick ring on the outer 48 px; dark in the flash's off phase.
  drawArc(layer, cx, cy, kCentre, kRingWidth, 0.0f, 360.0f,
          hex(o.ring_lit_ ? colour::kRed : colour::kRedDim));
}

void Overlay::create(lv_obj_t* parent) {
  ring_ = painter(parent, 0, 0, kScreenSize, kScreenSize, &Overlay::drawRing, this);
  setVisible(ring_, false);

  // Takeover while a critical alert is not acknowledged: name and live value
  // large in the middle.
  takeover_ = plain(parent);
  lv_obj_set_size(takeover_, kScreenSize - 2 * kRingWidth, kScreenSize - 2 * kRingWidth);
  lv_obj_center(takeover_);
  lv_obj_set_style_radius(takeover_, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(takeover_, hex(colour::kBg), 0);
  lv_obj_set_style_bg_opa(takeover_, LV_OPA_COVER, 0);
  take_title_ = label(takeover_, &dash_text_32, colour::kRed, "", 0, -52);
  lv_obj_set_width(take_title_, 300);
  lv_obj_set_style_text_align(take_title_, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(take_title_, LV_LABEL_LONG_MODE_WRAP);
  take_value_ = label(takeover_, &dash_digits_64, colour::kText, "", 0, 24);
  take_more_ = label(takeover_, &dash_text_18, colour::kAmber, "", 0, 78);
  label(takeover_, &dash_text_18, colour::kLabel, "TAP TO ACKNOWLEDGE", 0, 118);
  setVisible(takeover_, false);

  // After a tap: the ring stays, steady, with the alert on a pill at its foot.
  ring_text_ = label(parent, &dash_text_18, 0x000000, "", 0, 182);
  lv_obj_set_style_bg_color(ring_text_, hex(colour::kRed), 0);
  lv_obj_set_style_bg_opa(ring_text_, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(ring_text_, 12, 0);
  lv_obj_set_style_pad_hor(ring_text_, 14, 0);
  lv_obj_set_style_pad_ver(ring_text_, 5, 0);
  setVisible(ring_text_, false);

  // Warning banner (amber), also used for "waiting for engine node" (grey).
  banner_ = plain(parent);
  lv_obj_set_size(banner_, 300, 32);
  lv_obj_set_style_radius(banner_, 10, 0);
  lv_obj_set_style_bg_opa(banner_, LV_OPA_COVER, 0);
  banner_text_ = label(banner_, &dash_text_18, 0x000000, "");
  setVisible(banner_, false);

  // Title tab with the security shield, top centre, above the ring so the
  // shield stays visible during an alert.
  tab_ = plain(parent);
  lv_obj_set_size(tab_, LV_SIZE_CONTENT, 44);
  lv_obj_align(tab_, LV_ALIGN_TOP_MID, 0, 16);
  lv_obj_set_style_min_width(tab_, 190, 0);
  lv_obj_set_style_pad_hor(tab_, 20, 0);
  lv_obj_set_style_bg_color(tab_, hex(colour::kTab), 0);
  lv_obj_set_style_bg_opa(tab_, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color(tab_, hex(colour::kPanelBorder), 0);
  lv_obj_set_style_border_width(tab_, 2, 0);
  lv_obj_set_style_radius(tab_, 16, 0);
  lv_obj_set_flex_flow(tab_, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(tab_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(tab_, 10, 0);
  shield_.create(tab_);
  tab_title_ = lv_label_create(tab_);
  lv_obj_set_style_text_font(tab_title_, &dash_text_18, 0);
  lv_obj_set_style_text_color(tab_title_, hex(colour::kText), 0);
  lv_label_set_text(tab_title_, "");

  dots_ = plain(parent);
  lv_obj_set_size(dots_, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(dots_, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(dots_, 10, 0);
  lv_obj_align(dots_, LV_ALIGN_CENTER, 0, 210);
  for (auto& d : dot_) {
    d = plain(dots_);
    lv_obj_set_size(d, 8, 8);
    lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(d, hex(colour::kDim), 0);
  }
}

void Overlay::update(const dash::DashView& v, Screen screen, const char* title) {
  const bool home = screen == Screen::kHome;

  // Ring and takeover.
  const bool ring = v.alert.ring != dash::Ring::kNone;
  const bool flashing = v.alert.ring == dash::Ring::kFlashing;
  const bool lit = ring && v.alert.ring_lit;
  if (ring != ring_on_ || lit != ring_lit_) {
    ring_on_ = ring;
    ring_lit_ = lit;
    setVisible(ring_, ring);
    lv_obj_invalidate(ring_);
  }
  setVisible(takeover_, flashing);
  char txt[80];
  if (flashing) {
    setText(take_title_, v.ring_title);
    setText(take_value_, v.ring_value);
    if (v.alert.others > 0) {
      std::snprintf(txt, sizeof(txt), "+%u MORE", static_cast<unsigned>(v.alert.others));
    } else {
      txt[0] = '\0';
    }
    setText(take_more_, txt);
  }
  const bool steady = v.alert.ring == dash::Ring::kSteady;
  setVisible(ring_text_, steady);
  if (steady) {
    std::snprintf(txt, sizeof(txt), "%s  %s", v.ring_title, v.ring_value);
    setText(ring_text_, txt);
  }

  // Title tab (not on Home, where the shield stands alone over the dial).
  setText(tab_title_, title);
  setVisible(tab_title_, !home);
  // Setting a style redraws the object even if the value is the same, so the
  // per-screen look is applied only when the screen changes.
  if (screen != styled_for_) {
    styled_for_ = screen;
    lv_obj_set_style_bg_opa(tab_, home ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
    lv_obj_set_style_border_opa(tab_, home ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
    lv_obj_align(tab_, LV_ALIGN_TOP_MID, 0, home ? 124 : 16);
    lv_obj_align(banner_, LV_ALIGN_TOP_MID, 0, home ? 84 : 66);
    lv_obj_set_width(banner_, home ? 250 : 300);
    for (size_t i = 0; i < static_cast<size_t>(Screen::kLoopCount); ++i) {
      lv_obj_set_style_bg_color(
          dot_[i], hex(i == static_cast<size_t>(screen) ? colour::kText : colour::kDim), 0);
    }
  }
  shield_.set(v.security.icon);

  // Banner: newest warning, else "waiting for engine node".
  if (v.alert.has_warning) {
    const unsigned more = v.alert.has_critical ? 0u : v.alert.others;
    if (v.banner_value[0] != '\0' && more > 0) {
      std::snprintf(txt, sizeof(txt), "%s %s  +%u", v.banner, v.banner_value, more);
    } else if (v.banner_value[0] != '\0') {
      std::snprintf(txt, sizeof(txt), "%s  %s", v.banner, v.banner_value);
    } else if (more > 0) {
      std::snprintf(txt, sizeof(txt), "%s  +%u", v.banner, more);
    } else {
      std::snprintf(txt, sizeof(txt), "%s", v.banner);
    }
    setText(banner_text_, txt);
    setBgColour(banner_, hex(colour::kAmber));
    setColour(banner_text_, hex(0x000000));
    setVisible(banner_, !flashing);
  } else if (v.waiting_engine) {
    setText(banner_text_, "WAITING FOR ENGINE NODE");
    setBgColour(banner_, hex(colour::kTab));
    setColour(banner_text_, hex(colour::kLabel));
    setVisible(banner_, !flashing);
  } else {
    setVisible(banner_, false);
  }

  // Page dots: hidden off the loop and while the ring is up.
  const bool in_loop = screen < Screen::kLoopCount;
  setVisible(dots_, in_loop && !ring);
}

}  // namespace detail
}  // namespace dash_ui
