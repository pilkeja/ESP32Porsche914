// security.h - Node B security indicator (small shield icon).
//
// Shows at a glance whether the immobilizer on Node C is armed and working.
// Derived only from Node C's heartbeat (0x703) and 0x301 immobilizer_state;
// the dash never sends anything that can affect the engine.
// See docs/node_b_ui.md "Security indicator".
//
// Pure C++17, no heap, no hardware.
#pragma once

#include <stdint.h>

#include "dash_store.h"

namespace dash {

enum class SecurityIcon : uint8_t {
  kHidden,       // Node C not fitted: no icon at all
  kWaiting,      // Node C starting up or not heard yet: dim grey shield
  kArmed,        // armed, Node C healthy, cellular link up: green shield with tick
  kDisarmed,     // security switched off: grey outline shield
  kImmobilized,  // restart blocked now: red shield with lock
  kBlockPending, // block accepted, starts at the next safe key-on: red lock with "!"
  kAttention,    // security not confirmed working: amber shield with "!"
};

// Why the icon is amber (kAttention); kNone for every other icon.
enum class SecurityIssue : uint8_t {
  kNone,
  kNodeLost,          // no heartbeat from Node C
  kNodeFault,         // Node C reports fault or degraded
  kProtocolMismatch,  // Node C speaks another protocol version
  kNoStatus,          // no fresh 0x301 from Node C
  kImmobilizerFault,  // immobilizer self-check failed or state unknown
  kNoLink,            // armed, but the cellular link is down
};

struct SecurityStatus {
  SecurityIcon icon = SecurityIcon::kHidden;
  SecurityIssue issue = SecurityIssue::kNone;
};

SecurityStatus securityStatus(const DashStore& store, int64_t now_us);

// Short label for the diagnostics screen, e.g. "ARMED", "NO LINK".
const char* securityLabel(const SecurityStatus& s);

// Cellular signal of Node C for the Diagnostics screen, from its heartbeat:
// 0 no network, 1-4 bars, kCellUnknown when there is nothing to show.
constexpr uint8_t kCellUnknown = 0xFF;
uint8_t cellBars(const DashStore& store, int64_t now_us);

}  // namespace dash
