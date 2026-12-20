// screen_peaks.cpp - Screen 4, Peaks: the knock peaks by cylinder pair at the
// top (a knock is a big deal, James 2026-12-20) and the engine peaks since the
// last reset below. Long-press 2 s resets them. No design image: built in the
// shared look.
#include <cstdio>

#include "screens.h"

namespace dash_ui {
namespace detail {
namespace {

// Pairs across the screen: RPM | speed, CHT | EGT per cylinder pair, oil pressure
// min | max, then oil temp. kNone: no peak behind it yet (EGT 3&4).
constexpr int kNone = -1;
constexpr int kCellPeak[PeaksPage::kCells] = {
    static_cast<int>(dash::Peak::kMaxRpm),     static_cast<int>(dash::Peak::kMaxSpeed),
    static_cast<int>(dash::Peak::kMaxCht1),    static_cast<int>(dash::Peak::kMaxEgt),
    static_cast<int>(dash::Peak::kMaxCht2),    kNone,
    static_cast<int>(dash::Peak::kMinOil),     static_cast<int>(dash::Peak::kMaxOil)};
const char* const kCellName[PeaksPage::kCells] = {
    "RPM",      "SPEED",    "CHT 1&2", "EGT 1&2",
    "CHT 3&4",  "EGT 3&4",  "OIL MIN", "OIL MAX"};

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
    lv_obj_align(knock_box_[b], LV_ALIGN_CENTER, x, -96);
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

  label(root, &dash_text_18, colour::kAccent, "ENGINE PEAKS", 0, -30);
  // One line per reading: name at the left of its half, value at the right.
  for (size_t i = 0; i < kCells; ++i) {
    const int32_t left = (i % 2 == 0) ? 82 : 252;   // screen x of the half's left edge
    const int32_t right = left + 148;               // and of its right edge
    const int32_t y = kCentre + 4 + static_cast<int32_t>(i / 2) * 38;  // line centre
    cap_[i] = label(root, &dash_text_18, colour::kLabel, kCellName[i]);
    lv_obj_align(cap_[i], LV_ALIGN_TOP_LEFT, left, y - 11);
    val_[i] = label(root, &dash_text_24, colour::kStale, "---");
    lv_obj_align(val_[i], LV_ALIGN_TOP_RIGHT, -(kScreenSize - right), y - 14);
  }
  label(root, &dash_text_18, colour::kDim, "HOLD 2 S TO RESET", 0, 188);
}

void PeaksPage::update(const dash::DashView& v) {
  char txt[24];
  for (size_t i = 0; i < kCells; ++i) {
    if (kCellPeak[i] == kNone) {  // EGT 3&4: no sensor yet, hidden until planned sensors are on
      setVisible(cap_[i], kShowPlannedSensors);
      setVisible(val_[i], kShowPlannedSensors);
      if (!kShowPlannedSensors) continue;
      setText(val_[i], v.egt2.visible ? "---" : "N/A");
      setColour(val_[i], hex(colour::kStale));
      continue;
    }
    const dash::ValueView& p = v.peak[kCellPeak[i]];
    setVisible(cap_[i], p.visible);
    setVisible(val_[i], p.visible);
    if (!p.visible) continue;
    const char* unit = v.temp_unit;
    if (kCellPeak[i] == static_cast<int>(dash::Peak::kMaxRpm)) unit = "";
    if (kCellPeak[i] == static_cast<int>(dash::Peak::kMaxSpeed)) unit = v.speed_unit;
    if (kCellPeak[i] == static_cast<int>(dash::Peak::kMinOil) ||
        kCellPeak[i] == static_cast<int>(dash::Peak::kMaxOil)) {
      unit = v.press_unit;
    }
    if (p.has_value) {
      std::snprintf(txt, sizeof(txt), unit[0] != '\0' ? "%s %s" : "%s", p.text, unit);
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
