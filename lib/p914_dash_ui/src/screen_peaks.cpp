// screen_peaks.cpp - Screen 4, Peaks: the knock peaks by cylinder pair at the
// top (a knock is a big deal, James 2026-12-20) and the engine peaks since the
// last reset below. Long-press 2 s resets them. No design image: built in the
// shared look.
#include <cstdio>

#include "screens.h"

namespace dash_ui {
namespace detail {
namespace {

constexpr dash::Peak kCellPeak[PeaksPage::kCells] = {
    dash::Peak::kMaxRpm,  dash::Peak::kMaxOilTemp, dash::Peak::kMaxCht1,
    dash::Peak::kMaxCht2, dash::Peak::kMaxEgt,     dash::Peak::kMinOil};
const char* const kCellName[PeaksPage::kCells] = {"MAX RPM",     "MAX OIL TEMP", "MAX CHT 1&2",
                                                   "MAX CHT 3&4", "MAX EGT 1&2",  "MIN OIL PRESS"};

}  // namespace

void PeaksPage::create(lv_obj_t* parent, DashUi&) {
  makeRoot(parent);
  tickRing(root);

  label(root, &dash_text_18, colour::kAccent, "KNOCK", 0, -158);
  static const char* const kBank[dash::kKnockBanks] = {"CYL 1&2", "CYL 3&4"};
  for (size_t b = 0; b < dash::kKnockBanks; ++b) {
    const int32_t x = b == 0 ? -78 : 78;
    knock_box_[b] = plain(root);
    lv_obj_set_size(knock_box_[b], 150, 100);
    lv_obj_align(knock_box_[b], LV_ALIGN_CENTER, x, -100);
    label(knock_box_[b], &dash_text_18, colour::kLabel, kBank[b], 0, -38);
    knock_val_[b] = label(knock_box_[b], &dash_text_32, colour::kStale, "---", 0, -10);
    SegBarConfig kb;
    kb.width = 130;
    kb.height = 10;
    kb.segments = 16;
    kb.gap = 2;
    kb.colours = BarColours::kKnock;
    knock_bar_[b].create(knock_box_[b], 0, 16, kb);
    knock_ev_[b] = label(knock_box_[b], &dash_text_18, colour::kDim, "0 EVENTS", 0, 38);
  }

  label(root, &dash_text_18, colour::kAccent, "ENGINE PEAKS", 0, -6);
  for (size_t i = 0; i < kCells; ++i) {
    const int32_t x = (i % 2 == 0) ? -78 : 78;
    const int32_t y = 22 + static_cast<int32_t>(i / 2) * 46;
    cap_[i] = label(root, &dash_text_18, colour::kLabel, kCellName[i], x, y);
    val_[i] = label(root, &dash_text_24, colour::kStale, "---", x, y + 22);
  }
  label(root, &dash_text_18, colour::kDim, "HOLD 2 S TO RESET", 0, 178);
}

void PeaksPage::update(const dash::DashView& v) {
  char txt[24];
  for (size_t i = 0; i < kCells; ++i) {
    const size_t pi = static_cast<size_t>(kCellPeak[i]);
    const dash::ValueView& p = v.peak[pi];
    setVisible(cap_[i], p.visible);
    setVisible(val_[i], p.visible);
    if (!p.visible) continue;
    const char* unit = v.temp_unit;
    if (kCellPeak[i] == dash::Peak::kMaxRpm) unit = "RPM";
    if (kCellPeak[i] == dash::Peak::kMinOil) unit = v.press_unit;
    if (p.has_value) {
      std::snprintf(txt, sizeof(txt), "%s %s", p.text, unit);
    } else {
      std::snprintf(txt, sizeof(txt), "---");
    }
    setText(val_[i], txt);
    setColour(val_[i], toneColour(p.tone));
  }
  for (size_t b = 0; b < dash::kKnockBanks; ++b) {
    const dash::KnockBar& k = v.knock[b];
    setVisible(knock_box_[b], k.visible);
    if (!k.visible) continue;
    knock_bar_[b].set(k.fill, k.peak, !k.dashes);
    setText(knock_val_[b], v.knock_peak_has[b] ? v.knock_peak_text[b] : "---");
    lv_color_t c = hex(colour::kStale);
    if (v.knock_peak_has[b]) {
      switch (k.colour) {
        case dash::KnockBarColour::kGreen: c = hex(colour::kText); break;
        case dash::KnockBarColour::kAmber: c = hex(colour::kAmber); break;
        case dash::KnockBarColour::kRed: c = hex(colour::kRed); break;
      }
    }
    setColour(knock_val_[b], c);
    std::snprintf(txt, sizeof(txt), "%lu EVENT%s", static_cast<unsigned long>(v.knock_events[b]),
                  v.knock_events[b] == 1 ? "" : "S");
    setText(knock_ev_[b], txt);
  }
}

}  // namespace detail
}  // namespace dash_ui
