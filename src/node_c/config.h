// config.h - Node C compile-time configuration (GPS, cellular, immobilizer).
//
// Same shape as Node A's src/config.h, so the shared driver files
// (can_bus.*, boot_info.*) build against either one. CAN IDs and layouts live
// in lib/p914_can. Design: docs/node_c.md.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <p914_can.h>

namespace cfg {

// ---------------------------------------------------------------------------
// Serial
// ---------------------------------------------------------------------------
constexpr uint32_t kSerialBaud = 115200;

// ---------------------------------------------------------------------------
// CAN (TWAI)
// ---------------------------------------------------------------------------
constexpr uint32_t kCanBitrate = 500000;
constexpr uint16_t kCanSamplePointPermill = 800;

// Bench / Wokwi: self-test loopback with GPIO 22 jumpered to GPIO 21. Set to
// false for the car (and remove the jumper); live mode then also requires a
// bring-up pass on this board.
constexpr bool kCanSelfTestLoopback = true;

constexpr uint32_t kCanTxQueueLen = 8;
constexpr uint32_t kCanRxQueueLen = 32;
constexpr uint32_t kCanTxTimeoutMs = 10;

constexpr uint32_t kCanBusOffBackoffMinMs = 100;
constexpr uint32_t kCanBusOffBackoffMaxMs = 5000;
constexpr uint32_t kCanBusOffMaxRetries = 10;
constexpr uint32_t kCanBusOffStableMs = 10000;

constexpr uint8_t kNodeId = p914::kNodeGps;  // Node C

// ---------------------------------------------------------------------------
// Tasks
// ---------------------------------------------------------------------------
constexpr uint32_t kCanHealthPeriodMs = 50;
constexpr uint32_t kCanStatsPeriodMs = 5000;
constexpr uint32_t kCanRxWaitMs = 100;
constexpr uint32_t kHeartbeatIntervalMs = 1000;  // 0x703, 1 Hz

constexpr uint32_t kCanRxTaskStack = 4096;
constexpr uint32_t kCanHealthTaskStack = 4096;
constexpr uint32_t kHeartbeatTaskStack = 3072;
constexpr uint32_t kCanRxTaskPrio = 5;
constexpr uint32_t kCanHealthTaskPrio = 4;
constexpr uint32_t kHeartbeatTaskPrio = 3;

// Heartbeat "node specific" byte: cellular signal strength once the modem
// driver exists (step 4, docs/node_c.md); not available until then.
constexpr uint8_t kHeartbeatNodeSpecificNa = 0xFF;

// ---------------------------------------------------------------------------
// NVS (own namespace on this board; same keys as Node A)
// ---------------------------------------------------------------------------
constexpr const char* kNvsNamespace = "p914c";
constexpr const char* kNvsKeyBootCount = "boot_count";
constexpr const char* kNvsKeyResetStreak = "rst_streak";
constexpr const char* kNvsKeyBrownouts = "brownouts";
constexpr const char* kNvsKeyBringUpVer = "bringup_ver";
constexpr const char* kNvsKeyProbe = "st_probe";

// ---------------------------------------------------------------------------
// Board self-test (hardware gate, CLAUDE.md)
// ---------------------------------------------------------------------------
constexpr bool kLiveMode = !kCanSelfTestLoopback;
constexpr bool kRequireBringUpPass = kLiveMode;

constexpr uint8_t kBringUpVersion = 1;
constexpr uint8_t kBringUpMinVersion = 1;

// T-SIM7000G: 4 MB flash; WROVER-B PSRAM, of which a classic ESP32 maps 4 MB.
constexpr uint32_t kExpectedFlashBytes = 4u * 1024u * 1024u;
constexpr uint32_t kExpectedPsramBytes = 4u * 1024u * 1024u;

constexpr uint32_t kBootPsramTestBytes = 128u * 1024u;
constexpr uint32_t kBringUpPsramSimBytes = 512u * 1024u;
constexpr uint32_t kInternalRamTestBytes = 16u * 1024u;
constexpr uint32_t kMemTestChunkBytes = 128u * 1024u;  // watchdog fed between chunks
constexpr uint32_t kFlashTestSectors = 4;

constexpr uint32_t kCanCheckFrames = 4;
constexpr uint32_t kCanCheckTimeoutMs = 50;
constexpr uint32_t kCanBusListenMs = 1500;

constexpr uint8_t kResetStreakFail = 3;

constexpr uint32_t kAdcSamples = 8;
constexpr float kAdcJumperLowMaxMv = 300.0f;    // GPS TX driven low, read on GPIO 39
constexpr float kAdcJumperHighMinMv = 2500.0f;  // driven high (3.3 V; ADC tops out near 3.1 V)
constexpr uint32_t kPinSettleMs = 2;

// Modem "AT" check (bring-up only in step 1). The SIM7000G needs a power-key
// pulse, then a few seconds before its UART answers.
constexpr uint32_t kModemBaud = 115200;
constexpr uint32_t kModemPwrKeyPulseMs = 1000;
constexpr uint32_t kModemAtTimeoutMs = 15000;
constexpr uint32_t kModemAtRetryMs = 500;

constexpr uint32_t kBoardReportIntervalMs = 10000;
constexpr uint32_t kBringUpTaskStack = 4096;
constexpr uint32_t kBringUpTaskPrio = 1;

#if defined(P914_BRINGUP_WOKWI)
constexpr bool kSimulator = true;
#else
constexpr bool kSimulator = false;
#endif

}  // namespace cfg
