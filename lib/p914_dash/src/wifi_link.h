// wifi_link.h - Node B side of the garage Wi-Fi switch: asks Node A to turn
// its Wi-Fi on or off (0x602, command 3), waits for the answer (0x681) and
// repeats the command if none comes. While the Wi-Fi screen is open it also
// asks once a second how things stand, so the screen follows the session
// without waiting for Node A's slow diagnostics frame (0x1F0).
// See docs/node_b_ui.md "Garage Wi-Fi" and docs/can_map.md.
//
// Pure C++17, no heap, no hardware.
#pragma once

#include <stdint.h>

#include <p914_can.h>

namespace dash {

// Small Wi-Fi symbol beside the security shield, on every screen.
enum class WifiIcon : uint8_t {
  kHidden,     // radio off, or Node A not heard
  kWaiting,    // asked for, waiting for the ignition or engine: amber
  kOn,         // open, nobody connected: white
  kConnected,  // a phone or PC is connected, or an update is running: green
};

class WifiLink {
 public:
  static constexpr int64_t kRetryUs = 500000;   // resend a switch after 0.5 s without an answer
  static constexpr uint8_t kMaxSends = 4;       // then give up
  static constexpr int64_t kQueryUs = 1000000;  // how often the open screen asks
  static constexpr int64_t kStaleUs = 5000000;  // no news this long: state unknown
  // The icon lives on Node A's own report (0x1F0, every 4 s) alone: 3 missed.
  static constexpr int64_t kIconStaleUs = 12000000;

  // The driver flipped the switch. A newer flip replaces one still in flight.
  void set(bool on, int64_t now_us);

  // Call every cycle; `watching` = the Wi-Fi screen is open. True when `out`
  // holds a frame to send now.
  bool poll(int64_t now_us, bool watching, p914::CanFrame& out);

  // Feed every received frame (replies and 0x1F0 node health).
  void onFrame(const p914::CanFrame& frame, int64_t now_us);

  // Node A has been heard from within kStaleUs. The rest is only meaningful then.
  bool known(int64_t now_us) const { return seen_ && now_us - seen_us_ < kStaleUs; }
  WifiIcon icon(int64_t now_us) const;
  p914::WifiState state() const { return p914::wifiStateOf(wifi_); }
  p914::WifiReason reason() const { return p914::wifiReasonOf(wifi_); }
  // Four hex digits of the hotspot name, valid once a reply arrived.
  bool hasSuffix() const { return has_suffix_; }
  uint16_t ssidSuffix() const { return suffix_; }

  bool sending() const { return sending_; }
  // The last switch got no answer / was refused (with result()).
  bool noAnswer() const { return no_answer_; }
  bool refused() const { return result_ != p914::CmdResult::kOk; }
  p914::CmdResult result() const { return result_; }
  // Where the switch stands: the driver's wish while it is on its way, then
  // what Node A says.
  bool switchedOn() const {
    return sending_ ? want_on_ : state() != p914::WifiState::kOff;
  }

 private:
  void send(p914::WifiAction action, p914::CanFrame& out);

  bool seen_ = false;
  int64_t seen_us_ = 0;
  uint8_t wifi_ = 0;
  bool has_suffix_ = false;
  uint16_t suffix_ = 0;
  bool sending_ = false;
  bool want_on_ = false;
  bool no_answer_ = false;
  p914::CmdResult result_ = p914::CmdResult::kOk;
  uint8_t sends_ = 0;
  uint8_t token_ = 0;
  uint8_t switch_token_ = 0;
  int64_t next_send_us_ = 0;
  int64_t next_query_us_ = 0;
};

// What the Wi-Fi screen says.
enum class WifiTone : uint8_t { kPlain, kGood, kWarning };

struct WifiView {
  bool on = false;             // switch position
  WifiTone tone = WifiTone::kPlain;
  const char* headline = "";   // "WI-FI ON"
  const char* detail = "";     // what to do, or why it is off
  char network[10] = {};       // "P914-A1B2", empty while there is nothing to join
};

WifiView wifiView(const WifiLink& link, int64_t now_us);

}  // namespace dash
