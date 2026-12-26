// widgets.h - Drawn gauge parts for the Node B dash: segmented arcs and bars
// (the style of James's designs), the security shield icon and the
// decorative red tick ring.
//
// Each widget is one LVGL object that paints itself in its draw event, so a
// 54-segment arc costs one object, not 54. Widgets are created once at boot;
// set() only stores the new value and invalidates when it changed.
#pragma once

#include <lvgl.h>
#include <stddef.h>
#include <stdint.h>

#include "theme.h"

namespace dash_ui {

// Segmented arc round (cx, cy) of the parent: `segments` blocks from
// start_deg, sweeping sweep_deg (negative sweeps anticlockwise). Lit blocks
// take the palette colour of their position; the rest are dark.
struct SegArcConfig {
  int32_t radius = 180;  // outer radius
  int32_t width = 18;
  float start_deg = 135.0f;
  float sweep_deg = 270.0f;
  uint16_t segments = 54;
  float gap_deg = 1.2f;
  Palette palette = Palette::kHeat;
  float red_from = 1.0f;     // kRpm: red zone start (0..1); unlit blocks there show dim red
  bool fill = true;          // false: draw the track only (with a marker)
};

class SegArc {
 public:
  void create(lv_obj_t* parent, int32_t cx, int32_t cy, const SegArcConfig& cfg);
  // fill: 0..1 lit; marker: 0..1, or negative for none. `live` false draws
  // the whole arc unlit (no reading).
  void set(float fill, float marker, bool live);
  lv_obj_t* obj() const { return obj_; }

 private:
  static void draw(lv_layer_t* layer, const lv_area_t& area, void* ctx);
  SegArcConfig cfg_;
  lv_obj_t* obj_ = nullptr;
  float fill_ = 0.0f;
  float marker_ = -1.0f;
  bool live_ = false;
};

// How a bar colours its blocks.
enum class BarColours : uint8_t {
  kPalette,  // palette colour of the block's position
  kKnock,    // dash::knockSegmentColour (green / amber / red around the threshold)
};

struct SegBarConfig {
  int32_t width = 140;
  int32_t height = 14;
  uint16_t segments = 18;
  int32_t gap = 2;
  Palette palette = Palette::kHeat;
  BarColours colours = BarColours::kPalette;
};

// Horizontal segmented bar with an optional marker line, like the MAP and
// TPS bars in the Engine tuning design. Centred at (x, y) from the parent's
// centre.
class SegBar {
 public:
  void create(lv_obj_t* parent, int32_t x, int32_t y, const SegBarConfig& cfg);
  void set(float fill, float marker, bool live);
  lv_obj_t* obj() const { return obj_; }

 private:
  static void draw(lv_layer_t* layer, const lv_area_t& area, void* ctx);
  SegBarConfig cfg_;
  lv_obj_t* obj_ = nullptr;
  float fill_ = 0.0f;
  float marker_ = -1.0f;
  bool live_ = false;
};

// Security shield (docs/node_b_ui.md "Security indicator"), about 28x32 px.
class Shield {
 public:
  void create(lv_obj_t* parent);
  void set(dash::SecurityIcon icon);
  lv_obj_t* obj() const { return obj_; }

 private:
  static void draw(lv_layer_t* layer, const lv_area_t& area, void* ctx);
  lv_obj_t* obj_ = nullptr;
  dash::SecurityIcon icon_ = dash::SecurityIcon::kHidden;
};

// Wi-Fi symbol: a dot and two arcs, 28x24 px. Hidden while the radio is off.
class WifiSymbol {
 public:
  void create(lv_obj_t* parent);
  void set(dash::WifiIcon icon);
  lv_obj_t* obj() const { return obj_; }

 private:
  static void draw(lv_layer_t* layer, const lv_area_t& area, void* ctx);
  lv_obj_t* obj_ = nullptr;
  dash::WifiIcon icon_ = dash::WifiIcon::kHidden;
};

// Cellular signal: four rising bars, 22x16 px. Hidden while unknown; all dark
// without a network.
class CellBars {
 public:
  void create(lv_obj_t* parent, int32_t x, int32_t y);
  void set(uint8_t bars);  // 0-4, or dash::kCellUnknown
  lv_obj_t* obj() const { return obj_; }

 private:
  static void draw(lv_layer_t* layer, const lv_area_t& area, void* ctx);
  lv_obj_t* obj_ = nullptr;
  uint8_t bars_ = dash::kCellUnknown;
};

// The red tick ring round the edge of the gauge screens (decoration, as in
// the designs). Drawn on the parent's full 480x480 area.
lv_obj_t* tickRing(lv_obj_t* parent);

}  // namespace dash_ui
