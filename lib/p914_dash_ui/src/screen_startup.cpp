// screen_startup.cpp - Startup check: every node and every sensor with a
// status, in a list that is paged (scrolled) when it does not fit. The first
// screen after the startup splash; the swipe loop can return to it at any time.
// James 2026-12-20. The auto-scroll and 5 second timers live in the DashUi.
#include <cstdio>

#include "screens.h"

namespace dash_ui {
namespace detail {
namespace {

constexpr int32_t kRowW = 280;
constexpr int32_t kRowH = 32;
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
  lv_obj_align(info_[slot], LV_ALIGN_LEFT_MID, 112, 0);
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
  for (size_t i = 0; i < dash::kSigCount; ++i) {
    addRow(list_, dash::sigName(static_cast<dash::Sig>(i)), slot++);
  }
  page_label_ = label(root, &dash_text_18, colour::kDim, "CHECK 1 / 3", 0, 162);
}

int StartupPage::pageCount() const {
  const int sensor_rows = 1 + static_cast<int>(dash::kSigCount);  // heading + sensors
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
  if (hold) {
    setText(page_label_, "TAP TO CONTINUE");
    setColour(page_label_, hex(colour::kAmber));
    return;
  }
  char txt[24];
  std::snprintf(txt, sizeof(txt), "CHECK %d / %d", page_ + 1, pageCount());
  setText(page_label_, txt);
  setColour(page_label_, hex(colour::kDim));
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
  for (size_t i = 0; i < dash::kSigCount; ++i) {
    const size_t s = kNodes + i;
    setText(info_[s], "");
    switch (v.sig_state[i]) {
      case p914::SignalState::kOk: pillStyle(pill_[s], pill_text_[s], colour::kGreen, "OK"); break;
      case p914::SignalState::kStale: pillStyle(pill_[s], pill_text_[s], colour::kStale, "WAIT"); break;
      case p914::SignalState::kFault: pillStyle(pill_[s], pill_text_[s], colour::kRed, "FAULT"); break;
      case p914::SignalState::kNotFitted:
      default: pillStyle(pill_[s], pill_text_[s], colour::kStale, "N/A"); break;
    }
  }
}

}  // namespace detail
}  // namespace dash_ui
