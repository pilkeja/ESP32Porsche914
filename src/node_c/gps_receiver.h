// gps_receiver.h - Node C driver for the BN-220 GPS on UART2 (GPIO 19 RX,
// GPIO 32 TX). One task reads the UART every 10 ms, feeds lib/p914_gps
// (parser + link state machine), sends the UBX setup when the link asks for
// it, and keeps the latest solution. Other tasks read a snapshot.
//
// Design: docs/node_c.md, "GPS driver".
#pragma once

#include <stdint.h>

#include <gps.h>

namespace gps_receiver {

struct Snapshot {
  gps::NavPvt pvt;              // last solution (valid only if has_pvt)
  bool has_pvt = false;
  uint32_t pvt_age_ms = 0;      // since the last NAV-PVT arrived
  gps::LinkState link = gps::LinkState::kProbeFast;
  bool faulty = false;          // no GPS or setup failed
  uint32_t baud = 0;
  uint32_t setups = 0;
  uint32_t losses = 0;
  uint32_t checksum_errors = 0;
};

// Open UART2 (RX buffer allocated here, once) and start the GPS task.
bool begin();

// Copy of the current state (safe from any task).
Snapshot snapshot();

}  // namespace gps_receiver
