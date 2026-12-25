// installed_setter.h - Node B side of the "set installed" command: when the
// driver taps Save on the Sensors screen, send the change to Node A (0x602),
// wait for its answer (0x681) and repeat the command if none comes.
//
// The command sets absolute values, so sending it again is harmless. A
// "busy" answer is retried like a lost one; any other refusal (engine
// running, not allowed, bad parameter, save failed) ends the request and is
// shown to the driver. Also remembers Node A's installed list from its 0x1F0
// sensor setup record and from every reply, so the Sensors screen opens on
// what is saved and only real changes are sent.
// See docs/node_b_ui.md "Installed sensors" and docs/can_map.md.
//
// Pure C++17, no heap, no hardware.
#pragma once

#include <stdint.h>

#include <p914_can.h>

namespace dash {

class InstalledSetter {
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

  // Channels the Sensors screen shows: all but the 5 V supply monitor, which
  // is never changed from the dash.
  static constexpr uint16_t kScreenChannels = static_cast<uint16_t>(
      ((1u << p914::sensor_channel::kCount) - 1u) &
      ~(1u << p914::sensor_channel::kSensorSupply));

  // Save on the Sensors screen: send every shown channel that differs from
  // Node A's list. Nothing differs: done at once. List not heard yet: no
  // answer, because a guess could switch installed sensors off. Returns false
  // (and changes nothing) while a request is in flight.
  bool save(uint16_t wanted, int64_t now_us);

  // Start a request. Returns false (and changes nothing) while one is in
  // flight. The first frame goes out on the next poll().
  bool start(uint16_t change_mask, uint16_t installed_bits, int64_t now_us);

  // Call every cycle. True when `out` holds a frame to send now.
  bool poll(int64_t now_us, p914::CanFrame& out);

  // Feed every received frame (replies and 0x1F0). True when this frame ended the request.
  bool onFrame(const p914::CanFrame& frame);

  State state() const { return state_; }
  // Node A's last answer (kOk until one arrives).
  p914::CmdResult result() const { return result_; }
  // Node A's installed list, from its last answer or 0x1F0 record; known() is
  // false until one was heard.
  bool known() const { return known_; }
  uint16_t installedMask() const { return installed_mask_; }
  bool busy() const { return state_ == State::kSending; }

 private:
  p914::SetInstalled req_;
  State state_ = State::kIdle;
  p914::CmdResult result_ = p914::CmdResult::kOk;
  uint16_t installed_mask_ = 0;
  bool known_ = false;
  uint8_t sends_ = 0;
  uint8_t next_token_ = 0;
  int64_t next_send_us_ = 0;
};

const char* installedSetterStateName(InstalledSetter::State s);

}  // namespace dash
