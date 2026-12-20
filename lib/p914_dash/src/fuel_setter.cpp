#include "fuel_setter.h"

namespace dash {

bool FuelSetter::start(const fuel::Blend& blend, int64_t now_us) {
  if (state_ == State::kSending || !fuel::valid(blend)) return false;
  req_ = blend;
  token_ = ++next_token_;
  state_ = State::kSending;
  result_ = p914::CmdResult::kOk;
  sends_ = 0;
  next_send_us_ = now_us;
  return true;
}

bool FuelSetter::poll(int64_t now_us, p914::CanFrame& out) {
  if (state_ != State::kSending || now_us < next_send_us_) return false;
  if (sends_ >= kMaxSends) {
    state_ = State::kNoAnswer;
    return false;
  }
  ++sends_;
  next_send_us_ = now_us + kRetryUs;
  p914::SetFuel cmd;
  cmd.fuel1_pct = req_.fuel1_pct;
  cmd.fuel1_octane = req_.fuel1_octane;
  cmd.fuel2_octane = req_.fuel2_octane;
  cmd.token = token_;
  p914::packCommand(p914::makeSetFuel(p914::kNodeDash, cmd), out);
  return true;
}

void FuelSetter::learn(uint8_t pct, uint8_t octane1, uint8_t octane2) {
  fuel::Blend b;
  b.fuel1_pct = pct;
  b.fuel1_octane = octane1;
  b.fuel2_octane = octane2;
  known_ = fuel::valid(b);  // 0xFF in any field = never set
  if (known_) saved_ = b;
}

bool FuelSetter::onFrame(const p914::CanFrame& frame) {
  p914::Fuel status;
  if (p914::decodeFuel(frame, status)) {
    if (status.state == p914::SignalState::kOk) {
      learn(status.fuel1_pct, status.fuel1_octane, status.fuel2_octane);
    } else {
      known_ = false;
    }
    return false;
  }
  p914::Reply reply;
  p914::SetFuelReply r;
  if (state_ != State::kSending || !p914::decodeReply(frame, reply) ||
      reply.to_node != p914::kNodeDash || !p914::decodeSetFuelReply(reply, r) ||
      r.token != token_) {
    return false;
  }
  result_ = r.result;
  learn(r.fuel1_pct, r.fuel1_octane, r.fuel2_octane);
  if (r.result == p914::CmdResult::kBusy) return false;  // poll() sends it again
  state_ = r.result == p914::CmdResult::kOk ? State::kDone : State::kRefused;
  return true;
}

const char* fuelSetterStateName(FuelSetter::State s) {
  switch (s) {
    case FuelSetter::State::kIdle: return "idle";
    case FuelSetter::State::kSending: return "sending";
    case FuelSetter::State::kDone: return "saved";
    case FuelSetter::State::kRefused: return "refused";
    case FuelSetter::State::kNoAnswer: return "no answer";
  }
  return "?";
}

}  // namespace dash
