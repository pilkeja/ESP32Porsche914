// config.h - Global compile-time configuration for the P914 telemetry node.
//
// All tunables (baud rates, CAN identifiers, task periods, stack sizes) live
// here so modules never hard-code magic numbers.
#pragma once

#include <stdint.h>

namespace cfg {

// ---------------------------------------------------------------------------
// Serial / logging
// ---------------------------------------------------------------------------
constexpr uint32_t kSerialBaud = 115200;

// ---------------------------------------------------------------------------
// CAN (TWAI)
// ---------------------------------------------------------------------------
constexpr uint32_t kCanBitrate = 500000;          // 500 kbit/s
constexpr uint16_t kCanSamplePointPermill = 800;  // 80.0 % (same as the old 500k preset)

// When true the node runs in self-test + loopback mode: frames need no ACK
// and the controller receives its own traffic, so it works without a second
// node or a transceiver (bench / Wokwi loopback test, TX jumpered to RX).
// Set to false for a real vehicle bus, and remove the jumper.
constexpr bool kCanSelfTestLoopback = true;

constexpr uint32_t kCanTxQueueLen = 16;
constexpr uint32_t kCanRxQueueLen = 32;
constexpr uint32_t kCanTxTimeoutMs = 10;  // max wait for TX queue space

// Bus-off recovery policy. Each consecutive bus-off waits twice as long
// before recovering (min..max). After kCanBusOffMaxRetries consecutive
// bus-offs the node stays off the bus until reboot, so a wiring fault cannot
// keep disrupting the other nodes. The retry budget resets once the node has
// been back on the bus for kCanBusOffStableMs.
constexpr uint32_t kCanBusOffBackoffMinMs = 100;
constexpr uint32_t kCanBusOffBackoffMaxMs = 5000;
constexpr uint32_t kCanBusOffMaxRetries = 10;
constexpr uint32_t kCanBusOffStableMs = 10000;

// This node's identity on the bus. 11-bit standard identifiers are used.
constexpr uint8_t kNodeId = 0x01;  // Node A

// Base IDs. Each node adds kNodeId (heartbeat) or a per-sensor offset.
constexpr uint32_t kCanIdHeartbeatBase = 0x700;  // CANopen-style heartbeat range
constexpr uint32_t kCanIdTelemetryBase = 0x100;  // sensor data frames
constexpr uint32_t kCanIdCommandBase = 0x600;    // reserved for future commands

constexpr uint32_t kCanIdHeartbeat = kCanIdHeartbeatBase + kNodeId;  // 0x701

static_assert(kCanIdHeartbeat <= 0x7FF, "Heartbeat ID must fit in 11 bits");

// ---------------------------------------------------------------------------
// Task periods (ms)
// ---------------------------------------------------------------------------
constexpr uint32_t kSensorTaskPeriodMs = 10;    // registry scheduler tick
constexpr uint32_t kCanHealthPeriodMs = 50;     // alert / bus-off servicing
constexpr uint32_t kCanStatsPeriodMs = 5000;    // counter dump to Serial
constexpr uint32_t kCanRxWaitMs = 100;          // RX task block timeout
constexpr uint32_t kHeartbeatIntervalMs = 1000; // HeartbeatSensor publish rate

// ---------------------------------------------------------------------------
// Task stack sizes (bytes) and priorities
// ---------------------------------------------------------------------------
constexpr uint32_t kSensorTaskStack = 4096;
constexpr uint32_t kCanRxTaskStack = 4096;
constexpr uint32_t kCanHealthTaskStack = 4096;

constexpr uint32_t kCanRxTaskPrio = 5;
constexpr uint32_t kCanHealthTaskPrio = 4;
constexpr uint32_t kSensorTaskPrio = 3;

// ---------------------------------------------------------------------------
// Sensor registry
// ---------------------------------------------------------------------------
constexpr uint32_t kMaxSensors = 16;

}  // namespace cfg
