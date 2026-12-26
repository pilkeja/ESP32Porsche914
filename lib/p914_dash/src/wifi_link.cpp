#include "wifi_link.h"

#include <stdio.h>

namespace dash {

void WifiLink::set(bool on, int64_t now_us) {
  want_on_ = on;
  sending_ = true;
  no_answer_ = false;
  result_ = p914::CmdResult::kOk;
  sends_ = 0;
  switch_token_ = ++token_;
  next_send_us_ = now_us;
}

void WifiLink::send(p914::WifiAction action, p914::CanFrame& out) {
  p914::GarageWifi cmd;
  cmd.action = action;
  cmd.token = action == p914::WifiAction::kQuery ? ++token_ : switch_token_;
  p914::packCommand(p914::makeGarageWifi(p914::kNodeDash, cmd), out);
}

bool WifiLink::poll(int64_t now_us, bool watching, p914::CanFrame& out) {
  if (sending_) {
    if (now_us < next_send_us_) return false;
    if (sends_ >= kMaxSends) {
      sending_ = false;
      no_answer_ = true;
      return false;
    }
    ++sends_;
    next_send_us_ = now_us + kRetryUs;
    send(want_on_ ? p914::WifiAction::kOn : p914::WifiAction::kOff, out);
    return true;
  }
  if (!watching || now_us < next_query_us_) return false;
  next_query_us_ = now_us + kQueryUs;
  send(p914::WifiAction::kQuery, out);
  return true;
}

void WifiLink::onFrame(const p914::CanFrame& frame, int64_t now_us) {
  p914::NodeHealth health;
  if (p914::decodeNodeHealth(frame, health)) {
    wifi_ = health.wifi;
    seen_ = true;
    seen_us_ = now_us;
    return;
  }
  p914::Reply reply;
  p914::GarageWifiReply r;
  if (!p914::decodeReply(frame, reply) || reply.to_node != p914::kNodeDash ||
      !p914::decodeGarageWifiReply(reply, r)) {
    return;
  }
  wifi_ = r.wifi;
  suffix_ = r.ssid_suffix;
  has_suffix_ = true;
  seen_ = true;
  seen_us_ = now_us;
  no_answer_ = false;
  if (sending_ && r.token == switch_token_) {
    sending_ = false;
    result_ = r.result;
  }
}

WifiIcon WifiLink::icon(int64_t now_us) const {
  if (!seen_ || now_us - seen_us_ >= kIconStaleUs) return WifiIcon::kHidden;
  switch (state()) {
    case p914::WifiState::kOff: return WifiIcon::kHidden;
    case p914::WifiState::kWaiting: return WifiIcon::kWaiting;
    case p914::WifiState::kOn: return WifiIcon::kOn;
    case p914::WifiState::kConnected:
    case p914::WifiState::kUpdating: return WifiIcon::kConnected;
  }
  return WifiIcon::kHidden;  // a state this version does not know
}

namespace {

const char* waitingText(p914::WifiReason r) {
  switch (r) {
    case p914::WifiReason::kKeyOn: return "TURN THE IGNITION OFF";
    case p914::WifiReason::kEngineTurning: return "STOP THE ENGINE";
    case p914::WifiReason::kMoving: return "THE CAR IS MOVING";
    default: return "STARTS IN A FEW SECONDS";
  }
}

const char* offText(p914::WifiReason r) {
  switch (r) {
    case p914::WifiReason::kBoardFailed: return "ENGINE NODE FAILED ITS CHECK";
    case p914::WifiReason::kNoPasswords: return "SET THE PASSWORDS OVER USB";
    case p914::WifiReason::kIgnitionNotFitted: return "NO IGNITION SENSE FITTED";
    case p914::WifiReason::kRpmNotInstalled: return "SWITCH RPM ON IN SENSORS";
    case p914::WifiReason::kKeyOn: return "CLOSED: IGNITION ON";
    case p914::WifiReason::kEngineTurning: return "CLOSED: ENGINE TURNING";
    case p914::WifiReason::kMoving: return "CLOSED: CAR MOVING";
    case p914::WifiReason::kRequestExpired: return "GAVE UP AFTER 10 MIN";
    case p914::WifiReason::kIdleTimeout: return "CLOSED: NOBODY JOINED";
    case p914::WifiReason::kMaxTime: return "CLOSED AFTER 60 MIN";
    default: return "FOR LOGS AND UPDATES, PARKED";
  }
}

}  // namespace

WifiView wifiView(const WifiLink& link, int64_t now_us) {
  WifiView v;
  v.on = link.switchedOn();
  if (link.sending()) {
    v.headline = v.on ? "SWITCHING ON" : "SWITCHING OFF";
    return v;
  }
  if (link.noAnswer() || !link.known(now_us)) {
    v.on = false;
    v.tone = WifiTone::kWarning;
    v.headline = "NO ANSWER";
    v.detail = "ENGINE NODE NOT HEARD";
    return v;
  }
  if (link.state() == p914::WifiState::kOff && link.refused()) {
    v.tone = WifiTone::kWarning;
    v.headline = "NOT SWITCHED ON";
    v.detail = link.result() == p914::CmdResult::kEngineRunning ? "STOP THE ENGINE FIRST"
                                                                : "ENGINE NODE REFUSED IT";
    return v;
  }
  switch (link.state()) {
    case p914::WifiState::kOff:
      v.headline = "WI-FI OFF";
      v.detail = offText(link.reason());
      return v;
    case p914::WifiState::kWaiting:
      v.tone = WifiTone::kWarning;
      v.headline = "WAITING";
      v.detail = waitingText(link.reason());
      return v;
    case p914::WifiState::kOn:
      v.headline = "WI-FI ON";
      v.detail = "JOIN IT, THEN OPEN 192.168.4.1";
      break;
    case p914::WifiState::kConnected:
      v.headline = "DEVICE CONNECTED";
      v.detail = "OPEN 192.168.4.1";
      break;
    case p914::WifiState::kUpdating:
      v.headline = "UPDATING";
      v.detail = "KEEP THE POWER ON";
      break;
    default:
      v.headline = "WI-FI ON";
      break;
  }
  v.tone = WifiTone::kGood;
  if (link.hasSuffix()) snprintf(v.network, sizeof(v.network), "P914-%04X", link.ssidSuffix());
  return v;
}

}  // namespace dash
