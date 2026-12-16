// config.h - Node C compile-time configuration (GPS, cellular, immobilizer).
//
// Same shape as Node A's src/node_a/config.h, so the shared driver files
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
// GPS (BN-220 on UART2, step 2). Link timings are in lib/p914_gps LinkConfig.
// ---------------------------------------------------------------------------
constexpr uint32_t kGpsTaskPeriodMs = 10;
constexpr uint32_t kGpsTaskStack = 4096;
constexpr uint32_t kGpsTaskPrio = 4;
constexpr size_t kGpsRxBufferBytes = 1024;  // ~90 ms of 115200 baud; allocated once at boot

// A NAV-PVT older than this is not sent as current (0x300 / 0x301 go to
// "no fix"); 5 missed solutions at 10 Hz.
constexpr uint32_t kGpsMaxAgeMs = 500;
// Speed trusted by the immobilizer rule (docs/node_c.md): fix, at most
// kGpsMaxAgeMs old, speed accuracy better than this.
constexpr uint32_t kGpsMaxSpeedAccMms = 1000;

// CAN frames from docs/can_map.md
constexpr uint32_t kFrameTaskPeriodMs = 20;
constexpr uint32_t kFrameTaskStack = 3072;
constexpr uint32_t kFrameTaskPrio = 3;
constexpr uint32_t kFrameGpsPosPeriodMs = 100;     // 0x300, 10 Hz
constexpr uint32_t kFrameGpsStatusPeriodMs = 200;  // 0x301, 5 Hz
constexpr uint32_t kFrameTimeSyncPeriodMs = 1000;  // 0x050, 1 Hz

// ---------------------------------------------------------------------------
// Immobilizer (step 3). The rule and its timings: docs/node_c.md "How the
// immobilizer works"; logic in lib/p914_immob (defaults there match the spec).
// ---------------------------------------------------------------------------
constexpr uint32_t kImmobTaskPeriodMs = 10;  // key-on to relay well inside 100 ms
constexpr uint32_t kImmobTaskStack = 4096;
constexpr uint32_t kImmobTaskPrio = 6;       // above CAN and GPS: the relay comes first
constexpr uint32_t kImmobStatusPeriodMs = 5000;
constexpr uint32_t kImmobQueueLen = 4;       // console requests

// Relay feedback opto wired on GPIO 34. With it fitted, a disagreement
// between the relay command and the circuit is a fault (relay held off).
constexpr bool kRelayFeedbackFitted = true;

// Hidden release button tap code (choice C10): 4 digits, each 1-9 taps.
// 3 wrong codes lock the button for 15 minutes. The code is set over USB
// (`button set`) and stored only as a salted SHA-256 hash.
constexpr uint8_t kTapCodeDigits = 4;
constexpr uint8_t kButtonMaxStrikes = 3;
constexpr uint32_t kButtonLockoutMs = 15u * 60u * 1000u;

constexpr uint32_t kConsoleTaskPeriodMs = 50;
constexpr uint32_t kConsoleTaskStack = 4096;
constexpr uint32_t kConsoleTaskPrio = 1;
constexpr size_t kConsoleLineMax = 64;

// 0x301 immobilizer_state when the immobilizer is not running.
constexpr uint8_t kImmobilizerStateNa = 0xFF;

// ---------------------------------------------------------------------------
// NVS (own namespace on this board; same keys as Node A)
// ---------------------------------------------------------------------------
constexpr const char* kNvsNamespace = "p914c";
constexpr const char* kNvsKeyBootCount = "boot_count";
constexpr const char* kNvsKeyResetStreak = "rst_streak";
constexpr const char* kNvsKeyBrownouts = "brownouts";
constexpr const char* kNvsKeyBringUpVer = "bringup_ver";
constexpr const char* kNvsKeyProbe = "st_probe";
constexpr const char* kNvsKeyImmobMode = "immob_mode";  // immob::Mode as u8
constexpr const char* kNvsKeyButtonCode = "btn_code";   // auth::SecretRecord (salt + hash)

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

// Wokwi builds (node_c_bringup_wokwi, node_c_wokwi): checks of hardware the
// simulator only partly models report a failure as a warning. Never set for
// a real board.
#if defined(P914_BRINGUP_WOKWI) || defined(P914_NODE_C_WOKWI)
constexpr bool kSimulator = true;
#else
constexpr bool kSimulator = false;
#endif
static_assert(!(kSimulator && kLiveMode), "A Wokwi build must never run in live mode");

}  // namespace cfg
