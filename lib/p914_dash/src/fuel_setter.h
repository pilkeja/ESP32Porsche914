// fuel_setter.h - Node B side of the "set fuel" command: when the driver taps
// Save on the Fuel screen, send the blend to Node A (0x602, command 2), wait
// for its answer (0x681) and repeat the command if none comes. Also remembers
// the blend Node A reports in its 0x107 frames, so the Fuel screen opens on
// what is saved.
//
// The command sets absolute values, so sending it again is harmless. A
// "busy" answer is retried like a lost one; any other refusal (engine
// running, not allowed, bad parameter, save failed) ends the request and is
// shown to the driver. Same behaviour as InstalledSetter.
// See docs/node_b_ui.md "Fuel blend" and docs/can_map.md.
//
// Pure C++17, no heap, no hardware.
#pragma once

#include <stdint.h>

#include <fuel_blend.h>
#include <p914_can.h>

namespace dash {

class FuelSetter {
 public:
  enum class State : uint8_t {
    kIdle,      // nothing sent yet
    kSending,   // waiting for Node A's answer
    kDone,      // Node A saved it
    kRefused,   // Node A answered with a refusal: see result()
    kNoAnswer,  // no usable answer after kMaxSends tries
  };

  static constexpr int64_t kRetryUs = 500000;  // resend after 0.5 s without an answer
  static constexpr uint8_t kMaxSends = 4;      // then give up: "Engine node did not answer"

  // Start a request. Returns false (and changes nothing) while one is in
  // flight or when the blend is not valid. The first frame goes out on the
  // next poll().
  bool start(const fuel::Blend& blend, int64_t now_us);

  // Call every cycle. True when `out` holds a frame to send now.
  bool poll(int64_t now_us, p914::CanFrame& out);

  // Feed every received frame (replies and 0x107). True when this frame
  // ended the request.
  bool onFrame(const p914::CanFrame& frame);

  State state() const { return state_; }
  // Node A's last answer (kOk until one arrives).
  p914::CmdResult result() const { return result_; }
  bool busy() const { return state_ == State::kSending; }

  // The blend Node A last reported (reply or 0x107). known() is false while
  // none was heard, or Node A says none was ever set.
  bool known() const { return known_; }
  const fuel::Blend& saved() const { return saved_; }

 private:
  void learn(uint8_t pct, uint8_t octane1, uint8_t octane2);

  fuel::Blend req_;
  fuel::Blend saved_;
  bool known_ = false;
  State state_ = State::kIdle;
  p914::CmdResult result_ = p914::CmdResult::kOk;
  uint8_t sends_ = 0;
  uint8_t next_token_ = 0;
  uint8_t token_ = 0;
  int64_t next_send_us_ = 0;
};

const char* fuelSetterStateName(FuelSetter::State s);

}  // namespace dash
