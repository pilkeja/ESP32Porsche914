// screen_diag.cpp - Screen 5, Diagnostics: online nodes with a status pill,
// security state and cellular signal, faults, GPS satellites and fix, volts and amps of the
// telemetry 12 V feed, and Node B's CAN counters.
// Long-press 2 s opens settings when stopped. Design: diagnostics.jpeg, with
// the nodes named by their job (James 2026-12-20).
#include <cstdio>
#include <cstring>

#include "screens.h"

namespace dash_ui {
namespace detail {
namespace {

constexpr uint8_t kNodeOrder[] = {p914::kNodeEngine, p914::kNodeDash,  p914::kNodeSecurity,
                                  p914::kNodeGps,    p914::kNodeKnock, p914::kNodeChassis};
const char* const kNodeName[] = {"ENGINE", "DASH", "SECURITY", "GPS", "KNOCK", "CHASSIS"};

// Centre of the two columns under the panels (GPS left, node supply right).
constexpr int32_t kColumnX = 82;

void pillStyle(lv_obj_t* pill, lv_obj_t* text, uint32_t c, const char* s) {
  setBorderColour(pill, hex(c));
  setColour(text, hex(c));
  setText(text, s);
}

// "12.6 V": white, amber with "!" on a fault, grey dashes with no reading.
void setSupply(lv_obj_t* l, const dash::ValueView& v, const char* unit) {
  char txt[24];
  const bool fault = v.tone == dash::Tone::kFault;
  std::snprintf(txt, sizeof(txt), "%s %s%s", v.text, unit, fault ? " !" : "");
  setText(l, txt);
  setColour(l, hex(fault ? colour::kAmber : v.has_value ? colour::kText : colour::kStale));
}

}  // namespace

void DiagPage::create(lv_obj_t* parent, DashUi&) {
  makeRoot(parent);
  tickRing(root);

  // Online nodes: two columns of name and pill.
  lv_obj_t* nodes = panel(root, 292, 112, 0, -116);
  label(nodes, &dash_text_18, colour::kAccent, "ONLINE NODES", 0, -39);
  for (size_t i = 0; i < kNodeRows; ++i) {
    const int32_t x = (i % 2 == 0) ? -71 : 73;
    const int32_t y = -13 + static_cast<int32_t>(i / 2) * 26;
    node_row_[i] = plain(nodes);
    lv_obj_set_size(node_row_[i], 138, 24);
    lv_obj_align(node_row_[i], LV_ALIGN_CENTER, x, y);
    lv_obj_set_style_bg_color(node_row_[i], hex(colour::kBg), 0);
    lv_obj_set_style_bg_opa(node_row_[i], LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(node_row_[i], hex(colour::kPanelBorder), 0);
    lv_obj_set_style_border_width(node_row_[i], 1, 0);
    lv_obj_set_style_radius(node_row_[i], 6, 0);
    node_name_[i] = label(node_row_[i], &dash_text_18, colour::kText, kNodeName[i]);
    lv_obj_align(node_name_[i], LV_ALIGN_LEFT_MID, 4, 0);
    node_pill_[i] = plain(node_row_[i]);
    lv_obj_set_size(node_pill_[i], 42, 20);
    lv_obj_align(node_pill_[i], LV_ALIGN_RIGHT_MID, -2, 0);
    lv_obj_set_style_radius(node_pill_[i], LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(node_pill_[i], 2, 0);
    node_pill_text_[i] = label(node_pill_[i], &dash_text_18, colour::kGreen, "ON");
  }

  // Security state and fault log, side by side.
  lv_obj_t* sec = panel(root, 142, 72, -75, -19);
  label(sec, &dash_text_18, colour::kAccent, "SECURITY", -12, -23);
  cell_.create(sec, 52, -24);
  sec_icon_.create(sec);
  lv_obj_align(sec_icon_.obj(), LV_ALIGN_CENTER, -52, 11);
  sec_value_ = label(sec, &dash_text_18, colour::kText, "NOT FITTED", 14, 11);
  lv_obj_set_style_text_align(sec_value_, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_line_space(sec_value_, -2, 0);

  lv_obj_t* faults = panel(root, 142, 72, 75, -19);
  label(faults, &dash_text_18, colour::kAccent, "FAULT LOG", 0, -23);
  fault_value_ = label(faults, &dash_text_18, colour::kGreen, "SYSTEM OK", 0, 11);

  // GPS satellites, and the 12 V feed of Nodes A, B, E and F beside them.
  label(root, &dash_text_18, colour::kAccent, "GPS SATELLITES", -kColumnX, 26);
  gps_value_ = label(root, &dash_text_18, colour::kText, "GPS --", -kColumnX, 50);
  label(root, &dash_text_18, colour::kAccent, "NODE SUPPLY", kColumnX, 26);
  supply_v_ = label(root, &dash_text_18, colour::kStale, "NOT FITTED", kColumnX, 50);
  supply_a_ = label(root, &dash_text_18, colour::kText, "", kColumnX, 76);
  SegBarConfig gb;
  gb.width = 138;
  gb.height = 12;
  gb.segments = 20;
  gb.gap = 2;
  gb.palette = Palette::kCool;
  gps_bar_.create(root, -kColumnX, 76, gb);

  // CAN counters.
  label(root, &dash_text_18, colour::kAccent, "CAN COUNTERS", 0, 106);
  static const char* const kCap[3] = {"TRANSMIT", "RECEIVE", "ERRORS"};
  for (int i = 0; i < 3; ++i) {
    const int32_t x = (i - 1) * 90;
    can_val_[i] = label(root, &dash_text_24, colour::kText, "0", x, 134);
    label(root, &dash_text_18, colour::kDim, kCap[i], x, 156);
  }

  // The way into Settings and Sensors has no button (James, 2026-12-25).
  label(root, &dash_text_18, colour::kNav, "HOLD 2 s: SENSOR SETUP", 0, 182);
}

void DiagPage::update(const dash::DashView& v) {
  char txt[64];
  for (size_t i = 0; i < kNodeRows; ++i) {
    const dash::NodeView& n = v.node[kNodeOrder[i]];
    if (!n.fitted) {
      pillStyle(node_pill_[i], node_pill_text_[i], colour::kStale, "N/A");
    } else if (n.mismatch) {
      pillStyle(node_pill_[i], node_pill_text_[i], colour::kAmber, "VER");
    } else if (n.lost) {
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
  cell_.set(v.cell_bars);
  // Long reasons ("PROTOCOL MISMATCH") take two lines.
  std::snprintf(txt, sizeof(txt), "%s", v.security_label);
  if (std::strlen(txt) > 10) {
    if (char* space = std::strrchr(txt, ' '); space != nullptr) *space = '\n';
  }
  setText(sec_value_, txt);
  uint32_t sc = colour::kLabel;
  switch (v.security.icon) {
    case dash::SecurityIcon::kArmed: sc = colour::kGreen; break;
    case dash::SecurityIcon::kImmobilized:
    case dash::SecurityIcon::kBlockPending: sc = colour::kRed; break;
    case dash::SecurityIcon::kAttention: sc = colour::kAmber; break;
    default: break;
  }
  setColour(sec_value_, hex(sc));
  // Re-aligning redraws the label, so only when the shield comes or goes.
  const int32_t sec_x = v.security.icon == dash::SecurityIcon::kHidden ? 0 : 14;
  if (lv_obj_get_style_x(sec_value_, LV_PART_MAIN) != sec_x) lv_obj_set_x(sec_value_, sec_x);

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
    setText(gps_value_, "NOT FITTED");
    setColour(gps_value_, hex(colour::kStale));
  } else if (v.sats == 0xFF) {
    std::snprintf(txt, sizeof(txt), "SATS --   %s", v.fix_text);
    setText(gps_value_, txt);
    setColour(gps_value_, hex(colour::kStale));
  } else {
    std::snprintf(txt, sizeof(txt), "SATS %u   %s", static_cast<unsigned>(v.sats), v.fix_text);
    setText(gps_value_, txt);
    setColour(gps_value_, hex(v.gps_fix ? colour::kText : colour::kAmber));
  }
  setVisible(gps_bar_.obj(), v.gps_fitted);
  gps_bar_.set(v.sats == 0xFF ? 0.0f : v.sats / 20.0f, -1.0f, v.sats != 0xFF);

  if (v.supply_v.visible || v.supply_a.visible) {
    setSupply(supply_v_, v.supply_v, "V");
    setSupply(supply_a_, v.supply_a, "A");
  } else {
    setText(supply_v_, "NOT FITTED");
    setColour(supply_v_, hex(colour::kStale));
  }
  setVisible(supply_a_, v.supply_v.visible || v.supply_a.visible);

  const uint32_t counts[3] = {v.can.tx_frames, v.can.rx_frames, v.can.errors};
  for (int i = 0; i < 3; ++i) {
    dash::formatCount(counts[i], txt, sizeof(txt));
    setText(can_val_[i], txt);
  }
  setColour(can_val_[2], hex(v.can.errors > 0 ? colour::kAmber : colour::kGreen));
}

}  // namespace detail
}  // namespace dash_ui
