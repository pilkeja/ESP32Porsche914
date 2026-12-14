// sensor_types.h - Shared telemetry types, validity/fault flags, and the
// uniform ISensor interface used by every sensor module.
//
// Deliberately free of driver headers: sensors pack into a neutral CanFrame
// and can_bus converts that to the TWAI driver's message type.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// ---------------------------------------------------------------------------
// Validity / fault flags (bitmask, fits in one CAN byte)
// ---------------------------------------------------------------------------
namespace SensorFlags {
constexpr uint8_t kNone = 0;
constexpr uint8_t kValid = 1u << 0;           // latest reading is trustworthy
constexpr uint8_t kStale = 1u << 1;           // reading older than expected
constexpr uint8_t kOutOfRange = 1u << 2;      // value outside plausible limits
constexpr uint8_t kNotInitialized = 1u << 3;  // init() failed or not called
constexpr uint8_t kCommError = 1u << 4;       // bus/IO error talking to sensor
constexpr uint8_t kTimeout = 1u << 5;         // sensor did not respond in time
constexpr uint8_t kSaturated = 1u << 6;       // ADC/measurement railed
constexpr uint8_t kReserved7 = 1u << 7;
}  // namespace SensorFlags

// Result of a single ISensor::read() call.
enum class SensorStatus : uint8_t {
  kOk = 0,
  kNotReady,   // no new data yet (not an error)
  kError,      // read failed; flags describe why
};

// ---------------------------------------------------------------------------
// Neutral CAN frame (classic CAN, up to 8 data bytes)
// ---------------------------------------------------------------------------
struct CanFrame {
  uint32_t id = 0;
  uint8_t dlc = 0;
  bool extended = false;  // false = 11-bit, true = 29-bit
  bool rtr = false;
  uint8_t data[8] = {};
};

// Little-endian packing helpers for CAN payloads.
namespace canpack {
inline void putU16(uint8_t* dst, uint16_t v) {
  dst[0] = static_cast<uint8_t>(v);
  dst[1] = static_cast<uint8_t>(v >> 8);
}
inline void putU32(uint8_t* dst, uint32_t v) {
  dst[0] = static_cast<uint8_t>(v);
  dst[1] = static_cast<uint8_t>(v >> 8);
  dst[2] = static_cast<uint8_t>(v >> 16);
  dst[3] = static_cast<uint8_t>(v >> 24);
}
inline uint16_t getU16(const uint8_t* src) {
  return static_cast<uint16_t>(src[0] | (src[1] << 8));
}
inline uint32_t getU32(const uint8_t* src) {
  return static_cast<uint32_t>(src[0]) | (static_cast<uint32_t>(src[1]) << 8) |
         (static_cast<uint32_t>(src[2]) << 16) | (static_cast<uint32_t>(src[3]) << 24);
}
}  // namespace canpack

// ---------------------------------------------------------------------------
// Standard telemetry structs
// ---------------------------------------------------------------------------

// Common header carried by every telemetry sample.
struct TelemetryHeader {
  uint32_t timestamp_ms = 0;  // esp_timer time of sample
  uint32_t sequence = 0;      // increments on each successful read
  uint8_t flags = SensorFlags::kNotInitialized;
};

// Node health heartbeat.
struct HeartbeatTelemetry {
  TelemetryHeader hdr;
  uint32_t uptime_s = 0;
  uint32_t free_heap_bytes = 0;   // internal RAM
  uint32_t free_psram_bytes = 0;  // external PSRAM
};

// Generic scalar channel (temperatures, pressures, voltages...) in
// engineering units; each sensor defines its own fixed-point CAN scaling.
struct ScalarTelemetry {
  TelemetryHeader hdr;
  float value = 0.0f;
};

// ---------------------------------------------------------------------------
// Uniform sensor interface
// ---------------------------------------------------------------------------
class ISensor {
 public:
  virtual ~ISensor() = default;

  // Human-readable name for logs.
  virtual const char* name() const = 0;

  // One-time hardware setup. Returns false on failure (sensor stays flagged
  // kNotInitialized and is skipped by the registry).
  virtual bool init() = 0;

  // Sample the sensor and update the cached reading. Must be non-blocking.
  virtual SensorStatus read() = 0;

  // Serialize the most recent reading into a CAN frame. Returns false if
  // there is nothing to send.
  virtual bool packCanFrame(CanFrame& out) const = 0;

  // How often the registry should call read()+packCanFrame().
  virtual uint32_t pollIntervalMs() const = 0;

  // Current validity/fault flags (SensorFlags bitmask).
  virtual uint8_t flags() const = 0;
};
