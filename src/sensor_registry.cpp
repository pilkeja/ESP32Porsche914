#include "sensor_registry.h"

#include <esp_log.h>
#include <esp_timer.h>

static const char* TAG = "registry";

bool SensorRegistry::add(ISensor* sensor) {
  if (sensor == nullptr || count_ >= cfg::kMaxSensors) {
    ESP_LOGE(TAG, "Cannot register sensor (null or registry full)");
    return false;
  }
  entries_[count_++].sensor = sensor;
  return true;
}

size_t SensorRegistry::initAll() {
  size_t ok = 0;
  const int64_t now_us = esp_timer_get_time();
  for (size_t i = 0; i < count_; ++i) {
    Entry& e = entries_[i];
    e.ready = e.sensor->init();
    e.next_due_us = now_us;  // first poll runs immediately
    if (e.ready) {
      ++ok;
      ESP_LOGI(TAG, "Sensor '%s' initialized (every %lu ms)", e.sensor->name(),
               static_cast<unsigned long>(e.sensor->pollIntervalMs()));
    } else {
      ESP_LOGE(TAG, "Sensor '%s' init FAILED - skipped", e.sensor->name());
    }
  }
  return ok;
}

void SensorRegistry::poll(int64_t now_us, FrameSink sink) {
  for (size_t i = 0; i < count_; ++i) {
    Entry& e = entries_[i];
    if (!e.ready || now_us < e.next_due_us) continue;

    const int64_t interval_us =
        static_cast<int64_t>(e.sensor->pollIntervalMs()) * 1000;
    // Advance on a fixed grid to avoid drift; resync if we fell far behind.
    e.next_due_us += interval_us;
    if (e.next_due_us <= now_us) e.next_due_us = now_us + interval_us;

    const SensorStatus st = e.sensor->read();
    if (st == SensorStatus::kNotReady) continue;
    if (st == SensorStatus::kOk) {
      ++stats_.reads_ok;
    } else {
      ++stats_.reads_failed;  // still publish so flags reach the bus
    }

    CanFrame frame;
    if (!e.sensor->packCanFrame(frame)) continue;
    if (sink != nullptr && sink(frame)) {
      ++stats_.frames_sent;
    } else {
      ++stats_.frames_dropped;
    }
  }
}
