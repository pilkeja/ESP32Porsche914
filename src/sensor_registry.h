// sensor_registry.h - Fixed-capacity registry that initializes and schedules
// multiple ISensor instances, forwarding their CAN frames to a sink.
//
// Not thread-safe by design: register sensors during setup, then call poll()
// from exactly one task.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "config.h"
#include "sensor_types.h"

class SensorRegistry {
 public:
  // Called for every frame a sensor produces. Return true if accepted.
  using FrameSink = bool (*)(const CanFrame& frame);

  struct Stats {
    uint32_t reads_ok = 0;
    uint32_t reads_failed = 0;
    uint32_t frames_sent = 0;
    uint32_t frames_dropped = 0;
  };

  // Register a sensor (not owned). Returns false if full or null.
  bool add(ISensor* sensor);

  // Call init() on every registered sensor. Returns the number that succeeded.
  size_t initAll();

  // Run every sensor whose interval has elapsed. `now_us` is
  // esp_timer_get_time(); frames are handed to `sink`.
  void poll(int64_t now_us, FrameSink sink);

  size_t count() const { return count_; }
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
