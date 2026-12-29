// config.h - Node B (dash) compile-time configuration.
//
// Shared by the board bring-up firmware (src/node_b/bringup/) and the dash
// firmware (src/node_b/main.cpp). CAN IDs and layouts live in lib/p914_can.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <p914_can.h>

namespace cfg {

constexpr uint32_t kSerialBaud = 115200;
constexpr uint8_t kNodeId = p914::kNodeDash;

// ---------------------------------------------------------------------------
// CAN (TWAI), as on Node A
// ---------------------------------------------------------------------------
constexpr uint32_t kCanBitrate = 500000;
constexpr uint16_t kCanSamplePointPermill = 800;
constexpr uint32_t kCanRxQueueLen = 32;
// Bring-up loopback: frames sent in self-test mode must come back intact
// through the GPIO19-GPIO20 jumper. They use Node B's reply ID 0x682,
// addressed to node B, cmd 0 ("self-test echo", see can_map.md).
constexpr uint32_t kCanCheckFrames = 4;
constexpr uint32_t kCanCheckTimeoutMs = 50;
constexpr uint32_t kCanBusListenMs = 1500;

// Dash firmware CAN driver (src/shared/can_bus.*).
// Normal mode: the dash is a live node. On the bench, keep the GPIO19-GPIO20
// jumper (or a transceiver) so the boot check's loopback passes.
constexpr bool kCanSelfTestLoopback = false;
constexpr uint32_t kCanTxQueueLen = 8;
constexpr uint32_t kCanTxTimeoutMs = 10;
constexpr uint32_t kCanBusOffBackoffMinMs = 100;
constexpr uint32_t kCanBusOffBackoffMaxMs = 5000;
constexpr uint32_t kCanBusOffMaxRetries = 10;
constexpr uint32_t kCanBusOffStableMs = 10000;
constexpr uint32_t kCanHealthPeriodMs = 50;
constexpr uint32_t kCanRxWaitMs = 100;
constexpr uint32_t kHeartbeatIntervalMs = 1000;  // 0x702, 1 Hz
constexpr uint8_t kHeartbeatNodeSpecificNa = 0xFF;

// ---------------------------------------------------------------------------
// Board self-test (hardware gate): src/shared/shared_checks.* and
// src/node_b/board_checks.*, logic in
// lib/p914_selftest. See docs/node_b_ui.md "Board bring-up".
// ---------------------------------------------------------------------------
constexpr const char* kNvsNamespace = "p914";
constexpr const char* kNvsKeyBootCount = "boot_count";
constexpr const char* kNvsKeyResetStreak = "rst_streak";
constexpr const char* kNvsKeyBrownouts = "brownouts";
constexpr const char* kNvsKeyBringUpVer = "bringup_ver";
constexpr const char* kNvsKeyProbe = "st_probe";
constexpr const char* kNvsKeyNodes = "nodes";     // fitted nodes, bit per node (Sensors screen)
constexpr const char* kNvsKeyLedOn = "led_on";    // shift light on/off (Settings checkbox)
constexpr const char* kNvsKeyLedPct = "led_pct";  // shift light brightness, percent
constexpr const char* kNvsKeyScreenPct = "lcd_pct";  // screen brightness, percent (Settings screen)
constexpr const char* kNvsKeyStartupS = "chk_s";  // startup check time, seconds (Settings screen)

// Version of the Node B bring-up firmware; written to NVS on a pass.
constexpr uint8_t kBringUpVersion = 1;

constexpr uint32_t kExpectedFlashBytes = 16u * 1024u * 1024u;
constexpr uint32_t kExpectedPsramBytes = 8u * 1024u * 1024u;
constexpr uint32_t kInternalRamTestBytes = 16u * 1024u;
constexpr uint32_t kMemTestChunkBytes = 256u * 1024u;  // watchdog fed between chunks
constexpr uint32_t kFlashTestSectors = 4;
constexpr uint8_t kResetStreakFail = 3;

// Dash firmware boot check: the board must have passed this bring-up
// version or later, and a short PSRAM pattern runs at every boot.
constexpr bool kRequireBringUpPass = true;
constexpr uint8_t kBringUpMinVersion = 1;
constexpr uint32_t kBootPsramTestBytes = 128u * 1024u;

// Battery pin: the board's Li-ion cell through a 1/3 divider. No cell is
// fitted in the car; the bring-up only checks the ADC reads a sane value.
constexpr float kBatteryDividerRatio = 3.0f;
constexpr float kAdcStuckHighPinMv = 3000.0f;  // divider open to 3.3 V or pin shorted
constexpr uint32_t kAdcSamples = 8;
constexpr uint32_t kPinSettleMs = 2;

// ---------------------------------------------------------------------------
// I2C bus (touch, I/O expander, RTC, IMU)
// ---------------------------------------------------------------------------
constexpr uint32_t kI2cHz = 400000;
constexpr uint16_t kI2cTimeoutMs = 20;
constexpr uint32_t kI2cLockMs = 50;
constexpr uint8_t kI2cAddrExpander = 0x20;  // TCA9554
constexpr uint8_t kI2cAddrTouch = 0x5D;     // GT911 (INT held low at reset)
constexpr uint8_t kI2cAddrTouchAlt = 0x14;  // GT911 (INT high at reset)
constexpr uint8_t kI2cAddrRtc = 0x51;       // PCF85063
constexpr uint8_t kI2cAddrImu = 0x6B;       // QMI8658 (SA0 low)
constexpr uint8_t kI2cAddrImuAlt = 0x6A;    // QMI8658 (SA0 high)

// ---------------------------------------------------------------------------
// LCD: 480x480 ST7701 on a 16-bit RGB565 bus (Waveshare's demo timings)
// ---------------------------------------------------------------------------
constexpr uint16_t kLcdWidth = 480;
constexpr uint16_t kLcdHeight = 480;
constexpr uint32_t kLcdPclkHz = 18u * 1000u * 1000u;
constexpr uint32_t kLcdHsyncPulse = 8;
constexpr uint32_t kLcdHsyncBackPorch = 10;
constexpr uint32_t kLcdHsyncFrontPorch = 50;
constexpr uint32_t kLcdVsyncPulse = 2;
constexpr uint32_t kLcdVsyncBackPorch = 18;
constexpr uint32_t kLcdVsyncFrontPorch = 8;
// Two DRAM bounce buffers of this many pixels: the frame buffer lives in
// PSRAM, and the bounce buffers keep the picture steady while flash or PSRAM
// is busy.
constexpr uint32_t kLcdBounceLines = 10;
constexpr uint32_t kLcdSetupHalfBitUs = 1;   // 3-wire set-up link, ~500 kbit/s
constexpr uint32_t kLcdResetMs = 10;
constexpr uint32_t kLcdResetWaitMs = 120;

constexpr uint32_t kBacklightPwmHz = 5000;
constexpr uint8_t kBacklightPwmBits = 10;
constexpr uint8_t kBacklightBringUpPercent = 80;

// ---------------------------------------------------------------------------
// Bring-up interactive checks
// ---------------------------------------------------------------------------
constexpr uint32_t kColourBarsMs = 4000;      // how long each test picture is shown
constexpr uint32_t kBacklightRampMs = 2000;   // dark -> bright
constexpr uint32_t kBuzzerBeepMs = 120;
constexpr uint32_t kTouchTestTimeoutMs = 30000;  // wait this long for a tap on the target
constexpr uint16_t kTouchTargetHalf = 60;     // target square: +-60 px around the centre
constexpr uint16_t kTouchDotHalf = 6;         // dot drawn where the finger is
constexpr uint32_t kTouchPollMs = 20;

constexpr uint32_t kBoardReportIntervalMs = 10000;
constexpr uint32_t kBringUpTaskStack = 4096;
constexpr uint32_t kBringUpTaskPrio = 1;

// ---------------------------------------------------------------------------
// Dash firmware (src/node_b/main.cpp, src/node_b/lvgl_port.*)
// ---------------------------------------------------------------------------
constexpr const char* kFirmwareVersion = "0.1.0";
constexpr uint32_t kSplashMs = 3000;  // fixed 3 s (James 2026-12-20)
// LVGL draws into a partial buffer in internal RAM, copied into the PSRAM
// frame buffer. Allocated once at boot. LVGL's own memory pool (LV_MEM_SIZE
// in lib/p914_dash_ui/conf/lv_conf.h) is allocated once in PSRAM.
constexpr uint32_t kLvglDrawLines = 40;
constexpr uint16_t kLongPressMs = 2000;   // spec: long-press is 2 s
// The UI task runs once per picture of the panel (vsync, about 65 Hz), so every
// picture gets one even needle step. Without a vsync it still runs this often.
constexpr uint32_t kVsyncTimeoutMs = 25;
constexpr uint32_t kViewPeriodMs = 50;    // alerts, peaks and screen values, 20 Hz on average
constexpr float kNeedleGlideMs = 60.0f;   // needle smoothing time constant (dash::NeedleGlide)
constexpr uint32_t kStatusPrintMs = 5000; // serial status line
constexpr uint32_t kUiTaskStack = 16384;
constexpr uint32_t kUiTaskPrio = 2;
constexpr uint32_t kCanRxTaskStack = 4096;
constexpr uint32_t kCanRxTaskPrio = 5;
constexpr uint32_t kCanHealthTaskStack = 4096;
constexpr uint32_t kCanHealthTaskPrio = 3;
constexpr uint32_t kHeartbeatTaskStack = 3072;
constexpr uint32_t kHeartbeatTaskPrio = 1;
constexpr uint16_t kUpdateMovingKphX10 = 30;  // 3 km/h: no firmware update while the car moves (GPS speed)

// Motion sensor (src/node_b/motion_sensor.*): g-forces and turn rates on 0x401
// and 0x402. The chip's own filter (about 24 Hz) sits just under half this rate.
constexpr uint32_t kMotionPeriodMs = 20;      // 50 Hz
constexpr uint32_t kMotionLockMs = 10;        // give up a reading rather than wait on the touch panel
constexpr uint32_t kMotionResetWaitMs = 40;   // data sheet: 15 ms at most
constexpr uint32_t kMotionSettleMs = 300;     // gyro start-up 150 ms, plus the filter
constexpr uint32_t kMotionRetryMs = 1000;     // set a silent chip up again this often
constexpr uint8_t kMotionBadToFault = 3;      // missed readings in a row
constexpr uint32_t kMotionTaskStack = 4096;
constexpr uint32_t kMotionTaskPrio = 4;

// Wokwi cannot simulate this board: there is no Node B simulator build.
constexpr bool kSimulator = false;

}  // namespace cfg
