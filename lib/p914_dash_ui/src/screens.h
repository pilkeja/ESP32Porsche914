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
  virtual const char* title() const = 0;
  lv_obj_t* root = nullptr;

 protected:
  lv_obj_t* makeRoot(lv_obj_t* parent);
};

class StartupPage : public Page {
 public:
  static constexpr int kRowsPerPage = 9;
  void create(lv_obj_t* parent, DashUi& ui) override;
  void update(const dash::DashView& v) override;
  const char* title() const override { return "STARTUP CHECK"; }
  int pageCount() const;
  int page() const { return page_; }
  void showPage(int page);
  bool firstIssue(const dash::DashView& v, int* page) const;  // LOST node or FAULT sensor
  void setHold(bool hold);  // "TAP TO CONTINUE" in place of the page counter

 private:
  static constexpr size_t kNodes = 6;  // engine, dash, security, GPS, knock, chassis
  lv_obj_t* addRow(lv_obj_t* list, const char* name, size_t slot);
  lv_obj_t* list_ = nullptr;
  lv_obj_t* page_label_ = nullptr;
  int page_ = 0;
  bool hold_ = false;
  static constexpr size_t kSensors = dash::kSigCount;
  lv_obj_t* info_[kNodes + kSensors] = {};
  lv_obj_t* pill_[kNodes + kSensors] = {};
  lv_obj_t* pill_text_[kNodes + kSensors] = {};
};

class HomePage : public Page {
 public:
  void create(lv_obj_t* parent, DashUi& ui) override;
  void update(const dash::DashView& v) override;
  const char* title() const override { return ""; }
  void moveNeedle(float fill);

 private:
  static constexpr int kRows = 4;  // fuel, oil temp, CHT, battery
  static void drawDial(lv_layer_t* layer, const lv_area_t& area, void* ctx);
  static void dialCovers(lv_event_t* e);
  void paintGradient(lv_draw_buf_t* face);
  void paintFace(lv_draw_buf_t* face, bool lit);
  void paintFaces();
  void compose(const lv_area_t& box);
  void composeAll();
  void sweepNeedle(float from_fill, float to_fill);
  // Pictures of the dial, 480x480 RGB565, allocated once at boot.
  lv_draw_buf_t* lit_ = nullptr;    // finished face with the whole gradient lit
  lv_draw_buf_t* unlit_ = nullptr;  // the same face with the dark track
  lv_draw_buf_t* frame_ = nullptr;  // what is on screen: both faces and the needle
  lv_obj_t* canvas_ = nullptr;
  lv_obj_t* dial_ = nullptr;
  float fill_ = 0.0f;       // needle position, 0..1 of the face
  bool live_ = false;
  float red_from_ = 6500.0f / 7500.0f;
  float max_rpm_ = 7500.0f;
  float start_deg_ = 270.0f - 270.0f * (6500.0f / 7500.0f);  // 0 RPM; the shift point is at 12 o'clock
  lv_obj_t* centre_num_ = nullptr;
  lv_obj_t* centre_unit_ = nullptr;
  lv_obj_t* caption_ = nullptr;
  lv_obj_t* row_caption_[kRows] = {};
  lv_obj_t* row_value_[kRows] = {};
};

class CriticalPage : public Page {
 public:
  void create(lv_obj_t* parent, DashUi& ui) override;
  void update(const dash::DashView& v) override;
  const char* title() const override { return "CRITICAL"; }

 private:
  enum class Icon2 : uint8_t { kOilCan, kThermometer, kFuelPump, kEngine, kGear, kNone };
  // Caption, value, optional bar and icon of one reading.
  struct Tile2 {
    lv_obj_t* caption = nullptr;
    Value value;
    SegBar bar;
    bool has_bar = false;
    lv_obj_t* icon = nullptr;
  };
  void createTile(lv_obj_t* root, Tile2& t, const char* cap, int32_t x, int32_t y, int32_t bar_w,
                  Icon2 ic, int32_t ix, int32_t iy);
  static void setTile(Tile2& t, const dash::ValueView& v, const char* unit);
  Tile2 oil_, oil_temp_, fuel_press_, cht1_, cht2_, trans_;
  Value egt1_, egt2_;
  lv_obj_t* egt_caption_ = nullptr;
  lv_obj_t* egt_b1_label_ = nullptr;
  lv_obj_t* egt_b2_label_ = nullptr;
  lv_obj_t* egt_divider_ = nullptr;
  SegArc oil_arc_, oil_temp_arc_;
  lv_obj_t* empty_ = nullptr;  // shown when no sensor on this screen is fitted
};

class TuningPage : public Page {
 public:
  void create(lv_obj_t* parent, DashUi& ui) override;
  void update(const dash::DashView& v) override;
  const char* title() const override { return "ENGINE TUNING"; }

 private:
  // MAP or throttle: bar, names, value and range.
  struct Reading {
    SegBar bar;
    lv_obj_t* name = nullptr;
    lv_obj_t* abbr = nullptr;
    Value value;
    lv_obj_t* range = nullptr;
  };
  static void createReading(lv_obj_t* root, Reading& r, const char* name, const char* abbr,
                            int32_t x, Palette p);
  static void setReading(Reading& r, const dash::ValueView& v, const char* unit, const char* range);
  SegArc afr_arc_;
  lv_obj_t* afr_caption_ = nullptr;
  lv_obj_t* afr_unit_ = nullptr;
  Value afr_;
  Reading map_, tps_;
  lv_obj_t* afr_scale_ = nullptr;
  lv_obj_t* empty_ = nullptr;  // shown when no sensor on this screen is fitted
};

class PeaksPage : public Page {
 public:
  static constexpr size_t kCells = 8;  // 4 rows of 2: RPM|speed, CHT|EGT (x2), oil pressure min|max
  void create(lv_obj_t* parent, DashUi& ui) override;
  void update(const dash::DashView& v) override;
  const char* title() const override { return "PEAKS"; }

 private:
  lv_obj_t* knock_box_[dash::kKnockBanks] = {};
  SegBar knock_bar_[dash::kKnockBanks];
  lv_obj_t* knock_val_[dash::kKnockBanks] = {};
  lv_obj_t* knock_ev_[dash::kKnockBanks] = {};
  lv_obj_t* units_ = nullptr;
  lv_obj_t* cap_[kCells] = {};
  lv_obj_t* val_[kCells] = {};
};

class DiagPage : public Page {
 public:
  void create(lv_obj_t* parent, DashUi& ui) override;
  void update(const dash::DashView& v) override;
  const char* title() const override { return "DIAGNOSTICS"; }

 private:
  static constexpr size_t kNodeRows = 6;  // engine, dash, security, GPS, knock, chassis
  lv_obj_t* node_row_[kNodeRows] = {};
  lv_obj_t* node_name_[kNodeRows] = {};
  lv_obj_t* node_pill_[kNodeRows] = {};
  lv_obj_t* node_pill_text_[kNodeRows] = {};
  lv_obj_t* sec_value_ = nullptr;
  Shield sec_icon_;
  lv_obj_t* fault_value_ = nullptr;
  lv_obj_t* gps_value_ = nullptr;
  SegBar gps_bar_;
  lv_obj_t* can_val_[3] = {};  // TX, RX, errors
};

class SensorsPage : public Page {
 public:
  void create(lv_obj_t* parent, DashUi& ui) override;
  void update(const dash::DashView& v) override;
  const char* title() const override { return "SENSORS"; }
  void setSetup(const SensorSetup& s);
  void setStatus(SaveStatus status);
  void setKnown(bool known);

 private:
  // The 14 sensor channels in p914::sensor_channel order (minus the 5 V supply
  // monitor): they are the first 14 dash::Sig values.
  static constexpr size_t kChannels = 14;
  static constexpr size_t kNodes = 4;      // security, GPS, knock, chassis
  static void onToggle(lv_event_t* e);
  static void onButton(lv_event_t* e);
  DashUi* ui_ = nullptr;
  lv_obj_t* box_[kChannels] = {};
  lv_obj_t* node_box_[kNodes] = {};
  lv_obj_t* status_ = nullptr;  // the heading, or how the save went
  lv_obj_t* reset_ = nullptr;
  lv_obj_t* cancel_ = nullptr;
  lv_obj_t* save_ = nullptr;
  bool known_ = false;
  SaveStatus status_state_ = SaveStatus::kEditing;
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
  void showValues(int pct, int startup_s, int screen_pct);
  void fromScreen(bool commit);
  DashUi* ui_ = nullptr;
  lv_obj_t* switch_ = nullptr;
  lv_obj_t* slider_ = nullptr;
  lv_obj_t* percent_ = nullptr;
  lv_obj_t* screen_slider_ = nullptr;
  lv_obj_t* screen_label_ = nullptr;
  lv_obj_t* startup_slider_ = nullptr;
  lv_obj_t* startup_label_ = nullptr;
  lv_obj_t* sensors_button_ = nullptr;
  lv_obj_t* fuel_button_ = nullptr;
  lv_obj_t* wifi_button_ = nullptr;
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
  void setStatus(SaveStatus status);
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
  SaveStatus status_state_ = SaveStatus::kEditing;
};

// Settings > Wi-Fi: the garage Wi-Fi switch, what Node A says about it and
// the network to join. docs/node_b_ui.md "Garage Wi-Fi".
class WifiPage : public Page {
 public:
  void create(lv_obj_t* parent, DashUi& ui) override;
  void update(const dash::DashView&) override {}
  const char* title() const override { return "GARAGE WI-FI"; }
  void setView(const dash::WifiView& v);

 private:
  static void onSwitch(lv_event_t* e);
  static void onBack(lv_event_t* e);
  DashUi* ui_ = nullptr;
  lv_obj_t* switch_ = nullptr;
  lv_obj_t* headline_ = nullptr;
  lv_obj_t* detail_ = nullptr;
  lv_obj_t* network_ = nullptr;
  lv_obj_t* back_ = nullptr;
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
  int32_t ring_width_ = kRingWidth;
  int tab_tall_ = -1;  // tab sized for the banner: 1 yes, 0 no, -1 not set
  lv_obj_t* parent_ = nullptr;  // where the banner sits on Home
  Screen styled_for_ = Screen::kCount;  // screen the tab, banner and dots are laid out for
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
