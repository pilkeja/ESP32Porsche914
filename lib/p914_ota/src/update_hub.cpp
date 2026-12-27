#include "update_hub.h"

#include <stdio.h>

namespace ota {

const char* imageNameOf(uint8_t node) {
  switch (node) {
    case p914::kNodeDash: return "p914-node-b";
    case p914::kNodeKnock: return "p914-node-e";
    default: return nullptr;
  }
}

void UpdateHub::offer(uint8_t node, uint32_t image_bytes, uint16_t ssid_suffix, uint32_t now_ms) {
  offer_.target = node;
  offer_.image_bytes = image_bytes;
  offer_.ssid_suffix = ssid_suffix;
  last_ = p914::UpdateStatus{};
  state_ = State::kOffering;
  since_ms_ = now_ms;
  next_send_ms_ = now_ms;
}

void UpdateHub::stop() {
  if (active()) state_ = State::kStopped;
}

bool UpdateHub::poll(uint32_t now_ms, p914::CanFrame& out) {
  const uint32_t quiet = now_ms - since_ms_;
  switch (state_) {
    case State::kOffering:
      if (quiet >= kAnswerMs) {
        state_ = State::kNoAnswer;
        return false;
      }
      if (static_cast<int32_t>(now_ms - next_send_ms_) < 0) return false;
      next_send_ms_ = now_ms + kRepeatMs;
      p914::packCommand(p914::makeUpdateOffer(offer_), out);
      return true;
    case State::kRunning:
      if (quiet >= kQuietMs) state_ = State::kWentQuiet;
      return false;
    case State::kRestarting:
      if (quiet >= kReportBackMs) state_ = State::kWentQuiet;
      return false;
    default:
      return false;
  }
}

void UpdateHub::onFrame(const p914::CanFrame& frame, uint32_t now_ms) {
  if (!active() && state_ != State::kRestarting) return;
  p914::Reply reply;
  p914::UpdateStatus s;
  if (!p914::decodeReply(frame, reply) || reply.sender != offer_.target ||
      !p914::decodeUpdateStatus(reply, s)) {
    return;
  }
  const bool restarted = state_ == State::kRestarting;
  switch (s.stage) {
    case p914::UpdateStage::kJoining:
    case p914::UpdateStage::kDownloading:
      if (restarted) return;
      state_ = State::kRunning;
      break;
    case p914::UpdateStage::kRestarting:
      state_ = State::kRestarting;
      break;
    // News from after a restart: only about this update if it got that far.
    // (A node says "rolled back" at every start until its next update.)
    case p914::UpdateStage::kKept:
      if (!restarted) return;
      state_ = State::kDone;
      break;
    case p914::UpdateStage::kRolledBack:
      if (!restarted) return;
      state_ = State::kFailed;
      break;
    case p914::UpdateStage::kFailed:
      state_ = State::kFailed;
      break;
    default:
      return;
  }
  last_ = s;
  since_ms_ = now_ms;
}

void UpdateHub::describe(char* out, size_t cap) const {
  const char* who = offer_.target == p914::kNodeDash ? "The dash" : "The knock node";
  switch (state_) {
    case State::kIdle: snprintf(out, cap, "%s", ""); return;
    case State::kOffering: snprintf(out, cap, "%s: waiting for it to answer.", who); return;
    case State::kRunning:
      if (last_.stage == p914::UpdateStage::kDownloading) {
        snprintf(out, cap, "%s is copying the update: %u%%.", who, static_cast<unsigned>(last_.percent));
      } else {
        snprintf(out, cap, "%s is joining the car's Wi-Fi.", who);
      }
      return;
    case State::kRestarting:
      snprintf(out, cap, "%s has the update and is restarting. It is finished once it has run for a minute.", who);
      return;
    case State::kDone: snprintf(out, cap, "Done. %s is running the new firmware.", who); return;
    case State::kFailed:
      if (last_.stage == p914::UpdateStage::kRolledBack) {
        snprintf(out, cap, "%s went back to its old firmware, because the new one did not run cleanly.", who);
      } else {
        snprintf(out, cap, "%s was not updated: %s.", who, updateFailName(last_.fail));
      }
      return;
    case State::kNoAnswer: snprintf(out, cap, "%s did not answer, so it was not updated. Check that it has power and is connected to the CAN bus.", who); return;
    case State::kWentQuiet: snprintf(out, cap, "%s stopped answering during the update. Check whether it started normally, then try again.", who); return;
    case State::kStopped: snprintf(out, cap, "%s was not updated, because Wi-Fi turned off first.", who); return;
  }
  snprintf(out, cap, "%s", "?");
}

const char* updateFailName(p914::UpdateFail f) {
  switch (f) {
    case p914::UpdateFail::kNone: return "it gave no reason";
    case p914::UpdateFail::kBoardFailed: return "its startup check failed";
    case p914::UpdateFail::kEngine: return "it sees the engine turning or the car moving";
    case p914::UpdateFail::kNoPassword: return "it doesn't have the Wi-Fi password yet. Connect it by USB and type wifi pass set";
    case p914::UpdateFail::kNoKey: return "its firmware doesn't know your signing key yet. Upload to it once with the USB cable";
    case p914::UpdateFail::kJoin: return "it could not join the car's Wi-Fi. It needs the same Wi-Fi password as the engine node";
    case p914::UpdateFail::kDownload: return "the copy stopped partway. Try again";
    case p914::UpdateFail::kWrongFile: return "the file is for a different board";
    case p914::UpdateFail::kNotNewer: return "it already runs this build or a newer one. Build again, then choose the new file";
    case p914::UpdateFail::kBadSignature: return "the file is not signed with your key";
    case p914::UpdateFail::kFlash: return "it could not write the new firmware";
  }
  return "unknown reason";
}

}  // namespace ota
