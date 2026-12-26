// config.h - Node C compile-time configuration (cellular, immobilizer).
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

// Bench / Wokwi: self-test loopback with GPIO 47 jumpered to GPIO 48. Set to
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

constexpr uint8_t kNodeId = p914::kNodeSecurity;  // Node C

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

// Heartbeat "node specific" byte: meant for the cellular signal strength,
// which needs a protocol bump with 0x3F0 (docs/node_c.md "CAN changes").
constexpr uint8_t kHeartbeatNodeSpecificNa = 0xFF;

// ---------------------------------------------------------------------------
// CAN frames from docs/can_map.md. The BN-220 GPS moved to Node F, so Node C
// no longer sends the GPS frames 0x300 and 0x050; it sends 0x310
// (immobilizer state).
// ---------------------------------------------------------------------------
constexpr uint32_t kFrameTaskPeriodMs = 20;
constexpr uint32_t kFrameTaskStack = 3072;
constexpr uint32_t kFrameTaskPrio = 3;
constexpr uint32_t kFrameStatusPeriodMs = 200;  // 0x310, 5 Hz

// ---------------------------------------------------------------------------
// Immobilizer (step 3). The rule and its timings: docs/node_c.md "How the
// immobilizer works"; logic in lib/p914_immob (defaults there match the spec).
// ---------------------------------------------------------------------------
constexpr uint32_t kImmobTaskPeriodMs = 10;  // key-on to relay well inside 100 ms
constexpr uint32_t kImmobTaskStack = 4096;
constexpr uint32_t kImmobTaskPrio = 6;       // above CAN and GPS: the relay comes first
constexpr uint32_t kImmobStatusPeriodMs = 5000;
constexpr uint32_t kImmobQueueLen = 4;       // console and remote requests

// Relay feedback opto wired on GPIO 18. With it fitted, a disagreement
// between the relay command and the circuit is a fault (relay held off).
constexpr bool kRelayFeedbackFitted = true;

// Hidden release button tap code (choice C10): 4 digits, each 1-9 taps.
// 3 wrong codes lock the button for 15 minutes. The code is set over USB
// (`button set`) and stored only as a salted SHA-256 hash.
constexpr uint8_t kTapCodeDigits = 4;
constexpr uint8_t kButtonMaxStrikes = 3;
constexpr uint32_t kButtonLockoutMs = 15u * 60u * 1000u;

constexpr uint32_t kConsoleTaskPeriodMs = 50;
constexpr uint32_t kConsoleTaskStack = 6144;
constexpr uint32_t kConsoleTaskPrio = 1;
constexpr size_t kPassphraseMax = 100;  // leaves room for the command word in one SMS
constexpr size_t kConsoleLineMax = 192;  // `sms <number> <text>`

// 0x310 immobilizer_state when the immobilizer is not running.
constexpr uint8_t kImmobilizerStateNa = 0xFF;

// ---------------------------------------------------------------------------
// Modem, texting and position (src/node_c/sim_modem.*, remote_task.*)
// ---------------------------------------------------------------------------
constexpr size_t kModemLineMax = 200;
constexpr size_t kModemRxBuffer = 2048;
constexpr uint32_t kModemPollMs = 10;
constexpr uint32_t kModemCmdTimeoutMs = 2000;
constexpr uint32_t kModemListTimeoutMs = 20000;
constexpr uint32_t kModemRadioTimeoutMs = 10000;  // AT+CFUN
constexpr uint32_t kModemSendTimeoutMs = 60000;   // AT+CMGS
constexpr uint32_t kModemPowerDownTimeoutMs = 5000;  // AT+CPOWD
constexpr uint32_t kModemRetryMs = 60000;         // after no answer to AT
constexpr uint32_t kModemStatusPeriodMs = 10000;  // SIM, signal, registration
constexpr uint32_t kReregisterTimeoutMs = 60000;  // after a GNSS fix
constexpr uint32_t kGnssPollMs = 1000;
constexpr uint32_t kLocateFixTimeoutMs = 60000;
constexpr uint32_t kParkedFixDelayMs = 180000;    // after key-off
constexpr uint32_t kParkedFixTimeoutMs = 180000;  // also the console `gps fix`
constexpr uint32_t kParkedFixRetryMs = 30000;     // after being interrupted
constexpr uint32_t kSmsPollMs = 5000;
constexpr int kSmsPerPoll = 8;
constexpr uint8_t kSmsPerHour = 20;
constexpr uint8_t kSmsRoutinePerHour = 8;         // of those, for status, help and the like
constexpr uint32_t kNoticeRetryMs = 300000;       // settings-changed notice, after a failure
constexpr int kRadioOnTries = 3;
constexpr uint32_t kAlertGapMs = 5000;
constexpr uint32_t kRemotePeriodMs = 100;
constexpr uint32_t kRemoteQueueLen = 2;
constexpr uint32_t kRemoteTaskStack = 8192;
constexpr uint32_t kRemoteTaskPrio = 1;
constexpr uint32_t kImmobReplyTimeoutMs = 500;

// ---------------------------------------------------------------------------
// Power while parked (lib/p914_standby, node_sleep.*, remote_task.*). Car power
// is the 5 V on VBUS, as seen by the power chip.
// ---------------------------------------------------------------------------
constexpr uint32_t kAwakeAfterLossS = 6u * 3600u;   // then sleep and wake
constexpr uint32_t kSleepPhaseS = 24u * 3600u;      // for this long, then off
constexpr uint32_t kSleepPeriodS = 3u * 3600u;      // one wake per period
constexpr uint32_t kWakeListenS = 300;              // awake on each wake if no text arrives
constexpr uint32_t kTextHoldS = 600;                // awake after any text
constexpr uint32_t kPowerLossS = 10;                // gone this long = lost (cranking dips)
constexpr uint32_t kSleepHoldMaxS = 600;            // most that unsent alerts can delay a sleep
constexpr uint16_t kCellLowMv = 3600;               // switch off below this
constexpr uint16_t kCellCutoffMv = 3400;            // the same while tracking
constexpr uint32_t kCellLowS = 60;                  // below it for this long
constexpr uint16_t kPmuPowerDownMv = 3000;          // the power chip's own cut-off, the last resort
constexpr uint32_t kBlindSleepMaxS = 900;           // if the power chip cannot wake the board
constexpr uint32_t kSleepRetryMs = 60000;           // after a sleep that did not start
constexpr uint32_t kSwitchOffWaitMs = 3000;         // for the power chip to switch off
constexpr uint32_t kFreshWakeMaxMs = 500;           // key-on during a sleep: act within this
constexpr uint32_t kCanQuietAfterMs = 10000;        // on the cell with no other node heard
constexpr uint32_t kPowerLogLen = 24;

// ---------------------------------------------------------------------------
// Tracking (lib/p914_standby tracker, remote_task.*)
// ---------------------------------------------------------------------------
constexpr uint32_t kTrackReportS = 120;             // while moving
constexpr uint32_t kTrackStoppedReportS = 3u * 3600u;
constexpr uint32_t kTrackParkedCheckS = 900;        // stopped with car power: silent checks
constexpr uint16_t kTrackStopKmhX10 = 50;           // under 5 km/h ...
constexpr uint32_t kTrackStopHoldS = 600;           // ... for 10 min = stopped
constexpr uint32_t kTrackNoFixStopS = 1800;         // no fix for this long counts as stopped
constexpr uint32_t kTrackMovedM = 200;              // this far from where it stopped = moving
constexpr uint32_t kTrackUnsentRetryS = 1800;       // sleep at most this long with one unsent
constexpr uint32_t kTrackFixTimeoutMs = 90000;
constexpr uint32_t kTrackNetworkWindowMs = 60000;   // for the network between two fixes
constexpr uint32_t kTrackTextWaitMs = 15000;        // back on the network this long: texts were read
constexpr uint32_t kTrackRetryMs = 30000;           // after a text that failed
constexpr uint8_t kTrackSmsPerHour = 36;            // their own allowance: one every 2 min and spare
constexpr int kLastPositionTries = 3;

// Bench timers, `power test on` on the USB console: the same rules in minutes.
constexpr uint32_t kTestAwakeS = 180;
constexpr uint32_t kTestSleepPhaseS = 480;
constexpr uint32_t kTestSleepPeriodS = 120;
constexpr uint32_t kTestListenS = 45;
constexpr uint32_t kTestTextHoldS = 90;
constexpr uint32_t kTestStoppedReportS = 180;
constexpr uint32_t kTestParkedCheckS = 60;
constexpr uint32_t kTestStopHoldS = 120;
constexpr uint32_t kTestNoFixStopS = 240;

// The car 12 V monitor (choice C13). Off until the divider is wired: a bare
// pin floats and could read as a flat battery. Divider 47k over 10k.
constexpr bool kCar12vMonitorFitted = false;
constexpr uint32_t kCar12vDividerNum = 57;
constexpr uint32_t kCar12vDividerDen = 10;

// ---------------------------------------------------------------------------
// Shift light (src/node_c/shift_leds.*, task in main.cpp). WS2812B timing at a
// 10 MHz RMT tick (100 ns): a 1 bit is 0.8 us high + 0.45 us low, a 0 bit is
// 0.4 us high + 0.85 us low; the line then stays low 60 us to latch.
// ---------------------------------------------------------------------------
constexpr uint32_t kLedRmtTickHz = 10000000;
constexpr uint16_t kLedT0hTicks = 4;
constexpr uint16_t kLedT0lTicks = 8;
constexpr uint16_t kLedT1hTicks = 8;
constexpr uint16_t kLedT1lTicks = 5;
constexpr uint16_t kLedLatchTicks = 600;
constexpr uint32_t kLedWriteTimeoutMs = 5;
constexpr uint32_t kShiftPeriodMs = 10;       // 100 Hz
constexpr uint32_t kShiftTaskStack = 4096;
constexpr uint32_t kShiftTaskPrio = 2;        // far below the immobilizer
constexpr uint32_t kShiftErrorPrintMs = 5000;  // at most one failure line per this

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
constexpr const char* kNvsKeyPassphrase = "sms_secret";  // auth::SecretRecord
constexpr const char* kNvsKeyNumbers = "sms_nums";       // sms::NumberList
constexpr const char* kNvsKeyPosition = "last_pos2";     // modem::Position
constexpr const char* kNvsKeyStandby = "standby";        // tracking and power timers
constexpr const char* kNvsKeyPlannedOff = "planned_off";

// ---------------------------------------------------------------------------
// Board self-test (hardware gate, CLAUDE.md)
// ---------------------------------------------------------------------------
constexpr bool kLiveMode = !kCanSelfTestLoopback;
constexpr bool kRequireBringUpPass = kLiveMode;

// 2: GPIO 9 (shift light data) added to the pull test.
// 3: ignition sense and 12 V monitor moved from GPIO 2 / 1 to GPIO 11 / 10.
constexpr uint8_t kBringUpVersion = 3;
constexpr uint8_t kBringUpMinVersion = 3;

// T-SIM7080G: ESP32-S3-WROOM-1 with 16 MB flash and 8 MB Octal PSRAM (the
// sizes James's bench probe expected on 2026-12-18).
constexpr uint32_t kExpectedFlashBytes = 16u * 1024u * 1024u;
constexpr uint32_t kExpectedPsramBytes = 8u * 1024u * 1024u;

constexpr uint32_t kBootPsramTestBytes = 128u * 1024u;
constexpr uint32_t kBringUpPsramSimBytes = 1024u * 1024u;
constexpr uint32_t kInternalRamTestBytes = 16u * 1024u;
constexpr uint32_t kMemTestChunkBytes = 128u * 1024u;  // watchdog fed between chunks
constexpr uint32_t kFlashTestSectors = 4;

constexpr uint32_t kCanCheckFrames = 4;
constexpr uint32_t kCanCheckTimeoutMs = 50;
constexpr uint32_t kCanBusListenMs = 1500;

constexpr uint8_t kResetStreakFail = 3;

constexpr uint32_t kAdcSamples = 8;
constexpr float kAdcJumperLowMaxMv = 300.0f;    // ignition pin driven low, read on GPIO 10
constexpr float kAdcJumperHighMinMv = 2500.0f;  // driven high (3.3 V; the ADC reads about 3.1 V at most)
constexpr uint32_t kPinSettleMs = 2;

// Power chip (AXP2101) and modem checks (bring-up only; the modem step uses
// the same power-up). The chip's rails come on first, then the power key is
// pulsed (LILYGO's example, confirmed by James's probe on 2026-12-18), then the
// modem needs a few seconds before its UART answers.
constexpr uint32_t kPmuI2cHz = 400000;
constexpr uint16_t kPmuI2cTimeoutMs = 50;
constexpr uint32_t kPmuLockTimeoutMs = 100;
constexpr uint16_t kModemSupplyMv = 3000;         // DC3
constexpr uint16_t kModemLevelShifterMv = 3300;   // BLDO1
constexpr uint16_t kGnssAntennaMv = 3300;         // BLDO2
constexpr uint32_t kModemRailSettleMs = 200;
constexpr uint32_t kModemBaud = 115200;
constexpr uint32_t kModemPwrKeyLowMs = 100;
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
