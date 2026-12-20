// screen_startup.cpp - Startup check: every node and every sensor with a
// status, in a list that is paged (scrolled) when it does not fit. The first
// screen after the startup splash; it is not in the swipe loop. Tap or swipe
// left = next page, swipe right = back, hold = skip to Home.
// James 2026-12-20. The auto-scroll and 5 second timers live in the DashUi.
#include <cstdio>

#include "screens.h"

namespace dash_ui {
namespace detail {
namespace {

constexpr int32_t kRowW = 256;
constexpr int32_t kRowH = 30;
constexpr int32_t kRowGap = 4;
constexpr int32_t kViewH = StartupPage::kRowsPerPage * kRowH + (StartupPage::kRowsPerPage - 1) * kRowGap;

constexpr uint8_t kNodeOrder[] = {p914::kNodeEngine, p914::kNodeDash, p914::kNodeGps,
                                  p914::kNodeChassis, p914::kNodeKnock};
const char* const kNodeName[] = {"ENGINE", "DASH", "GPS", "CHASSIS", "KNOCK"};

void pillStyle(lv_obj_t* pill, lv_obj_t* text, uint32_t c, const char* s) {
  lv_obj_set_style_border_color(pill, hex(c), 0);
  setColour(text, hex(c));
  setText(text, s);
}

// Sensors in the order of the Critical screen, then the rest. sig < 0: a
// reading with no CAN signal yet (1 = trans temp, 2 = EGT cylinders 3&4).
struct SensorRow {
  const char* name;
  int sig;
  int extra;
};
const SensorRow kSensorOrder[] = {
    {"RPM", static_cast<int>(dash::Sig::kRpm), 0},
    {"THROTTLE", static_cast<int>(dash::Sig::kTps), 0},
    {"MAP", static_cast<int>(dash::Sig::kMap), 0},
    {"AFR", static_cast<int>(dash::Sig::kAfr), 0},
    {"OIL PRESSURE", static_cast<int>(dash::Sig::kOil), 0},
    {"OIL TEMP", static_cast<int>(dash::Sig::kOilTemp), 0},
    {"FUEL PRESSURE", static_cast<int>(dash::Sig::kFuelPress), 0},
    {"TRANS TEMP", -1, 1},
    {"CHT CYL 1&2", static_cast<int>(dash::Sig::kCht1), 0},
    {"CHT CYL 3&4", static_cast<int>(dash::Sig::kCht2), 0},
    {"EGT CYL 1&2", static_cast<int>(dash::Sig::kEgt1), 0},
    {"EGT CYL 3&4", -1, 2},
    {"BATTERY", static_cast<int>(dash::Sig::kBatt), 0},
    {"FUEL LEVEL", static_cast<int>(dash::Sig::kFuelLevel), 0},
    {"KNOCK CYL 1&2", static_cast<int>(dash::Sig::kKnock1), 0},
    {"KNOCK CYL 3&4", static_cast<int>(dash::Sig::kKnock2), 0},
};
// The i-th row that is shown: planned readings (sig < 0) only when enabled.
const SensorRow& shownRow(size_t i) {
  for (const SensorRow& r : kSensorOrder) {
    if (r.sig < 0 && !kShowPlannedSensors) continue;
    if (i-- == 0) return r;
  }
  return kSensorOrder[0];
}
static_assert(sizeof(kSensorOrder) / sizeof(kSensorOrder[0]) == dash::kSigCount + 2,
              "every signal is listed once, plus the two planned readings");

}  // namespace

lv_obj_t* StartupPage::addRow(lv_obj_t* list, const char* name, size_t slot) {
  lv_obj_t* r = plain(list);
  lv_obj_set_size(r, kRowW, kRowH);
  lv_obj_set_style_bg_color(r, hex(colour::kPanel), 0);
  lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color(r, hex(colour::kPanelBorder), 0);
  lv_obj_set_style_border_width(r, 1, 0);
  lv_obj_set_style_radius(r, 6, 0);
  lv_obj_t* n = label(r, &dash_text_18, colour::kText, name);
  lv_obj_align(n, LV_ALIGN_LEFT_MID, 10, 0);
  info_[slot] = label(r, &dash_text_18, colour::kLabel, "");
  lv_obj_align(info_[slot], LV_ALIGN_LEFT_MID, 94, 0);
  pill_[slot] = plain(r);
  lv_obj_set_size(pill_[slot], 58, 22);
  lv_obj_align(pill_[slot], LV_ALIGN_RIGHT_MID, -6, 0);
  lv_obj_set_style_radius(pill_[slot], LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_width(pill_[slot], 2, 0);
  pill_text_[slot] = label(pill_[slot], &dash_text_18, colour::kStale, "--");
  return r;
}

void StartupPage::create(lv_obj_t* parent, DashUi&) {
  makeRoot(parent);
  tickRing(root);

  lv_obj_t* view = plain(root);
  lv_obj_set_size(view, kRowW, kViewH);
  lv_obj_align(view, LV_ALIGN_CENTER, 0, 0);
  list_ = plain(view);
  lv_obj_set_size(list_, kRowW, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(list_, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(list_, kRowGap, 0);
  lv_obj_set_pos(list_, 0, 0);

  size_t slot = 0;
  auto heading = [&](const char* text) {
    lv_obj_t* h = plain(list_);
    lv_obj_set_size(h, kRowW, kRowH);
    lv_obj_t* l = label(h, &dash_text_18, colour::kAccent, text);
    lv_obj_align(l, LV_ALIGN_CENTER, 0, 0);
  };
  heading("NODES");
  for (size_t i = 0; i < kNodes; ++i) addRow(list_, kNodeName[i], slot++);
  // Start the sensors on a new page: pad the nodes page with empty rows.
  for (int i = 1 + static_cast<int>(kNodes); i < kRowsPerPage; ++i) {
    lv_obj_t* gap = plain(list_);
    lv_obj_set_size(gap, kRowW, kRowH);
  }
  heading("SENSORS");
  for (size_t i = 0; i < kSensors; ++i) addRow(list_, shownRow(i).name, slot++);
  page_label_ = label(root, &dash_text_18, colour::kDim, "", 0, 176);
}

int StartupPage::pageCount() const {
  const int sensor_rows = 1 + static_cast<int>(kSensors);  // heading + sensors
  return 1 + (sensor_rows + kRowsPerPage - 1) / kRowsPerPage;     // nodes page + sensor pages
}

void StartupPage::showPage(int page) {
  const int n = pageCount();
  if (page < 0) page = 0;
  if (page >= n) page = n - 1;
  page_ = page;
  lv_obj_set_y(list_, -page * kRowsPerPage * (kRowH + kRowGap));
  setHold(hold_);
}

void StartupPage::setHold(bool hold) {
  hold_ = hold;
  const bool last = page_ + 1 >= pageCount();
  char txt[40];
  if (hold || last) {
    std::snprintf(txt, sizeof(txt), "TAP TO CONTINUE");
  } else {
    std::snprintf(txt, sizeof(txt), "%d/%d  TAP FOR NEXT", page_ + 1, pageCount());
  }
  setText(page_label_, txt);
  setColour(page_label_, hex(hold ? colour::kAmber : (last ? colour::kText : colour::kDim)));
}

void StartupPage::update(const dash::DashView& v) {
  for (size_t i = 0; i < kNodes; ++i) {
    const dash::NodeView& n = v.node[kNodeOrder[i]];
    if (!n.fitted) {
      setText(info_[i], "");
      pillStyle(pill_[i], pill_text_[i], colour::kStale, "N/A");
    } else {
      setText(info_[i], n.state);
      if (n.lost) {
        pillStyle(pill_[i], pill_text_[i], colour::kRed, "LOST");
      } else if (n.online) {
        pillStyle(pill_[i], pill_text_[i], colour::kGreen, "ON");
      } else {
        pillStyle(pill_[i], pill_text_[i], colour::kStale, "WAIT");
      }
    }
  }
  for (size_t i = 0; i < kSensors; ++i) {
    const size_t s = kNodes + i;
    const SensorRow& r = shownRow(i);
    setText(info_[s], "");
    p914::SignalState st = p914::SignalState::kNotFitted;
    if (r.sig >= 0) {
      st = v.sig_state[r.sig];
    } else {
      const dash::ValueView& rv = r.extra == 1 ? v.trans_temp : v.egt2;
      if (rv.visible) {
        st = rv.tone == dash::Tone::kFault
                 ? p914::SignalState::kFault
                 : (rv.has_value ? p914::SignalState::kOk : p914::SignalState::kStale);
      }
    }
    switch (st) {
      case p914::SignalState::kOk: pillStyle(pill_[s], pill_text_[s], colour::kGreen, "OK"); break;
      case p914::SignalState::kStale: pillStyle(pill_[s], pill_text_[s], colour::kStale, "WAIT"); break;
      case p914::SignalState::kFault: pillStyle(pill_[s], pill_text_[s], colour::kRed, "FAULT"); break;
      case p914::SignalState::kNotFitted:
      default: pillStyle(pill_[s], pill_text_[s], colour::kStale, "N/A"); break;
    }
  }
}

// The page of the first problem: a fitted node LOST, or a sensor in FAULT.
bool StartupPage::firstIssue(const dash::DashView& v, int* page) const {
  for (size_t i = 0; i < kNodes; ++i) {
    const dash::NodeView& n = v.node[kNodeOrder[i]];
    if (n.fitted && n.lost) {
      *page = 0;
      return true;
    }
  }
  for (size_t i = 0; i < kSensors; ++i) {
    const SensorRow& r = shownRow(i);
    const bool fault = r.sig >= 0
                           ? v.sig_state[r.sig] == p914::SignalState::kFault
                           : (r.extra == 1 ? v.trans_temp : v.egt2).tone == dash::Tone::kFault &&
                                 (r.extra == 1 ? v.trans_temp : v.egt2).visible;
    if (fault) {
      *page = 1 + static_cast<int>((1 + i) / kRowsPerPage);
      return true;
    }
  }
  return false;
}

}  // namespace detail
}  // namespace dash_ui
