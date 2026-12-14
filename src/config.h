// config.h - Global compile-time configuration for the P914 telemetry node.
//
// All tunables (baud rates, task periods, stack sizes, signal ages) live here
// so modules never hard-code magic numbers. CAN IDs and layouts live in
// lib/p914_can.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <p914_can.h>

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

// This node's identity on the bus (p914::kNodeEngine = Node A). All CAN IDs
// come from lib/p914_can.
constexpr uint8_t kNodeId = p914::kNodeEngine;

// ---------------------------------------------------------------------------
// Task periods (ms)
// ---------------------------------------------------------------------------
constexpr uint32_t kSensorTaskPeriodMs = 10;    // registry + frame scheduler tick
constexpr uint32_t kCanHealthPeriodMs = 50;     // alert / bus-off servicing
constexpr uint32_t kCanStatsPeriodMs = 5000;    // counter dump to Serial
constexpr uint32_t kCanRxWaitMs = 100;          // RX task block timeout
constexpr uint32_t kNodeHealthIntervalMs = 1000;  // NodeHealthSensor sample rate

// ---------------------------------------------------------------------------
// Frame table periods (ms), from docs/can_map.md
// ---------------------------------------------------------------------------
constexpr uint32_t kFrameEngineFastPeriodMs = 20;  // 0x100, 50 Hz
constexpr uint32_t kFrameRpmDetailPeriodMs = 100;  // 0x101, 10 Hz
constexpr uint32_t kFrameNodeDiagPeriodMs = 1000;  // 0x1F0, 1 Hz
constexpr uint32_t kHeartbeatIntervalMs = 1000;    // 0x700 + node, 1 Hz

// ---------------------------------------------------------------------------
// SignalStore max ages (ms). A signal not written within its max age reads
// as stale. About 3x the expected sample period of its sensor class.
// ---------------------------------------------------------------------------
constexpr uint32_t kSignalMaxAgeFastMs = 100;       // rpm, tps, map
constexpr uint32_t kSignalMaxAgeMediumMs = 250;     // pressures, afr
constexpr uint32_t kSignalMaxAgeSlowMs = 1000;      // thermocouples
constexpr uint32_t kSignalMaxAgeVerySlowMs = 2500;  // battery, fuel level, oil temp
constexpr uint32_t kSignalMaxAgeHealthMs = 3000;    // node health (1 Hz)

// ---------------------------------------------------------------------------
// Console rate limiting for received frames
// ---------------------------------------------------------------------------
constexpr uint32_t kRxPrintIntervalMs = 1000;  // at most one line per ID per second
constexpr uint32_t kRxPrintMaxIds = 16;        // IDs tracked; the rest share one line
constexpr size_t kConsoleLineMax = 192;        // longest console line, bytes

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
// NVS (Arduino Preferences)
// ---------------------------------------------------------------------------
constexpr const char* kNvsNamespace = "p914";
constexpr const char* kNvsKeyBootCount = "boot_count";

// ---------------------------------------------------------------------------
// RPM sensor (src/sensors/rpm_sensor.*, math in lib/p914_rpm)
// ---------------------------------------------------------------------------
// 2.34 L Type 4 flat-four, 4-stroke: 4 sparks per 2 revolutions.
constexpr float kRpmPulsesPerRev = 2.0f;
// No edge for this long = engine stopped (rpm 0). 250 ms is about 120 rpm.
constexpr uint32_t kRpmZeroTimeoutMs = 250;
// Above this the reading is flagged as a fault (out of range).
constexpr float kRpmMaxValid = 8500.0f;
// Sample rate; feeds the 50 Hz 0x100 frame.
constexpr uint32_t kRpmSampleIntervalMs = 20;
// Edges closer than this are glitches (1500 us = 20000 rpm at 2 pulses/rev).
constexpr uint32_t kRpmMinEdgeGapUs = 1500;
// Weight of the newest reading in the filtered rpm (0-1).
constexpr float kRpmEmaAlpha = 0.3f;
// 0x101 reports glitches over one of its own periods.
constexpr uint32_t kRpmGlitchWindowSamples = kFrameRpmDetailPeriodMs / kRpmSampleIntervalMs;

static_assert(kRpmPulsesPerRev > 0.0f, "kRpmPulsesPerRev must be positive");
static_assert(kRpmEmaAlpha > 0.0f && kRpmEmaAlpha <= 1.0f, "kRpmEmaAlpha must be in (0, 1]");
static_assert(kRpmSampleIntervalMs >= kSensorTaskPeriodMs,
              "RPM samples faster than the sensor task runs");
static_assert(kRpmSampleIntervalMs <= kFrameEngineFastPeriodMs,
              "RPM samples slower than the 0x100 frame it feeds");
static_assert(kRpmZeroTimeoutMs * 1000u > kRpmMinEdgeGapUs, "RPM timeout shorter than glitch gap");
static_assert(kRpmGlitchWindowSamples >= 1 && kRpmGlitchWindowSamples <= 16,
              "RPM glitch window must be 1-16 samples (rpm::kMaxGlitchWindowSamples)");
// The highest valid rpm must be well clear of the glitch cut-off.
static_assert(60.0e6f / (kRpmMaxValid * kRpmPulsesPerRev) > kRpmMinEdgeGapUs,
              "kRpmMinEdgeGapUs would reject real edges below kRpmMaxValid");

// ---------------------------------------------------------------------------
// Sensor registry
// ---------------------------------------------------------------------------
constexpr uint32_t kMaxSensors = 16;

}  // namespace cfg
