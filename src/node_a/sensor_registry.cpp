#include "sensor_registry.h"

#include <esp_log.h>

static const char* TAG = "registry";

bool SensorRegistry::add(ISensor* sensor) {
  if (sensor == nullptr || count_ >= cfg::kMaxSensors) {
    ESP_LOGE(TAG, "Cannot register sensor (null or registry full)");
    return false;
  }
  entries_[count_++].sensor = sensor;
  return true;
}

size_t SensorRegistry::initAll(int64_t now_us) {
  size_t ok = 0;
  for (size_t i = 0; i < count_; ++i) {
    Entry& e = entries_[i];
    e.ready = e.sensor->init();
    e.next_due_us = now_us;  // first poll samples immediately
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

void SensorRegistry::poll(int64_t now_us, SignalStore& store) {
  for (size_t i = 0; i < count_; ++i) {
    Entry& e = entries_[i];
    if (!e.ready || now_us < e.next_due_us) continue;

    const int64_t interval_us = static_cast<int64_t>(e.sensor->pollIntervalMs()) * 1000;
    // Advance on a fixed grid to avoid drift; resync if we fell far behind.
    e.next_due_us += interval_us;
    if (e.next_due_us <= now_us) e.next_due_us = now_us + interval_us;

    switch (e.sensor->sample(now_us, store)) {
      case SensorStatus::kOk: ++stats_.samples_ok; break;
      case SensorStatus::kNotReady: ++stats_.samples_not_ready; break;
      case SensorStatus::kError: ++stats_.samples_failed; break;
    }
  }
}

uint8_t SensorRegistry::faultSummary() const {
  uint8_t f = SensorFault::kNone;
  for (size_t i = 0; i < count_; ++i) {
    const Entry& e = entries_[i];
    f |= e.ready ? e.sensor->faults() : SensorFault::kNotInitialized;
  }
  return f;
}

size_t SensorRegistry::readyCount() const {
  size_t n = 0;
  for (size_t i = 0; i < count_; ++i) {
    if (entries_[i].ready) ++n;
  }
  return n;
}
