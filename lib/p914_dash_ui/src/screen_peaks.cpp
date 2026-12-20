// screen_peaks.cpp - Screen 4, Peaks: highest RPM, CHT per head, EGT and
// oil temp, lowest oil pressure above 2000 RPM, and the knock peaks and
// event counts per bank. Long-press 2 s resets them.
// docs/node_b_ui.md "Screens and navigation". No design image yet: same
// style as the Diagnostics panels.
#include <cstdio>

#include "screens.h"

namespace dash_ui {
namespace detail {
namespace {

constexpr int32_t kRowW = 300;
constexpr int32_t kRowH = 33;

const char* const kNames[] = {"MAX RPM",  "MAX CHT 1&2", "MAX CHT 3&4", "MAX EGT 1&2",
                              "MIN OIL >2000", "MAX OIL TEMP", "KNOCK 1-2", "KNOCK 3-4"};

}  // namespace

void PeaksPage::create(lv_obj_t* parent, DashUi&) {
  makeRoot(parent);
  tickRing(root);

  list_ = plain(root);
  lv_obj_set_size(list_, kRowW, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(list_, LV_FLEX_FLOW_COLUMN);
  lv_obj_align(list_, LV_ALIGN_CENTER, 0, 6);
  for (size_t i = 0; i < kRows; ++i) {
    row_[i] = plain(list_);
    lv_obj_set_size(row_[i], kRowW, kRowH);
    lv_obj_set_style_border_side(row_[i], LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_color(row_[i], hex(colour::kPanelBorder), 0);
    lv_obj_set_style_border_width(row_[i], i + 1 < kRows ? 1 : 0, 0);
    name_[i] = label(row_[i], &dash_text_18, colour::kLabel, kNames[i]);
    lv_obj_align(name_[i], LV_ALIGN_LEFT_MID, 8, 0);
    val_[i] = label(row_[i], &dash_text_24, colour::kStale, "---");
    lv_obj_align(val_[i], LV_ALIGN_RIGHT_MID, -8, 0);
  }
  label(root, &dash_text_18, colour::kDim, "HOLD 2 S TO RESET", 0, 168);
}

void PeaksPage::update(const dash::DashView& v) {
  char txt[24];
  for (size_t i = 0; i < dash::kPeakCount; ++i) {
    const dash::ValueView& p = v.peak[i];
    setVisible(row_[i], p.visible);
    if (!p.visible) continue;
    const char* unit = v.temp_unit;
    if (i == static_cast<size_t>(dash::Peak::kMaxRpm)) unit = "RPM";
    if (i == static_cast<size_t>(dash::Peak::kMinOil)) unit = v.press_unit;
    if (p.has_value) {
      std::snprintf(txt, sizeof(txt), "%s %s", p.text, unit);
    } else {
      std::snprintf(txt, sizeof(txt), "---");
    }
    setText(val_[i], txt);
    setColour(val_[i], toneColour(p.tone));
  }
  for (size_t b = 0; b < dash::kKnockBanks; ++b) {
    const size_t i = dash::kPeakCount + b;
    setVisible(row_[i], v.knock[b].visible);
    if (!v.knock[b].visible) continue;
    if (v.knock_peak_has[b]) {
      std::snprintf(txt, sizeof(txt), "%s  %lu EV", v.knock_peak_text[b],
                    static_cast<unsigned long>(v.knock_events[b]));
    } else {
      std::snprintf(txt, sizeof(txt), "---");
    }
    setText(val_[i], txt);
    setColour(val_[i], hex(v.knock_peak_has[b] ? colour::kText : colour::kStale));
  }
}

}  // namespace detail
}  // namespace dash_ui
