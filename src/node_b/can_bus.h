// Node B copy of src/node_a/can_bus.h (same code, built against Node B's config.h and pins.h).
// Keep it in step with Node A until the driver moves into a shared library.
// can_bus.h - TWAI (CAN 2.0B) wrapper on the ESP-IDF esp_twai node driver:
// 500 kbit/s, optional self-test loopback, TX/RX counters and bus-off
// recovery with exponential backoff and a retry cap.
#pragma once

#include <stdint.h>

#include <p914_can.h>

namespace can_bus {

enum class State : uint8_t {
  kUninstalled,   // begin() not called or failed before the node was created
  kStopped,       // node created but not enabled
  kRunning,       // error-active
  kErrorWarning,  // TEC/REC >= 96
  kErrorPassive,  // TEC/REC >= 128
  kBusOff,        // waiting for the backoff delay before recovering
  kRecovering,    // recovery started, waiting for 128x11 recessive bits
  kFailed,        // too many consecutive bus-offs; off the bus until reboot
};

struct Counters {
  uint32_t tx_queued;       // frames accepted by the driver
  uint32_t tx_errors;       // frames rejected (no free slot, bad frame, bus-off)
  uint32_t tx_failed;       // frames not sent: driver said so and a bus error was seen
  uint32_t tx_unconfirmed;  // driver said not sent, but no bus error was seen
  uint32_t rx_frames;       // frames pulled from the RX queue
  uint32_t rx_dropped;      // frames lost because the RX queue was full
  uint32_t bus_errors;      // bus errors (bit/stuff/form/ACK/arbitration)
  uint32_t bus_off_events;  // times the controller entered bus-off
  uint32_t recoveries;      // completed bus-off recoveries
  uint32_t tec;             // transmit error counter
  uint32_t rec;             // receive error counter
  State state;
};

// Create, configure and enable the node. Returns false on any driver error.
bool begin();

// Queue a frame for transmission (waits at most cfg::kCanTxTimeoutMs).
bool transmit(const p914::CanFrame& frame);

// Wait up to `timeout_ms` for a received frame.
bool receive(p914::CanFrame& out, uint32_t timeout_ms);

// Log state changes and run the bus-off recovery policy.
// Call periodically from one health task.
void service();

// Snapshot of counters and driver status.
Counters counters();

const char* stateName(State s);

}  // namespace can_bus
