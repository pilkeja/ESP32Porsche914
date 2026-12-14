// can_bus.h - TWAI (CAN 2.0B) wrapper: 500 kbit/s, self-test loopback mode,
// TX/RX counters and automatic bus-off recovery.
#pragma once

#include <stdint.h>

#include "sensor_types.h"

namespace can_bus {

enum class State : uint8_t { kStopped, kRunning, kBusOff, kRecovering, kUninstalled };

struct Counters {
  uint32_t tx_queued;      // frames accepted by twai_transmit()
  uint32_t tx_errors;      // twai_transmit() rejected (queue full/bad state)
  uint32_t rx_frames;      // frames pulled from the RX queue
  uint32_t bus_off_events; // times the controller entered bus-off
  uint32_t recoveries;     // successful bus-off recoveries
  // Snapshot of hardware/driver status:
  uint32_t hw_tx_failed;
  uint32_t hw_rx_missed;
  uint32_t hw_rx_overrun;
  uint32_t hw_bus_errors;
  uint32_t tec;  // transmit error counter
  uint32_t rec;  // receive error counter
  State state;
};

// Install and start the driver. Returns false on any driver error.
bool begin();

// Queue a frame for transmission (non-blocking beyond cfg::kCanTxTimeoutMs).
bool transmit(const CanFrame& frame);

// Wait up to `timeout_ms` for a received frame.
bool receive(CanFrame& out, uint32_t timeout_ms);

// Read pending driver alerts (non-blocking) and handle bus-off recovery.
// Call periodically from a health task.
void service();

// Thread-safe snapshot of counters and driver status.
Counters counters();

const char* stateName(State s);

}  // namespace can_bus
