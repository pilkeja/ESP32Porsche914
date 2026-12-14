#include "heartbeat_sensor.h"

#include <esp_heap_caps.h>
#include <esp_timer.h>

#include "../config.h"

namespace {
uint16_t toKiBSat(uint32_t bytes) {
  const uint32_t kib = bytes / 1024u;
  return kib > 0xFFFFu ? 0xFFFFu : static_cast<uint16_t>(kib);
}
}  // namespace

bool HeartbeatSensor::init() {
  data_ = HeartbeatTelemetry{};
  data_.hdr.flags = SensorFlags::kNone;  // initialized, no reading yet
  return true;
}

SensorStatus HeartbeatSensor::read() {
  const int64_t now_us = esp_timer_get_time();
  data_.hdr.timestamp_ms = static_cast<uint32_t>(now_us / 1000);
  data_.hdr.sequence++;
  data_.uptime_s = static_cast<uint32_t>(now_us / 1000000);
  data_.free_heap_bytes = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  data_.free_psram_bytes = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  data_.hdr.flags = SensorFlags::kValid;
  return SensorStatus::kOk;
}

bool HeartbeatSensor::packCanFrame(CanFrame& out) const {
  if (!(data_.hdr.flags & SensorFlags::kValid)) return false;
  out = CanFrame{};
  out.id = cfg::kCanIdHeartbeat;
  out.dlc = 8;
  canpack::putU32(&out.data[0], data_.uptime_s);
  canpack::putU16(&out.data[4], toKiBSat(data_.free_heap_bytes));
  canpack::putU16(&out.data[6], toKiBSat(data_.free_psram_bytes));
  return true;
}

uint32_t HeartbeatSensor::pollIntervalMs() const { return cfg::kHeartbeatIntervalMs; }

bool HeartbeatSensor::decode(const CanFrame& frame, uint32_t& uptime_s, uint32_t& heap_kib,
                             uint32_t& psram_kib) {
  if (frame.id != cfg::kCanIdHeartbeat || frame.dlc != 8 || frame.extended) return false;
  uptime_s = canpack::getU32(&frame.data[0]);
  heap_kib = canpack::getU16(&frame.data[4]);
  psram_kib = canpack::getU16(&frame.data[6]);
  return true;
}
