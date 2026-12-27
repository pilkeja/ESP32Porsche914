// theme.h - Node B dash look: colours, fonts and small drawing helpers.
//
// The style follows James's design images (now in git history): dark round face,
// red tick ring, a title tab at the top, big white digits, and segmented bars
// that run green to amber to red. See docs/node_b_ui.md "Design references".
#pragma once

#include <lvgl.h>
#include <stdint.h>

#include <p914_dash.h>

#include "dash_ui.h"

LV_FONT_DECLARE(dash_digits_110)
LV_FONT_DECLARE(dash_digits_64)
LV_FONT_DECLARE(dash_digits_44)
LV_FONT_DECLARE(dash_text_32)
LV_FONT_DECLARE(dash_text_24)
LV_FONT_DECLARE(dash_text_18)

namespace dash_ui {

constexpr int32_t kCentre = kScreenSize / 2;
constexpr int32_t kRingWidth = 48;    // outer band kept for the critical-alert ring
constexpr int32_t kRingSteadyWidth = 10;  // acknowledged: thin, so it covers no values

namespace colour {
constexpr uint32_t kBg = 0x000000;
constexpr uint32_t kPanel = 0x111316;
constexpr uint32_t kPanelBorder = 0x2A2E34;
constexpr uint32_t kTab = 0x1B1E22;
constexpr uint32_t kText = 0xF2F2F2;
constexpr uint32_t kLabel = 0xA4A9B0;
constexpr uint32_t kDim = 0x5E646C;
constexpr uint32_t kStale = 0x6B7078;
constexpr uint32_t kAccent = 0x6FB7C0;
constexpr uint32_t kRed = 0xE8262B;
constexpr uint32_t kRedDim = 0x3A1012;
constexpr uint32_t kNav = 0xFFF000;  // buttons and touch hints; amber stays for warnings
constexpr uint32_t kAmber = 0xF5B300;
constexpr uint32_t kGreen = 0x4CC36A;
constexpr uint32_t kGreenSoft = 0x7FD69A;
constexpr uint32_t kUnlit = 0x202327;
constexpr uint32_t kTickMinor = 0x4A4F56;
}  // namespace colour

inline lv_color_t hex(uint32_t c) { return lv_color_hex(c); }

// Text colour for a value in this tone.
lv_color_t toneColour(dash::Tone t);

// Segment colour schemes.
enum class Palette : uint8_t {
  kHeat,   // green, amber, red along the scale (temperatures, MAP)
  kCool,   // soft green all along (pressures, levels)
  kRpm,    // green to amber, red from the shift point
  kAfr,    // rich green, stoich amber, lean red
};

// Colour at position t (0..1) of a scale. `red_from` is used by kRpm.
lv_color_t paletteColour(Palette p, float t, float red_from = 0.8667f);

// Mix a towards b by t (0..1).
lv_color_t mix(lv_color_t a, lv_color_t b, float t);

// --- Object helpers --------------------------------------------------------

// A plain object with no background, border, padding or scrolling that does
// not take clicks (so touches reach the screen's gesture handler).
lv_obj_t* plain(lv_obj_t* parent);

// A label with the given font and colour, aligned to the parent's centre
// with an offset.
lv_obj_t* label(lv_obj_t* parent, const lv_font_t* font, uint32_t colour, const char* text,
                int32_t x = 0, int32_t y = 0);

// Set a label's text only when it changed (no redraw, no reallocation).
void setText(lv_obj_t* lbl, const char* text);
void setColour(lv_obj_t* obj, lv_color_t c);
void setBorderColour(lv_obj_t* obj, lv_color_t c);
void setVisible(lv_obj_t* obj, bool visible);

// A rounded panel like the boxes in the Diagnostics design.
lv_obj_t* panel(lv_obj_t* parent, int32_t w, int32_t h, int32_t x, int32_t y);

// --- Draw helpers (inside an LV_EVENT_DRAW_MAIN handler) -------------------

// Point at radius r and angle deg around (cx, cy). Angles as LVGL: 0 at
// 3 o'clock, growing clockwise.
lv_point_precise_t polar(float cx, float cy, float r, float deg);

void drawLine(lv_layer_t* layer, lv_point_precise_t a, lv_point_precise_t b, int32_t width,
              lv_color_t c, lv_opa_t opa = LV_OPA_COVER, bool round = false);
void drawArc(lv_layer_t* layer, int32_t cx, int32_t cy, int32_t radius, int32_t width,
             float start_deg, float end_deg, lv_color_t c, lv_opa_t opa = LV_OPA_COVER);
void drawText(lv_layer_t* layer, const char* text, const lv_font_t* font, lv_color_t c,
              int32_t cx, int32_t cy);

// An object that covers the given area of its parent and calls `draw` to
// paint itself. `ctx` is passed back unchanged.
using DrawFn = void (*)(lv_layer_t* layer, const lv_area_t& area, void* ctx);
lv_obj_t* painter(lv_obj_t* parent, int32_t x, int32_t y, int32_t w, int32_t h, DrawFn draw,
                  void* ctx);

}  // namespace dash_ui
