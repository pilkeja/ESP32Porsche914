// node_health_sensor.h - Node health source: uptime, node state, reset
// reason, boot counter, free heap, free PSRAM, SD logger state and the
// boot-time board check, written as signals.
//
// The frame table packs these into the heartbeat (0x701) and the 0x1F0
// diagnostics frame (index 0xFF node health, index 0xFE board check).
//
// Node state: board check failed -> fault (live operation blocked); a board
// check warning, any sensor fault or an SD logger error -> degraded; otherwise
// running. (No card at all is reported as logger "not fitted", not degraded.)
#pragma once

#include <p914_can.h>

#include "../sensor_registry.h"
#include "../sensor_types.h"

class NodeHealthSensor final : public ISensor {
 public:
  // `registry` supplies the node-wide fault summary; `reset_reason`,
  // `boot_count` and `board` (the boot-time board check) are read once at boot.
  NodeHealthSensor(const SensorRegistry& registry, uint8_t reset_reason, uint32_t boot_count,
                   const p914::BoardCheck& board)
      : registry_(registry), reset_reason_(reset_reason), boot_count_(boot_count), board_(board) {}

  const char* name() const override { return "node_health"; }
  bool init() override { return true; }
  uint32_t pollIntervalMs() const override;
  SensorStatus sample(int64_t now_us, SignalStore& store) override;
  uint8_t faults() const override { return SensorFault::kNone; }

 private:
  const SensorRegistry& registry_;
  const uint8_t reset_reason_;
  const uint32_t boot_count_;
  const p914::BoardCheck board_;
};
