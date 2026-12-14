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
constexpr const char* kNvsKeyResetStreak = "rst_streak";    // u8, abnormal resets in a row
constexpr const char* kNvsKeyBrownouts = "brownouts";       // u32, brownout resets ever
constexpr const char* kNvsKeyBringUpVer = "bringup_ver";    // u8, 0 = never passed
constexpr const char* kNvsKeyProbe = "st_probe";            // bring-up NVS write test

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
// Board self-test (hardware gate): src/board_checks.*, logic in
// lib/p914_selftest. See docs/architecture.md "Board self-test".
// ---------------------------------------------------------------------------
// Live mode is the car: CAN in normal mode. Bench mode (loopback) is Wokwi and
// the desk. In live mode a board must carry a bring-up pass record in NVS.
constexpr bool kLiveMode = !kCanSelfTestLoopback;
constexpr bool kRequireBringUpPass = kLiveMode;

// Version of the bring-up firmware; it writes this to NVS when the board
// passes. Raise both when the bring-up gains a check every board must redo.
constexpr uint8_t kBringUpVersion = 1;
constexpr uint8_t kBringUpMinVersion = 1;
static_assert(kBringUpVersion >= kBringUpMinVersion && kBringUpMinVersion >= 1,
              "Bring-up version must be at least the required minimum (and not 0)");

// N16R8 module.
constexpr uint32_t kExpectedFlashBytes = 16u * 1024u * 1024u;
constexpr uint32_t kExpectedPsramBytes = 8u * 1024u * 1024u;

// Memory pattern tests. The boot check tests a PSRAM block bigger than the
// 64 KiB data cache, so the read-back comes from the chip and not the cache.
// Bring-up tests the largest free block (in Wokwi, which runs slowly, 1 MiB).
constexpr uint32_t kBootPsramTestBytes = 256u * 1024u;
constexpr uint32_t kBringUpPsramSimBytes = 1024u * 1024u;
constexpr uint32_t kInternalRamTestBytes = 16u * 1024u;
constexpr uint32_t kMemTestChunkBytes = 256u * 1024u;  // watchdog fed between chunks

// Bring-up flash test: erase, write, read back this many 4 KiB sectors at the
// start and at the end of the (unused) "spiffs" data partition.
constexpr uint32_t kFlashTestSectors = 4;

// CAN checks. Loopback: frames sent in self-test mode must come back intact
// (bare board: jumper GPIO4-GPIO5; with a transceiver: through it). They use
// Node A's own reply ID 0x681 addressed to node A, cmd 0 (see can_map.md).
constexpr uint32_t kCanCheckFrames = 4;
constexpr uint32_t kCanCheckTimeoutMs = 50;
// Bring-up bus check: listen this long for other nodes' heartbeats.
constexpr uint32_t kCanBusListenMs = 1500;

// Reset history: this many crash, watchdog or brownout resets in a row with
// no clean power-on between them blocks live operation; fewer is a warning.
constexpr uint8_t kResetStreakFail = 3;

// Supply monitors on pins::kBatterySense / kSensorSupplySense. Not fitted
// yet: the battery sensor change sets this true and confirms the ratios.
constexpr bool kSupplyMonitorFitted = false;
constexpr float kBatteryDividerRatio = 6.0f;       // battery V = pin V x ratio
constexpr float kSensorSupplyDividerRatio = 21.0f / 11.0f;  // 10k / 11k divider
constexpr float kBatteryMinMv = 10500.0f;          // a weak battery at key-on
constexpr float kBatteryMaxMv = 16000.0f;          // regulator failure / load dump
constexpr float kSensorSupplyMinMv = 4750.0f;
constexpr float kSensorSupplyMaxMv = 5250.0f;
constexpr float kSupplyOpenBelowPinMv = 150.0f;    // pin this low = divider open
constexpr uint32_t kAdcSamples = 8;                // averaged per reading

// Bring-up ADC check on a bare board, using the pin's internal pulls.
constexpr float kAdcPullLowMaxMv = 400.0f;
constexpr float kAdcPullHighMinMv = 1500.0f;
constexpr uint32_t kPinSettleMs = 2;  // after changing a pull or driving a pin

// Bring-up and blocked-mode console reminders.
constexpr uint32_t kBoardReportIntervalMs = 10000;
constexpr uint32_t kBringUpTaskStack = 4096;
constexpr uint32_t kBringUpTaskPrio = 1;

// Set by the [env:bringup_wokwi] build: skip checks Wokwi cannot model, and
// never record a pass (a simulator pass says nothing about a real board).
#if defined(P914_BRINGUP_WOKWI)
constexpr bool kSimulator = true;
#else
constexpr bool kSimulator = false;
#endif

// ---------------------------------------------------------------------------
// Sensor registry
// ---------------------------------------------------------------------------
constexpr uint32_t kMaxSensors = 16;

}  // namespace cfg
