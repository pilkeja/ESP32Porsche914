// heartbeat_sensor.h - Dummy "sensor" that reports node health over CAN.
//
// CAN frame (ID cfg::kCanIdHeartbeat, DLC 8, little-endian):
//   [0..3] uptime, seconds          (uint32)
//   [4..5] free internal heap, KiB  (uint16, saturates at 65535)
//   [6..7] free PSRAM, KiB          (uint16, saturates at 65535)
#pragma once

#include "../sensor_types.h"

class HeartbeatSensor final : public ISensor {
 public:
  const char* name() const override { return "heartbeat"; }
  bool init() override;
  SensorStatus read() override;
  bool packCanFrame(CanFrame& out) const override;
  uint32_t pollIntervalMs() const override;
  uint8_t flags() const override { return data_.hdr.flags; }

  const HeartbeatTelemetry& data() const { return data_; }

  // Decode a heartbeat frame (used by the RX logger).
  static bool decode(const CanFrame& frame, uint32_t& uptime_s, uint32_t& heap_kib,
                     uint32_t& psram_kib);

 private:
  HeartbeatTelemetry data_;
};
