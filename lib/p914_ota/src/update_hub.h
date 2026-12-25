// update_hub.h - Node A as the update hub: how the offer of a firmware file to
// Node B or Node E is going (docs/wifi_service.md "Updating Node B and Node
// E"). Repeats the CAN offer until the node answers, follows its status
// replies and gives up when it goes quiet.
//
// No Arduino or ESP-IDF headers: built and unit tested on the native
// platform. Times are milliseconds from a free-running counter (wrap-safe).
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <p914_can.h>

namespace ota {

// The image record name of a node that takes updates, nullptr for the others.
const char* imageNameOf(uint8_t node);

class UpdateHub {
 public:
  static constexpr uint32_t kRepeatMs = 1000;       // offer again without an answer
  static constexpr uint32_t kAnswerMs = 10000;      // no answer at all: give up
  static constexpr uint32_t kQuietMs = 30000;       // no word during the download
  static constexpr uint32_t kReportBackMs = 180000; // after its restart

  enum class State : uint8_t {
    kIdle,
    kOffering,    // waiting for the node's first answer
    kRunning,     // joining or downloading
    kRestarting,  // installed; waiting to hear that it was kept
    kDone,        // kept
    kFailed,      // the node said why (fail()), or it rolled back
    kNoAnswer,
    kWentQuiet,
    kStopped,     // the garage session ended first
  };

  void offer(uint8_t node, uint32_t image_bytes, uint16_t ssid_suffix, uint32_t now_ms);
  // The garage session is over: an offer or download cannot go on.
  void stop();
  // Call every cycle. True when `out` holds an offer to send now.
  bool poll(uint32_t now_ms, p914::CanFrame& out);
  void onFrame(const p914::CanFrame& frame, uint32_t now_ms);

  // The node may join the hotspot and fetch the file.
  bool active() const { return state_ == State::kOffering || state_ == State::kRunning; }
  State state() const { return state_; }
  uint8_t node() const { return offer_.target; }
  // One plain sentence for the web page and the console.
  void describe(char* out, size_t cap) const;

 private:
  State state_ = State::kIdle;
  p914::UpdateOffer offer_;
  p914::UpdateStatus last_;
  uint32_t since_ms_ = 0;      // offered, or last heard
  uint32_t next_send_ms_ = 0;
};

const char* updateFailName(p914::UpdateFail f);

}  // namespace ota
