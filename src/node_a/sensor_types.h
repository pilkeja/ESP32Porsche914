// sensor_types.h - Shared sensor types, fault flags and the uniform ISensor
// interface used by every sensor module.
//
// Sensors never touch CAN: they write signals to the SignalStore, and the
// frame table (frame_table.*) decides what goes on the bus.
#pragma once

#include <stdint.h>

#include <p914_can.h>

class SignalStore;

// Fault bits reported by ISensor::faults(), 0 = OK. They are defined once in
// lib/p914_can because they go on the bus in the 0x1F0 diagnostics frame.
namespace SensorFault {
constexpr uint8_t kNone = p914::fault::kNone;
constexpr uint8_t kStale = p914::fault::kStale;
constexpr uint8_t kOutOfRange = p914::fault::kOutOfRange;
constexpr uint8_t kOpenCircuit = p914::fault::kOpenCircuit;
constexpr uint8_t kShortCircuit = p914::fault::kShortCircuit;
constexpr uint8_t kNotInitialized = p914::fault::kNotInitialized;
constexpr uint8_t kCommError = p914::fault::kCommError;
}  // namespace SensorFault

// Result of one ISensor::sample() call (registry statistics only).
enum class SensorStatus : uint8_t {
  kOk = 0,
  kNotReady,  // no new data yet (not an error)
  kError,     // sample failed; faults() says why
};

class ISensor {
 public:
  virtual ~ISensor() = default;

  // Human-readable name for logs.
  virtual const char* name() const = 0;

  // One-time hardware setup, called from setup(). Returns false on failure;
  // the registry then skips the sensor and its signals stay "not fitted".
  virtual bool init() = 0;

  // How often the registry calls sample().
  virtual uint32_t pollIntervalMs() const = 0;

  // Take a reading and write this sensor's signals to `store`, stamped with
  // `now_us` (esp_timer_get_time()). Must not block.
  virtual SensorStatus sample(int64_t now_us, SignalStore& store) = 0;

  // Current SensorFault bitmask, 0 = OK.
  virtual uint8_t faults() const = 0;
};
