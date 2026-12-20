// screens.h - Internal to lib/p914_dash_ui: the page classes behind DashUi.
#pragma once

#include <lvgl.h>

#include "dash_ui.h"
#include "theme.h"
#include "widgets.h"

namespace dash_ui {
namespace detail {

// A number with its unit beside it and an amber "!" when the sensor is in
// fault; coloured by the value's tone. Centred at (x, y) from the parent's
// centre.
struct Value {
  lv_obj_t* row = nullptr;
  lv_obj_t* num = nullptr;
  lv_obj_t* unit = nullptr;
  lv_obj_t* bang = nullptr;

  void create(lv_obj_t* parent, const lv_font_t* num_font, const lv_font_t* unit_font,
              int32_t x, int32_t y);
  void set(const dash::ValueView& v, const char* unit_text);
};

// A caption, value and segmented bar stacked in a tile, used on the
// Critical and Engine tuning screens.
struct Tile {
  lv_obj_t* box = nullptr;
  lv_obj_t* caption = nullptr;
  Value value;
  SegBar bar;
  bool has_bar = false;

  void create(lv_obj_t* parent, int32_t w, int32_t h, const char* caption_text,
              const lv_font_t* num_font, const lv_font_t* unit_font, int32_t value_y,
              const SegBarConfig* bar_cfg, int32_t bar_y);
  void set(const dash::ValueView& v, const char* unit_text);
};

class Page {
 public:
  virtual ~Page() = default;
  virtual void create(lv_obj_t* parent, DashUi& ui) = 0;
  virtual void update(const dash::DashView& v) = 0;
  // The page has something to show (a screen with nothing fitted is
  // skipped when swiping).
  virtual bool hasContent(const dash::DashView&) const { return true; }
  virtual const char* title() const = 0;
  lv_obj_t* root = nullptr;

 protected:
  lv_obj_t* makeRoot(lv_obj_t* parent);
};

class HomePage : public Page {
 public:
  void create(lv_obj_t* parent, DashUi& ui) override;
  void update(const dash::DashView& v) override;
  const char* title() const override { return ""; }

 private:
  static void drawDial(lv_layer_t* layer, const lv_area_t& area, void* ctx);
  SegArc arc_;
  lv_obj_t* dial_ = nullptr;
  float needle_ = 0.0f;
  bool needle_live_ = false;
  float shift_ = 6500.0f / 7500.0f;
  float max_rpm_ = 7500.0f;
  Value big_;
  lv_obj_t* big_unit_ = nullptr;
  Value small_;
  lv_obj_t* no_fix_ = nullptr;
  Value fuel_;
  SegBar fuel_bar_;
  lv_obj_t* fuel_caption_ = nullptr;
  Value batt_;
  lv_obj_t* batt_caption_ = nullptr;
};

class CriticalPage : public Page {
 public:
  void create(lv_obj_t* parent, DashUi& ui) override;
  void update(const dash::DashView& v) override;
  bool hasContent(const dash::DashView& v) const override;
  const char* title() const override { return "CRITICAL"; }

 private:
  Tile oil_, oil_temp_, fuel_press_, cht_, egt_;
  SegArc oil_arc_, oil_temp_arc_;
};

class TuningPage : public Page {
 public:
  void create(lv_obj_t* parent, DashUi& ui) override;
  void update(const dash::DashView& v) override;
  bool hasContent(const dash::DashView& v) const override;
  const char* title() const override { return "ENGINE TUNING"; }

 private:
  SegArc afr_arc_;
  lv_obj_t* afr_caption_ = nullptr;
  Value afr_;
  Tile map_, tps_;
  lv_obj_t* knock_box_[dash::kKnockBanks] = {};
  lv_obj_t* knock_caption_[dash::kKnockBanks] = {};
  SegBar knock_bar_[dash::kKnockBanks];
  lv_obj_t* knock_val_[dash::kKnockBanks] = {};
  Value rpm_;
  lv_obj_t* rpm_unit_ = nullptr;
};

class PeaksPage : public Page {
 public:
  void create(lv_obj_t* parent, DashUi& ui) override;
  void update(const dash::DashView& v) override;
  const char* title() const override { return "PEAKS"; }

 private:
  static constexpr size_t kRows = dash::kPeakCount + dash::kKnockBanks;
  lv_obj_t* list_ = nullptr;
  lv_obj_t* row_[kRows] = {};
  lv_obj_t* name_[kRows] = {};
  lv_obj_t* val_[kRows] = {};
};

class DiagPage : public Page {
 public:
  void create(lv_obj_t* parent, DashUi& ui) override;
  void update(const dash::DashView& v) override;
  const char* title() const override { return "DIAGNOSTICS"; }

 private:
  static constexpr size_t kNodeRows = 5;  // engine, dash, GPS, chassis, knock
  lv_obj_t* node_row_[kNodeRows] = {};
  lv_obj_t* node_name_[kNodeRows] = {};
  lv_obj_t* node_info_[kNodeRows] = {};
  lv_obj_t* node_pill_[kNodeRows] = {};
  lv_obj_t* node_pill_text_[kNodeRows] = {};
  lv_obj_t* sec_value_ = nullptr;
  Shield sec_icon_;
  lv_obj_t* fault_value_ = nullptr;
  lv_obj_t* gps_value_ = nullptr;
  SegBar gps_bar_;
  lv_obj_t* can_value_ = nullptr;
};

class SensorsPage : public Page {
 public:
  void create(lv_obj_t* parent, DashUi& ui) override;
  void update(const dash::DashView& v) override;
  const char* title() const override { return "SENSORS"; }
  void setSetup(const SensorSetup& s);

 private:
  static constexpr size_t kChannels = 12;  // sensor channels shown (not the 5 V monitor)
  static constexpr size_t kNodes = 3;      // GPS, knock, chassis
  static void onToggle(lv_event_t* e);
  static void onButton(lv_event_t* e);
  DashUi* ui_ = nullptr;
  lv_obj_t* box_[kChannels] = {};
  lv_obj_t* node_box_[kNodes] = {};
};

class SettingsPage : public Page {
 public:
  void create(lv_obj_t* parent, DashUi& ui) override;
  void update(const dash::DashView&) override {}
  const char* title() const override { return "SETTINGS"; }
  void setLights(const dash::LightSettings& lights);

 private:
  static void onSwitch(lv_event_t* e);
  static void onSlider(lv_event_t* e);
  static void onButton(lv_event_t* e);
  void showPercent(int pct);
  DashUi* ui_ = nullptr;
  lv_obj_t* switch_ = nullptr;
  lv_obj_t* slider_ = nullptr;
  lv_obj_t* percent_ = nullptr;
  lv_obj_t* sensors_button_ = nullptr;
  lv_obj_t* fuel_button_ = nullptr;
  lv_obj_t* back_button_ = nullptr;
};

// Settings > Fuel: the fuel blend that is written into every log (so the log
// says which fuel the engine ran on). Slider = share of fuel 1, two octane
// steppers, Save and Cancel. docs/node_b_ui.md "Fuel blend".
class FuelPage : public Page {
 public:
  void create(lv_obj_t* parent, DashUi& ui) override;
  void update(const dash::DashView&) override {}
  const char* title() const override { return "FUEL"; }
  void setBlend(const fuel::Blend& blend);
  void setStatus(FuelStatus status);
  void setKnown(bool known);

 private:
  static void onSlider(lv_event_t* e);
  static void onStep(lv_event_t* e);
  static void onButton(lv_event_t* e);
  void show(const fuel::Blend& blend);
  lv_obj_t* stepButton(lv_obj_t* parent, const char* text, int32_t x, int32_t y);
  DashUi* ui_ = nullptr;
  lv_obj_t* blend_text_ = nullptr;
  lv_obj_t* estimate_ = nullptr;
  lv_obj_t* share_ = nullptr;
  lv_obj_t* slider_ = nullptr;
  lv_obj_t* octane_[2] = {};
  lv_obj_t* minus_[2] = {};
  lv_obj_t* plus_[2] = {};
  lv_obj_t* status_ = nullptr;
  lv_obj_t* save_ = nullptr;
  lv_obj_t* cancel_ = nullptr;
  bool known_ = false;
  FuelStatus status_state_ = FuelStatus::kEditing;
};

// A rounded 116x40 button centred at (x, y) from the parent's centre.
lv_obj_t* actionButton(lv_obj_t* parent, const char* text, int32_t x, int32_t y, bool primary);

// Overlays shared by every screen: title tab with the security shield,
// warning banner, page dots, critical-alert ring and takeover.
class Overlay {
 public:
  void create(lv_obj_t* parent);
  void update(const dash::DashView& v, Screen screen, const char* title);

 private:
  static void drawRing(lv_layer_t* layer, const lv_area_t& area, void* ctx);
  lv_obj_t* ring_ = nullptr;
  bool ring_on_ = false;
  bool ring_lit_ = false;
  lv_obj_t* takeover_ = nullptr;
  lv_obj_t* take_title_ = nullptr;
  lv_obj_t* take_value_ = nullptr;
  lv_obj_t* take_more_ = nullptr;
  lv_obj_t* ring_text_ = nullptr;
  lv_obj_t* tab_ = nullptr;
  lv_obj_t* tab_title_ = nullptr;
  Shield shield_;
  lv_obj_t* banner_ = nullptr;
  lv_obj_t* banner_text_ = nullptr;
  lv_obj_t* dots_ = nullptr;
  lv_obj_t* dot_[static_cast<size_t>(Screen::kLoopCount)] = {};
};

}  // namespace detail
}  // namespace dash_ui
