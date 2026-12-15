// screen_diag.cpp - Screen 5, Diagnostics: nodes online with state, reset
// reason and protocol, security state, sensor faults, GPS satellites and
// fix, and Node B's CAN counters. Long-press 2 s opens settings when stopped.
// docs/node_b_ui.md "Screens and navigation"; design diagnostics.jpeg (nodes
// are named by their job, not "Node 01/02/03").
#include <cstdio>

#include "screens.h"

namespace dash_ui {
namespace detail {
namespace {

constexpr uint8_t kNodeOrder[] = {p914::kNodeEngine, p914::kNodeDash, p914::kNodeGps,
                                  p914::kNodeChassis, p914::kNodeKnock};
const char* const kNodeName[] = {"ENGINE", "DASH", "GPS", "CHASSIS", "KNOCK"};

lv_obj_t* header(lv_obj_t* parent, const char* text, int32_t y) {
  return label(parent, &dash_text_18, colour::kAccent, text, 0, y);
}

void pillStyle(lv_obj_t* pill, lv_obj_t* text, uint32_t c, const char* s) {
  lv_obj_set_style_border_color(pill, hex(c), 0);
  setColour(text, hex(c));
  setText(text, s);
}

}  // namespace

void DiagPage::create(lv_obj_t* parent, DashUi&) {
  makeRoot(parent);
  tickRing(root);

  header(root, "NODES", -150);
  lv_obj_t* list = plain(root);
  lv_obj_set_size(list, 330, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(list, 4, 0);
  lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 102);
  for (size_t i = 0; i < kNodeRows; ++i) {
    lv_obj_t* r = plain(list);
    node_row_[i] = r;
    lv_obj_set_size(r, 330, 30);
    lv_obj_set_style_bg_color(r, hex(colour::kPanel), 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(r, hex(colour::kPanelBorder), 0);
    lv_obj_set_style_border_width(r, 1, 0);
    lv_obj_set_style_radius(r, 6, 0);
    node_name_[i] = label(r, &dash_text_18, colour::kText, kNodeName[i]);
    lv_obj_align(node_name_[i], LV_ALIGN_LEFT_MID, 10, 0);
    node_info_[i] = label(r, &dash_text_18, colour::kLabel, "--");
    lv_obj_align(node_info_[i], LV_ALIGN_LEFT_MID, 92, 0);
    node_pill_[i] = plain(r);
    lv_obj_set_size(node_pill_[i], 58, 22);
    lv_obj_align(node_pill_[i], LV_ALIGN_RIGHT_MID, -6, 0);
    lv_obj_set_style_radius(node_pill_[i], LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(node_pill_[i], 2, 0);
    node_pill_text_[i] = label(node_pill_[i], &dash_text_18, colour::kGreen, "ON");
  }

  // Security and faults, side by side.
  lv_obj_t* sec = panel(root, 160, 64, -84, 46);
  label(sec, &dash_text_18, colour::kAccent, "SECURITY", 0, -16);
  sec_icon_.create(sec);
  lv_obj_align(sec_icon_.obj(), LV_ALIGN_CENTER, -54, 12);
  sec_value_ = label(sec, &dash_text_18, colour::kText, "NOT FITTED", 12, 12);

  lv_obj_t* faults = panel(root, 160, 64, 84, 46);
  label(faults, &dash_text_18, colour::kAccent, "FAULTS", 0, -16);
  fault_value_ = label(faults, &dash_text_18, colour::kGreen, "SYSTEM OK", 0, 12);

  gps_value_ = label(root, &dash_text_18, colour::kText, "GPS --", 0, 96);
  SegBarConfig gb;
  gb.width = 220;
  gb.height = 10;
  gb.segments = 20;
  gb.gap = 2;
  gb.palette = Palette::kCool;
  gps_bar_.create(root, 0, 120, gb);

  can_value_ = label(root, &dash_text_18, colour::kLabel, "CAN RX 0  TX 0  ERR 0", 0, 150);
}

void DiagPage::update(const dash::DashView& v) {
  char txt[64];
  for (size_t i = 0; i < kNodeRows; ++i) {
    const dash::NodeView& n = v.node[kNodeOrder[i]];
    setVisible(node_row_[i], n.fitted);
    if (!n.fitted) continue;
    if (n.mismatch) {
      std::snprintf(txt, sizeof(txt), "PROTOCOL %u", static_cast<unsigned>(n.protocol));
    } else if (n.reset[0] != '-' && !n.lost) {
      std::snprintf(txt, sizeof(txt), "%s  %s", n.state, n.reset);
    } else {
      std::snprintf(txt, sizeof(txt), "%s", n.state);
    }
    setText(node_info_[i], txt);
    setColour(node_info_[i], hex(n.mismatch ? colour::kAmber : colour::kLabel));
    if (n.lost) {
      pillStyle(node_pill_[i], node_pill_text_[i], colour::kRed, "LOST");
    } else if (n.online) {
      pillStyle(node_pill_[i], node_pill_text_[i], colour::kGreen, "ON");
    } else {
      pillStyle(node_pill_[i], node_pill_text_[i], colour::kStale, "WAIT");
    }
  }

  sec_icon_.set(v.security.icon == dash::SecurityIcon::kHidden ? dash::SecurityIcon::kDisarmed
                                                                : v.security.icon);
  setVisible(sec_icon_.obj(), v.security.icon != dash::SecurityIcon::kHidden);
  setText(sec_value_, v.security_label);
  uint32_t sc = colour::kLabel;
  switch (v.security.icon) {
    case dash::SecurityIcon::kArmed: sc = colour::kGreen; break;
    case dash::SecurityIcon::kImmobilized:
    case dash::SecurityIcon::kBlockPending: sc = colour::kRed; break;
    case dash::SecurityIcon::kAttention: sc = colour::kAmber; break;
    default: break;
  }
  setColour(sec_value_, hex(sc));
  lv_obj_align(sec_value_, LV_ALIGN_CENTER,
               v.security.icon == dash::SecurityIcon::kHidden ? 0 : 14, 12);

  if (v.fault_count == 0) {
    setText(fault_value_, "SYSTEM OK");
    setColour(fault_value_, hex(colour::kGreen));
  } else if (v.fault_count == 1) {
    setText(fault_value_, dash::sigName(v.faults[0]));
    setColour(fault_value_, hex(colour::kAmber));
  } else {
    std::snprintf(txt, sizeof(txt), "%u SENSORS", static_cast<unsigned>(v.fault_count));
    setText(fault_value_, txt);
    setColour(fault_value_, hex(colour::kAmber));
  }

  if (!v.gps_fitted) {
    setText(gps_value_, "GPS NOT FITTED");
    setColour(gps_value_, hex(colour::kStale));
  } else if (v.sats == 0xFF) {
    std::snprintf(txt, sizeof(txt), "GPS SATS --   %s", v.fix_text);
    setText(gps_value_, txt);
    setColour(gps_value_, hex(colour::kStale));
  } else {
    std::snprintf(txt, sizeof(txt), "GPS SATS %u   %s", static_cast<unsigned>(v.sats), v.fix_text);
    setText(gps_value_, txt);
    setColour(gps_value_, hex(v.gps_fix ? colour::kText : colour::kAmber));
  }
  setVisible(gps_bar_.obj(), v.gps_fitted);
  gps_bar_.set(v.sats == 0xFF ? 0.0f : v.sats / 20.0f, -1.0f, v.sats != 0xFF);

  std::snprintf(txt, sizeof(txt), "CAN RX %lu  TX %lu  ERR %lu",
                static_cast<unsigned long>(v.can.rx_frames),
                static_cast<unsigned long>(v.can.tx_frames),
                static_cast<unsigned long>(v.can.errors));
  setText(can_value_, txt);
  setColour(can_value_, hex(v.can.errors > 0 ? colour::kAmber : colour::kLabel));
}

}  // namespace detail
}  // namespace dash_ui
