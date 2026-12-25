#include "installed_setter.h"

namespace dash {

bool InstalledSetter::save(uint16_t wanted, int64_t now_us) {
  if (state_ == State::kSending) return false;
  if (!known_) {
    state_ = State::kNoAnswer;
    return true;
  }
  const uint16_t change = static_cast<uint16_t>((wanted ^ installed_mask_) & kScreenChannels);
  if (change == 0) {
    result_ = p914::CmdResult::kOk;
    state_ = State::kDone;
    return true;
  }
  return start(change, wanted, now_us);
}

bool InstalledSetter::start(uint16_t change_mask, uint16_t installed_bits, int64_t now_us) {
  if (state_ == State::kSending) return false;
  req_.change_mask = change_mask;
  req_.installed_bits = static_cast<uint16_t>(installed_bits & change_mask);
  req_.token = ++next_token_;
  state_ = State::kSending;
  result_ = p914::CmdResult::kOk;
  sends_ = 0;
  next_send_us_ = now_us;
  return true;
}

bool InstalledSetter::poll(int64_t now_us, p914::CanFrame& out) {
  if (state_ != State::kSending || now_us < next_send_us_) return false;
  if (sends_ >= kMaxSends) {
    state_ = State::kNoAnswer;
    return false;
  }
  ++sends_;
  next_send_us_ = now_us + kRetryUs;
  p914::packCommand(p914::makeSetInstalled(p914::kNodeDash, req_), out);
  return true;
}

bool InstalledSetter::onFrame(const p914::CanFrame& frame) {
  p914::SensorSetup setup;
  if (p914::decodeSensorSetup(frame, setup)) {
    installed_mask_ = setup.installed_mask;
    known_ = true;
    return false;
  }
  if (state_ != State::kSending) return false;
  p914::Reply reply;
  p914::SetInstalledReply r;
  if (!p914::decodeReply(frame, reply) || reply.to_node != p914::kNodeDash ||
      !p914::decodeSetInstalledReply(reply, r) || r.token != req_.token) {
    return false;
  }
  result_ = r.result;
  installed_mask_ = r.installed_mask;
  known_ = true;
  if (r.result == p914::CmdResult::kBusy) return false;  // poll() sends it again
  state_ = r.result == p914::CmdResult::kOk ? State::kDone : State::kRefused;
  return true;
}

const char* installedSetterStateName(InstalledSetter::State s) {
  switch (s) {
    case InstalledSetter::State::kIdle: return "idle";
    case InstalledSetter::State::kSending: return "sending";
    case InstalledSetter::State::kDone: return "saved";
    case InstalledSetter::State::kRefused: return "refused";
    case InstalledSetter::State::kNoAnswer: return "no answer";
  }
  return "?";
}

}  // namespace dash
