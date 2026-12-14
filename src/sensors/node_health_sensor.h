// node_health_sensor.h - Node health source: uptime, node state, reset
// reason, boot counter, free heap and free PSRAM, written as signals.
//
// The frame table packs these into the heartbeat (0x701) and the 0x1F0
// node-health diagnostics frame (index 0xFF).
#pragma once

#include "../sensor_registry.h"
#include "../sensor_types.h"

class NodeHealthSensor final : public ISensor {
 public:
  // `registry` supplies the node-wide fault summary; `reset_reason` and
  // `boot_count` are read once at boot.
  NodeHealthSensor(const SensorRegistry& registry, uint8_t reset_reason, uint32_t boot_count)
      : registry_(registry), reset_reason_(reset_reason), boot_count_(boot_count) {}

  const char* name() const override { return "node_health"; }
  bool init() override { return true; }
  uint32_t pollIntervalMs() const override;
  SensorStatus sample(int64_t now_us, SignalStore& store) override;
  uint8_t faults() const override { return SensorFault::kNone; }

 private:
  const SensorRegistry& registry_;
  const uint8_t reset_reason_;
  const uint32_t boot_count_;
};
