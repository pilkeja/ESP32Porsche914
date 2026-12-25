#include "theme.h"

#include <cmath>
#include <cstring>

namespace dash_ui {

lv_color_t toneColour(dash::Tone t) {
  switch (t) {
    case dash::Tone::kNormal: return hex(colour::kText);
    case dash::Tone::kWarning: return hex(colour::kAmber);
    case dash::Tone::kCritical: return hex(colour::kRed);
    case dash::Tone::kFault: return hex(colour::kAmber);
    case dash::Tone::kStale: return hex(colour::kStale);
  }
  return hex(colour::kText);
}

lv_color_t mix(lv_color_t a, lv_color_t b, float t) {
  if (t <= 0.0f) return a;
  if (t >= 1.0f) return b;
  // lv_color_mix(c1, c2, ratio) gives c1 at ratio 255.
  return lv_color_mix(b, a, static_cast<uint8_t>(t * 255.0f + 0.5f));
}

namespace {

struct Stop {
  float at;
  uint32_t rgb;
};

lv_color_t ramp(const Stop* stops, size_t n, float t) {
  if (t <= stops[0].at) return hex(stops[0].rgb);
  for (size_t i = 1; i < n; ++i) {
    if (t <= stops[i].at) {
      const float span = stops[i].at - stops[i - 1].at;
      const float k = span > 0.0f ? (t - stops[i - 1].at) / span : 1.0f;
      return mix(hex(stops[i - 1].rgb), hex(stops[i].rgb), k);
    }
  }
  return hex(stops[n - 1].rgb);
}

}  // namespace

lv_color_t paletteColour(Palette p, float t, float red_from) {
  switch (p) {
    case Palette::kHeat: {
      static const Stop s[] = {{0.0f, 0x7FD69A}, {0.45f, 0xC9DE6A}, {0.7f, 0xF5C518},
                               {0.85f, 0xFF7A1A}, {1.0f, 0xFF2A1A}};
      return ramp(s, sizeof(s) / sizeof(s[0]), t);
    }
    case Palette::kCool: {
      static const Stop s[] = {{0.0f, 0x5FBF83}, {1.0f, 0x9BE3B2}};
      return ramp(s, sizeof(s) / sizeof(s[0]), t);
    }
    case Palette::kRpm: {
      if (t >= red_from) return hex(0xFF2A1A);
      const Stop s[] = {{0.0f, 0x7FD69A},
                        {red_from * 0.55f, 0xB5DC78},
                        {red_from * 0.77f, 0xF5C518},
                        {red_from, 0xFF7A1A}};
      return ramp(s, sizeof(s) / sizeof(s[0]), t);
    }
    case Palette::kAfr: {
      static const Stop s[] = {{0.0f, 0x7FD69A}, {0.45f, 0xC9DE6A}, {0.59f, 0xF5C518},
                               {0.8f, 0xFF7A1A}, {1.0f, 0xFF2A1A}};
      return ramp(s, sizeof(s) / sizeof(s[0]), t);
    }
  }
  return hex(colour::kText);
}

lv_obj_t* plain(lv_obj_t* parent) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_clickable(o, false);
  lv_obj_set_scrollable(o, false);
  return o;
}

lv_obj_t* label(lv_obj_t* parent, const lv_font_t* font, uint32_t c, const char* text,
                int32_t x, int32_t y) {
  lv_obj_t* l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, hex(c), 0);
  lv_label_set_text(l, text);
  lv_obj_align(l, LV_ALIGN_CENTER, x, y);
  return l;
}

void setText(lv_obj_t* lbl, const char* text) {
  const char* now = lv_label_get_text(lbl);
  if (now == nullptr || std::strcmp(now, text) != 0) lv_label_set_text(lbl, text);
}

void setColour(lv_obj_t* obj, lv_color_t c) {
  if (!lv_color_eq(lv_obj_get_style_text_color(obj, LV_PART_MAIN), c)) {
    lv_obj_set_style_text_color(obj, c, 0);
  }
}

void setBorderColour(lv_obj_t* obj, lv_color_t c) {
  if (!lv_color_eq(lv_obj_get_style_border_color(obj, LV_PART_MAIN), c)) {
    lv_obj_set_style_border_color(obj, c, 0);
  }
}

void setVisible(lv_obj_t* obj, bool visible) {
  if (visible == lv_obj_is_hidden(obj)) lv_obj_set_hidden(obj, !visible);
}

lv_obj_t* panel(lv_obj_t* parent, int32_t w, int32_t h, int32_t x, int32_t y) {
  lv_obj_t* p = plain(parent);
  lv_obj_set_size(p, w, h);
  lv_obj_align(p, LV_ALIGN_CENTER, x, y);
  lv_obj_set_style_bg_color(p, hex(colour::kPanel), 0);
  lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color(p, hex(colour::kPanelBorder), 0);
  lv_obj_set_style_border_width(p, 2, 0);
  lv_obj_set_style_radius(p, 10, 0);
  return p;
}

lv_point_precise_t polar(float cx, float cy, float r, float deg) {
  const float rad = deg * 3.14159265f / 180.0f;
  lv_point_precise_t p;
  p.x = static_cast<lv_value_precise_t>(cx + r * std::cos(rad));
  p.y = static_cast<lv_value_precise_t>(cy + r * std::sin(rad));
  return p;
}

void drawLine(lv_layer_t* layer, lv_point_precise_t a, lv_point_precise_t b, int32_t width,
              lv_color_t c, lv_opa_t opa, bool round) {
  lv_draw_line_dsc_t d;
  lv_draw_line_dsc_init(&d);
  d.p1 = a;
  d.p2 = b;
  d.width = width;
  d.color = c;
  d.opa = opa;
  d.round_start = round ? 1 : 0;
  d.round_end = round ? 1 : 0;
  lv_draw_line(layer, &d);
}

void drawArc(lv_layer_t* layer, int32_t cx, int32_t cy, int32_t radius, int32_t width,
             float start_deg, float end_deg, lv_color_t c, lv_opa_t opa) {
  lv_draw_arc_dsc_t d;
  lv_draw_arc_dsc_init(&d);
  d.center.x = cx;
  d.center.y = cy;
  d.radius = static_cast<uint16_t>(radius);
  d.width = width;
  // LVGL wants angles in 0..360; keep the start there and the end after it.
  // A full circle is drawn as 0..360.
  float s = std::fmod(start_deg, 360.0f);
  if (s < 0.0f) s += 360.0f;
  float e = s + (end_deg - start_deg);
  if (end_deg - start_deg >= 359.9f) {
    s = 0.0f;
    e = 360.0f;
  } else if (e >= 360.0f) {
    e -= 360.0f;
  }
  d.start_angle = static_cast<lv_value_precise_t>(s);
  d.end_angle = static_cast<lv_value_precise_t>(e);
  d.color = c;
  d.opa = opa;
  lv_draw_arc(layer, &d);
}

void drawText(lv_layer_t* layer, const char* text, const lv_font_t* font, lv_color_t c,
              int32_t cx, int32_t cy) {
  lv_draw_label_dsc_t d;
  lv_draw_label_dsc_init(&d);
  d.text = text;
  d.text_local = 1;  // drawn later: LVGL keeps its own copy, the caller's buffer may change
  d.font = font;
  d.color = c;
  d.align = LV_TEXT_ALIGN_CENTER;
  lv_point_t size;
  lv_text_get_size(&size, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  lv_area_t a;
  a.x1 = cx - size.x / 2 - 1;
  a.x2 = cx + size.x / 2 + 1;
  a.y1 = cy - size.y / 2;
  a.y2 = cy + size.y / 2;
  lv_draw_label(layer, &d, &a);
}

namespace {

struct PainterCtx {
  DrawFn fn;
  void* ctx;
};

// One per painter object, allocated at boot by painter() (screens are
// created once and never deleted).
void painterEvent(lv_event_t* e) {
  lv_obj_t* obj = static_cast<lv_obj_t*>(lv_event_get_target(e));
  auto* pc = static_cast<PainterCtx*>(lv_event_get_user_data(e));
  lv_area_t area;
  lv_obj_get_coords(obj, &area);
  pc->fn(lv_event_get_layer(e), area, pc->ctx);
}

}  // namespace

lv_obj_t* painter(lv_obj_t* parent, int32_t x, int32_t y, int32_t w, int32_t h, DrawFn draw,
                  void* ctx) {
  lv_obj_t* o = plain(parent);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  auto* pc = static_cast<PainterCtx*>(lv_malloc(sizeof(PainterCtx)));
  LV_ASSERT_MALLOC(pc);
  pc->fn = draw;
  pc->ctx = ctx;
  lv_obj_add_event_cb(o, painterEvent, LV_EVENT_DRAW_MAIN, pc);
  return o;
}

}  // namespace dash_ui
