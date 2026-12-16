// sensor_registry.h - Fixed-capacity registry that initializes and schedules
// ISensor instances; each sensor writes its signals to the SignalStore.
//
// Not thread-safe by design: register sensors during setup, then call poll()
// from exactly one task (the sensor task).
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "config.h"
#include "sensor_types.h"
#include "signal_store.h"

class SensorRegistry {
 public:
  struct Stats {
    uint32_t samples_ok = 0;
    uint32_t samples_failed = 0;
    uint32_t samples_not_ready = 0;
  };

  // Register a sensor (not owned). Returns false if full or null.
  bool add(ISensor* sensor);

  // Call init() on every registered sensor. Returns the number that succeeded.
  size_t initAll(int64_t now_us);

  // Sample every sensor whose interval has elapsed.
  void poll(int64_t now_us, SignalStore& store);

  // OR of faults() over all sensors, plus kNotInitialized if any init failed.
  uint8_t faultSummary() const;

  size_t count() const { return count_; }
  size_t readyCount() const;
  const Stats& stats() const { return stats_; }

 private:
  struct Entry {
    ISensor* sensor = nullptr;
    int64_t next_due_us = 0;
    bool ready = false;  // init() succeeded
  };

  Entry entries_[cfg::kMaxSensors];
  size_t count_ = 0;
  Stats stats_;
};
