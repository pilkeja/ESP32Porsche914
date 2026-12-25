// config.h - Global compile-time configuration for the P914 telemetry node.
//
// All tunables (baud rates, task periods, stack sizes, signal ages) live here
// so modules never hard-code magic numbers. CAN IDs and layouts live in
// lib/p914_can.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <analog_math.h>
#include <p914_can.h>
#include <resistive_math.h>
#include <thermo_math.h>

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

// This node's identity on the bus. All CAN IDs come from lib/p914_can.
// Node A by default; the [env:node_e] builds set P914_NODE_KNOCK for Node E and
// the [env:node_f] builds set P914_NODE_GPS for Node F. Both share this file, the CAN driver and the board self-test.
#if defined(P914_NODE_KNOCK)
constexpr uint8_t kNodeId = p914::kNodeKnock;
#elif defined(P914_NODE_GPS)
constexpr uint8_t kNodeId = p914::kNodeGps;
#else
constexpr uint8_t kNodeId = p914::kNodeEngine;
#endif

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
constexpr uint32_t kFrameFluidsPeriodMs = 50;      // 0x102, 20 Hz
constexpr uint32_t kFrameTempsPeriodMs = 200;      // 0x103, 5 Hz
constexpr uint32_t kFrameSlowPeriodMs = 500;       // 0x104, 2 Hz
constexpr uint32_t kFrameTemps2PeriodMs = 200;     // 0x105, 5 Hz
constexpr uint32_t kFrameNodeDiagPeriodMs = 1000;  // 0x1F0, 1 Hz
constexpr uint32_t kFrameAirPeriodMs = 10000;      // 0x106, every 10 s (logged, not shown)
constexpr uint32_t kFrameFuelPeriodMs = 30000;     // 0x107, on change and every 30 s
constexpr uint32_t kFrameSupplyPeriodMs = 500;     // 0x108, 2 Hz
constexpr uint32_t kHeartbeatIntervalMs = 1000;    // 0x700 + node, 1 Hz

// ---------------------------------------------------------------------------
// SignalStore max ages (ms). A signal not written within its max age reads
// as stale. About 3x the expected sample period of its sensor class.
// ---------------------------------------------------------------------------
constexpr uint32_t kSignalMaxAgeFastMs = 100;       // rpm, tps, map
constexpr uint32_t kSignalMaxAgeMediumMs = 250;     // pressures, afr
constexpr uint32_t kSignalMaxAgeSlowMs = 1000;      // thermocouples
constexpr uint32_t kSignalMaxAgeVerySlowMs = 2500;  // battery, fuel level, oil temp, 12 V feed
constexpr uint32_t kSignalMaxAgeHealthMs = 3000;    // node health (1 Hz)
constexpr uint32_t kSignalMaxAgeAirMs = 8000;       // air sensor (polled every kAirPollMs)
constexpr uint32_t kSignalMaxAgeSupplyMs = 250;     // 5 V sensor supply (internal)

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
constexpr const char* kNvsKeySettings = "settings";         // blob: installed flags + calibration
constexpr const char* kNvsKeyFuel = "fuel";                 // blob: fuel blend (own key, not in settings)
constexpr uint8_t kFuelSettingsVersion = 1;

// ---------------------------------------------------------------------------
// RPM sensor (src/node_a/sensors/rpm_sensor.*, math in lib/p914_rpm)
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
// Board self-test (hardware gate): src/node_a/board_checks.*, logic in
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

// Supply monitors on pins::kBatterySense / kSensorSupplySense: the boot check
// tests each one only while its sensor channel is installed (NVS settings).
// A battery outside its range only warns (a weak battery or a cranking dip is
// not a board defect); a 5 V sensor supply outside its range fails, because
// every ratiometric sender reads wrong.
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

// Set by the [env:node_a_bringup_wokwi] build: skip checks Wokwi cannot model, and
// never record a pass (a simulator pass says nothing about a real board).
// [env:node_e_wokwi] sets P914_KNOCK_WOKWI and [env:node_f_wokwi] sets
// P914_GPS_WOKWI for the same reason.
#if defined(P914_BRINGUP_WOKWI) || defined(P914_KNOCK_WOKWI) || defined(P914_GPS_WOKWI)
constexpr bool kSimulator = true;
#else
constexpr bool kSimulator = false;
#endif

// ---------------------------------------------------------------------------
// Analog 0-5 V senders (src/node_a/sensors/analog_sensor.*, maths in lib/p914_analog)
// ---------------------------------------------------------------------------
// Every 0-5 V sender reaches its ADC1 pin through a 10k/11k divider (0-5.5 V
// -> 0-2.9 V, inside the S3's 0-3.1 V range at 11 dB attenuation), so a
// sender stuck at its 5 V rail is still visible. Curves below are typical
// defaults: check each against the sender's data sheet, then trim small
// errors with the console `cal` command (stored in NVS, no reflash).
constexpr float kSenderDividerRatio = kSensorSupplyDividerRatio;

// ADC readings averaged per sample.
constexpr uint32_t kAnalogOversample = 4;

// Sample rates: TPS and MAP feed the 50 Hz 0x100 frame, the pressures and AFR
// the 20 Hz 0x102 frame, the battery the 2 Hz 0x104 frame. The 5 V supply is
// read as often as the ratiometric senders that use it.
constexpr uint32_t kAnalogFastIntervalMs = 20;
constexpr uint32_t kAnalogMediumIntervalMs = 50;
constexpr uint32_t kAnalogSlowIntervalMs = 200;

// The wideband controller holds its output at 0 V while it heats the probe.
// Until this long after boot a 0 V AFR reads "not ready" instead of a fault.
constexpr uint32_t kAfrWarmupMs = 60000;

// {divider, {mV lo, mV hi, value lo, value hi}, ratiometric, open below mV,
//  short above mV, valid min, valid max, clamp min, clamp max, EMA alpha,
//  low is warm-up}

// Oil pressure: 0.5-4.5 V = 0-100 psi ratiometric sender.
constexpr analog::ChannelConfig kOilPressureSender = {
    kSenderDividerRatio, {500.0f, 4500.0f, 0.0f, 100.0f}, true, 250.0f, 4800.0f,
    -5.0f, 110.0f, 0.0f, 100.0f, 0.3f, false};

// Fuel pressure: carburettors run 2.5-2.8 psi, so a low-range 0.5-4.5 V =
// 0-15 psi ratiometric sender.
constexpr analog::ChannelConfig kFuelPressureSender = {
    kSenderDividerRatio, {500.0f, 4500.0f, 0.0f, 15.0f}, true, 250.0f, 4800.0f,
    -1.0f, 16.5f, 0.0f, 15.0f, 0.3f, false};

// MAP: 1-bar ratiometric sender, 0.5-4.5 V = 10-105 kPa absolute.
constexpr analog::ChannelConfig kMapSender = {
    kSenderDividerRatio, {500.0f, 4500.0f, 10.0f, 105.0f}, true, 250.0f, 4800.0f,
    5.0f, 110.0f, 10.0f, 105.0f, 0.5f, false};

// TPS: potentiometer on the 5 V supply, 0.5 V closed = 0 %, 4.5 V wide open
// = 100 %. Trim the end points with `cal` once it is on the linkage.
constexpr analog::ChannelConfig kTpsSender = {
    kSenderDividerRatio, {500.0f, 4500.0f, 0.0f, 100.0f}, true, 200.0f, 4800.0f,
    -5.0f, 105.0f, 0.0f, 100.0f, 0.5f, false};

// Wideband AFR: controller analog output 0-5 V = 10-20 AFR (gasoline), with
// its own reference, so not ratiometric. Below 50 mV = open or warming up.
constexpr analog::ChannelConfig kAfrSender = {
    kSenderDividerRatio, {0.0f, 5000.0f, 10.0f, 20.0f}, false, 50.0f, 5200.0f,
    9.5f, 20.5f, 10.0f, 20.0f, 0.3f, true};

// Battery voltage in mV through its own divider (pin x 6). Under 0.9 V means
// the divider or its wire is open; over 18 V is beyond the ADC range.
constexpr analog::ChannelConfig kBatterySender = {
    kBatteryDividerRatio, {0.0f, 1000.0f, 0.0f, 1000.0f}, false, 900.0f, 18000.0f,
    0.0f, 18000.0f, 0.0f, 18000.0f, 0.2f, false};

// 5 V sensor supply in mV (10k/11k divider). Outside 4.75-5.25 V it is a
// fault, and the ratiometric senders fall back to a nominal 5.000 V.
constexpr analog::ChannelConfig kSensorSupplySender = {
    kSensorSupplyDividerRatio, {0.0f, 1000.0f, 0.0f, 1000.0f}, false, 1000.0f, 6000.0f,
    kSensorSupplyMinMv, kSensorSupplyMaxMv, 0.0f, 6000.0f, 0.3f, false};

// ---------------------------------------------------------------------------
// Thermocouples (src/node_a/sensors/thermocouple_sensor.*, maths in lib/p914_thermo)
// ---------------------------------------------------------------------------
// Ungrounded Type-K probes, each on a MAX31855K (SPI, read-only, 0.25 C).
// The chip converts continuously and a read aborts the conversion running at
// the time, so read no faster than its 100 ms conversion: 5 Hz, which also
// feeds the 5 Hz 0x103 frame.
constexpr uint32_t kThermoIntervalMs = 200;
constexpr uint32_t kThermoSpiHz = 1000000;  // MAX31855 allows up to 5 MHz
// Wait at most this long for the SPI bus (another user holding it). On a
// timeout the read counts as "no response".
constexpr uint32_t kSpiLockTimeoutMs = 5;

// {valid min, valid max (deg C, after calibration), EMA alpha, bad reads in
//  a row before a fault}. Three bad reads at 5 Hz = 0.6 s, short of the
// signal's 1 s max age, so a single ignition spike never shows on the dash.
// Cylinder head: an air-cooled Type 4 runs about 150-230 C; over 350 C is not
// a believable head temperature.
constexpr thermo::ChannelConfig kChtSensor = {-40.0f, 350.0f, 0.5f, 3};
// Exhaust gas: up to about 900 C at full load; over 1100 C is not believable.
constexpr thermo::ChannelConfig kEgtSensor = {-40.0f, 1100.0f, 0.3f, 3};

static_assert(kThermoIntervalMs >= 100, "MAX31855 needs 100 ms per conversion");
static_assert(kThermoIntervalMs <= kFrameTempsPeriodMs, "Thermocouples sampled slower than 0x103");
static_assert(kThermoIntervalMs <= kFrameTemps2PeriodMs, "Thermocouples sampled slower than 0x105");
static_assert(kThermoIntervalMs * 3 < kSignalMaxAgeSlowMs,
              "The fault debounce must finish before the signal goes stale");

// ---------------------------------------------------------------------------
// Slow resistive senders on the ADS1115 (src/node_a/sensors/resistive_sensor.*,
// maths in lib/p914_resistive)
// ---------------------------------------------------------------------------
// Each sender is a resistor to ground fed through a pull-up from the 3.3 V
// rail. The ADS1115 reads the sender voltage (AIN0 oil temperature, AIN1
// fuel level) and the rail itself (AIN2), so the resistance does not depend
// on the exact rail voltage. Dedicated senders only: a sender that also
// drives a dash gauge would be pulled off its reading by our pull-up. A
// 2-wire NTC returns its second wire to Node A's ground, not the engine, so
// no ground offset adds to its reading.
constexpr uint8_t kAds1115Address = 0x48;  // ADDR pin to GND

// BME280 air sensor (pressure, temperature, humidity) on the same I2C bus,
// src/node_a/sensors/air_sensor.*. SDO to GND gives 0x76, SDO to 3.3 V 0x77;
// the driver tries 0x76 first. Found at boot or later (a board fitted after
// the boot is picked up within kAirDetectRetryMs); a board that is never
// found is "not fitted", not a fault.
constexpr uint8_t kBme280Address = 0x76;
constexpr uint8_t kBme280AltAddress = 0x77;
constexpr uint32_t kAirPollMs = 2000;          // the chip measures once a second (IIR filtered)
constexpr uint32_t kAirDetectRetryMs = 10000;  // look for the chip again this often
constexpr uint8_t kAirBadReadsToFault = 3;     // failed reads in a row before a comm error
// Plausible readings: outside these the value is flagged out of range (station
// pressure at 4000 m is still about 600 hPa; the chip is rated -40 to 85 C).
constexpr float kAirPressMinHpa = 300.0f;
constexpr float kAirPressMaxHpa = 1100.0f;
constexpr float kAirTempMinC = -40.0f;
constexpr float kAirTempMaxC = 85.0f;
static_assert(kAirPollMs * 3u < kSignalMaxAgeAirMs, "Air readings would go stale between polls");
static_assert(kAirPollMs >= kSensorTaskPeriodMs, "Air polls faster than the sensor task");

// ---------------------------------------------------------------------------
// 12 V feed monitor (INA226 module with an "R010" shunt, optional), I2C,
// src/node_a/sensors/supply_sensor.*, rules in lib/p914_supply. Found by
// itself like the air sensor. Not the 5 V sensor supply (GPIO 10) and not the
// battery divider (GPIO 9).
// ---------------------------------------------------------------------------
constexpr uint8_t kIna226Address = 0x40;          // A0 and A1 to GND
constexpr float kInaShuntMilliohm = 10.0f;        // about +-8.19 A full scale
constexpr uint32_t kInaPollMs = 250;              // a new measurement every 141 ms
constexpr uint32_t kInaDetectRetryMs = 10000;     // look for a chip never seen this often
constexpr uint8_t kInaBadReadsToFault = 3;        // failed reads in a row before a comm error
static_assert(kInaPollMs * 3u < kSignalMaxAgeVerySlowMs, "Feed readings would go stale between polls");
static_assert(kInaPollMs * 2u <= kFrameSupplyPeriodMs, "0x108 would repeat old readings");
static_assert(kIna226Address != kAds1115Address && kIna226Address != kBme280Address &&
                  kIna226Address != kBme280AltAddress,
              "I2C address clash");
constexpr uint8_t kAdsInputOilTemp = 0;
constexpr uint8_t kAdsInputFuelLevel = 1;
constexpr uint8_t kAdsInputReference = 2;
constexpr uint8_t kAdsInputTransTemp = 3;
// +-4.096 V range: covers the 3.3 V rail; 0.125 mV per count.
constexpr ads1115::Pga kAdsPga = ads1115::Pga::k4096mV;
// 128 samples/s: one conversion takes about 8 ms, well inside one poll.
constexpr ads1115::Rate kAdsRate = ads1115::Rate::k128;
constexpr uint32_t kI2cHz = 400000;
constexpr uint16_t kI2cTimeoutMs = 10;     // one transaction, then give up
constexpr uint32_t kI2cLockTimeoutMs = 5;  // wait for another user of the bus

// The driver reads one ADS1115 input per poll (reference, oil temperature,
// fuel level, transmission temperature in turn), so each input is read every
// 4 polls = 200 ms. That is plenty for the 2 Hz 0x104 and 5 Hz 0x105 frames.
constexpr uint32_t kSlowAdcIntervalMs = 50;
constexpr uint32_t kSlowAdcInputs = 4;

// Pull-up resistor fitted on the board for each sender (1 % metal film).
// 1 k keeps the sender current under 3.3 mA (no self-heating to speak of).
// Across every preset below the sender voltage stays between 0 and about
// 3.27 V, inside the ADS1115's +-4.096 V range at 0.125 mV per count: the
// smallest span is the GM 0-90 ohm fuel sender, 0-272 mV = 2200 counts
// from empty to full, about 0.05 % per count.
constexpr float kSenderPullUpOhms = 1000.0f;

// The pull-up rail as the ADS1115 sees it. Outside this range the senders
// cannot be trusted (pull-up supply lost or wrong): both read out of range.
constexpr float kSenderRefMinMv = 3000.0f;
constexpr float kSenderRefMaxMv = 3600.0f;

// Sender presets. Pick one per channel with the console (`sender oiltemp
// bosch`, `sender fuellevel 240-33`); the choice is saved in NVS. Tables are
// typical data-sheet values: check the real sender with an ohmmeter (oil
// sender in water at a known temperature, fuel sender at empty and full),
// then trim with `cal` or pick `beta` with the thermistor's own R25 and B.
//
// {table, points, log interp, pull-up, open above ohms, short below ohms
//  (0 = off), valid min, valid max, clamp min, clamp max, EMA alpha, bad
//  reads in a row before a fault}. Three bad reads = 0.45 s, well inside the
//  2.5 s max age.

// --- Oil temperature (NTC: resistance falls as it heats; log interpolation).
// Plausible -30 to 160 C. Open = colder than -40 C; short = hotter than any
// oil. With the 1 k pull-up every preset gives 20 mV or more of margin
// between its open limit and the rail (160 ADS1115 counts or more).

// Bosch 0 280 130 026 style 2-wire NTC (the common aftermarket ECU sensor):
// about 2.5 k at 20 C, 186 ohm at 100 C. The 150 C point follows the curve.
constexpr resistive::Point kOilBoschTable[] = {
    {57.7f, 150.0f},  {89.3f, 130.0f},  {113.0f, 120.0f}, {186.0f, 100.0f},
    {323.0f, 80.0f},  {596.0f, 60.0f},  {1175.0f, 40.0f}, {2500.0f, 20.0f},
    {5896.0f, 0.0f},  {15462.0f, -20.0f}, {45313.0f, -40.0f},
};
constexpr resistive::ChannelConfig kOilBoschSender = {
    kOilBoschTable, sizeof(kOilBoschTable) / sizeof(kOilBoschTable[0]), true, kSenderPullUpOhms,
    100000.0f, 10.0f, -30.0f, 160.0f, -30.0f, 160.0f, 0.3f, 3};

// GM-style 2-wire NTC (GM coolant / air temperature sensor curve): about
// 3.5 k at 20 C, 177 ohm at 100 C. The 120 C and 150 C points follow the curve.
constexpr resistive::Point kOilGmTable[] = {
    {50.0f, 150.0f},   {100.0f, 120.0f},  {177.0f, 100.0f},  {332.0f, 80.0f},
    {667.0f, 60.0f},   {1459.0f, 40.0f},  {3520.0f, 20.0f},  {9420.0f, 0.0f},
    {28680.0f, -20.0f}, {100700.0f, -40.0f},
};
constexpr resistive::ChannelConfig kOilGmSender = {
    kOilGmTable, sizeof(kOilGmTable) / sizeof(kOilGmTable[0]), true, kSenderPullUpOhms,
    150000.0f, 10.0f, -30.0f, 160.0f, -30.0f, 160.0f, 0.3f, 3};

// VDO 150 C single-wire sender (body to ground): 291.5 ohm at 40 C, 38.5 ohm
// at 100 C. The 0 C and 20 C points follow the curve.
constexpr resistive::Point kOilVdoTable[] = {
    {11.4f, 150.0f}, {22.4f, 120.0f}, {38.5f, 100.0f}, {70.1f, 80.0f},
    {134.0f, 60.0f}, {291.5f, 40.0f}, {700.0f, 20.0f}, {1900.0f, 0.0f},
};
constexpr resistive::ChannelConfig kOilVdoSender = {
    kOilVdoTable, sizeof(kOilVdoTable) / sizeof(kOilVdoTable[0]), true, kSenderPullUpOhms,
    20000.0f, 3.0f, -30.0f, 160.0f, -30.0f, 160.0f, 0.3f, 3};

// Any other NTC by its data-sheet R25 and B (beta model, `sender oiltemp beta
// <R25> <B>`): limits and filter from here; table and open/short limits are
// worked out from R25 and B (resistive::betaConfig).
constexpr resistive::ChannelConfig kOilBetaBase = {
    nullptr, 0, true, kSenderPullUpOhms, 0.0f, 0.0f, -30.0f, 160.0f, -30.0f, 160.0f, 0.3f, 3};
constexpr float kOilBetaDefaultR25 = 2000.0f;
constexpr float kOilBetaDefaultB = 3500.0f;

constexpr resistive::Preset kOilTempPresets[] = {
    {"bosch", "2-wire NTC, Bosch style: 2.5k at 20 C, 186 ohm at 100 C", &kOilBoschSender},
    {"gm", "2-wire NTC, GM style: 3.5k at 20 C, 177 ohm at 100 C", &kOilGmSender},
    {"vdo150", "VDO 150 C single-wire sender: 291 ohm at 40 C, 38.5 ohm at 100 C", &kOilVdoSender},
    {"beta", "any NTC by its R25 and B: sender oiltemp beta <R25> <B>", nullptr},
};
// James fits a 2-wire NTC (2026-12-14); Bosch style is the common one.
constexpr uint8_t kOilTempDefaultPreset = 0;

// --- Transmission temperature (NTC on AIN3, same pull-up rail as the others).
// James fits a GM-style 2-wire coolant-temperature sender (GM 12146312 /
// ACDelco 213-928, 3/8 NPT) in the gearbox oil (2026-12-21): the same curve as
// the oil temperature "gm" preset, so it shares that table. Gear oil on a
// 914 runs about 60-120 C; plausible -30 to 160 C like the oil sender.
constexpr resistive::ChannelConfig kTransGmSender = {
    kOilGmTable, sizeof(kOilGmTable) / sizeof(kOilGmTable[0]), true, kSenderPullUpOhms,
    150000.0f, 10.0f, -30.0f, 160.0f, -30.0f, 160.0f, 0.3f, 3};

constexpr resistive::Preset kTransTempPresets[] = {
    {"gm", "2-wire NTC, GM style: 3.5k at 20 C, 177 ohm at 100 C", &kTransGmSender},
    {"bosch", "2-wire NTC, Bosch style: 2.5k at 20 C, 186 ohm at 100 C", &kOilBoschSender},
    {"beta", "any NTC by its R25 and B: sender transtemp beta <R25> <B>", nullptr},
};
constexpr uint8_t kTransTempDefaultPreset = 0;

// --- Fuel level (float on a resistor; linear; 0 % empty, 100 % full).
// The float sloshes, so a slow filter (time constant about 5 s).

// Aftermarket standard: 240 ohm empty, 33 ohm full.
constexpr resistive::Point kFuel240Table[] = {{33.0f, 100.0f}, {240.0f, 0.0f}};
constexpr resistive::ChannelConfig kFuel240Sender = {
    kFuel240Table, 2, false, kSenderPullUpOhms, 400.0f, 10.0f, -10.0f, 110.0f, 0.0f, 100.0f,
    0.03f, 3};

// GM standard: 0 ohm empty, 90 ohm full. Empty is a dead short, so a wire
// shorted to ground cannot be told apart from an empty tank: short
// detection is off and a short reads empty.
constexpr resistive::Point kFuel090Table[] = {{0.0f, 0.0f}, {90.0f, 100.0f}};
constexpr resistive::ChannelConfig kFuel090Sender = {
    kFuel090Table, 2, false, kSenderPullUpOhms, 200.0f, 0.0f, -10.0f, 110.0f, 0.0f, 100.0f,
    0.03f, 3};

// VDO / European: 10 ohm empty, 180 ohm full.
constexpr resistive::Point kFuel10180Table[] = {{10.0f, 0.0f}, {180.0f, 100.0f}};
constexpr resistive::ChannelConfig kFuel10180Sender = {
    kFuel10180Table, 2, false, kSenderPullUpOhms, 400.0f, 3.0f, -10.0f, 110.0f, 0.0f, 100.0f,
    0.03f, 3};

constexpr resistive::Preset kFuelLevelPresets[] = {
    {"240-33", "aftermarket standard: 240 ohm empty, 33 ohm full", &kFuel240Sender},
    {"0-90", "GM standard: 0 ohm empty, 90 ohm full (a short reads empty)", &kFuel090Sender},
    {"10-180", "VDO / European: 10 ohm empty, 180 ohm full", &kFuel10180Sender},
};
// James: 240-33 or 0-90, not decided yet (2026-12-14). 240-33 keeps short
// detection, so it is the default until he picks.
constexpr uint8_t kFuelLevelDefaultPreset = 0;

static_assert(kOilTempDefaultPreset < sizeof(kOilTempPresets) / sizeof(kOilTempPresets[0]),
              "Oil temperature default preset out of range");
static_assert(kFuelLevelDefaultPreset < sizeof(kFuelLevelPresets) / sizeof(kFuelLevelPresets[0]),
              "Fuel level default preset out of range");
static_assert(kTransTempDefaultPreset < sizeof(kTransTempPresets) / sizeof(kTransTempPresets[0]),
              "Transmission temperature default preset out of range");

static_assert(kAdsInputOilTemp != kAdsInputFuelLevel && kAdsInputOilTemp != kAdsInputReference &&
                  kAdsInputFuelLevel != kAdsInputReference &&
                  kAdsInputTransTemp != kAdsInputOilTemp &&
                  kAdsInputTransTemp != kAdsInputFuelLevel &&
                  kAdsInputTransTemp != kAdsInputReference,
              "Each ADS1115 input does one job");
static_assert(kAdsInputOilTemp < 4 && kAdsInputFuelLevel < 4 && kAdsInputReference < 4 &&
                  kAdsInputTransTemp < 4,
              "The ADS1115 has inputs AIN0-AIN3");
static_assert(kSlowAdcIntervalMs * 1000u > 8000u, "Poll slower than one 128 SPS conversion");
static_assert(kSlowAdcIntervalMs * kSlowAdcInputs * 3u < kSignalMaxAgeVerySlowMs,
              "The fault debounce must finish before the signal goes stale");
static_assert(kSlowAdcIntervalMs * kSlowAdcInputs <= kFrameSlowPeriodMs,
              "Slow senders read less often than 0x104 is sent");
static_assert(kSlowAdcIntervalMs >= kSensorTaskPeriodMs, "Polls faster than the sensor task");

// ---------------------------------------------------------------------------
// Installed sensors (NVS settings, src/node_a/settings.*)
// ---------------------------------------------------------------------------
// A fresh board has only RPM installed; switch the others on as they are
// fitted (console `install`, or the dash Sensors screen over CAN).
constexpr uint16_t kDefaultInstalledMask = p914::sensor_channel::mask(p914::sensor_channel::kRpm);
// Bump when the settings blob layout changes: older blobs are then ignored
// and the defaults load (src/node_a/settings.cpp migrates versions 1 to 3).
// 2: thermocouple calibration added; 3: oil temperature and fuel level calibration;
// 4: oil temperature and fuel level sender presets (and the oil NTC R25/B).
constexpr uint8_t kSettingsVersion = 5;

// ---------------------------------------------------------------------------
// CAN commands to Node A (src/node_a/can_commands.*): the dash's "set installed"
// ---------------------------------------------------------------------------
// The can_rx task queues commands addressed to Node A; the console task
// carries them out (it is the only settings writer) and replies on 0x681.
// A full queue drops the command and counts it; the dash sends it again.
constexpr uint32_t kCanCmdQueueLen = 4;
// Shortest gap between two accepted set-installed commands. One sooner is
// answered "busy", so a stuck sender cannot wear out the NVS flash.
constexpr uint32_t kCanCmdMinIntervalMs = 250;
// At most one [CMD] console line per this period; the rest are counted.
constexpr uint32_t kCanCmdPrintIntervalMs = 1000;

// ---------------------------------------------------------------------------
// Serial console commands (src/node_a/console.*)
// ---------------------------------------------------------------------------
constexpr uint32_t kConsolePeriodMs = 50;
constexpr uint32_t kConsoleTaskStack = 4096;
constexpr uint32_t kConsoleTaskPrio = 1;
constexpr size_t kConsoleInputMax = 64;

// ---------------------------------------------------------------------------
// SD card logger (src/node_a/logger.*, logic in lib/p914_log)
// ---------------------------------------------------------------------------
// Every frame Node A sends or receives goes into the logger queue; the
// logger task writes them to the card as candump text, one file per boot.
// Producers never wait: when the queue is full the frame is dropped and
// counted. About 420 frames/s in loopback (each frame is seen sent and
// received), so the queue covers about 2.4 s of card stall.
constexpr uint32_t kLogQueueLen = 1024;
constexpr uint32_t kLogTaskPeriodMs = 100;
constexpr uint32_t kLogTaskStack = 8192;  // FatFs keeps long file names on the stack
constexpr uint32_t kLogTaskPrio = 1;
// Text is gathered in this buffer (PSRAM, allocated once at boot) and written
// in chunks of kLogWriteChunkBytes, or after kLogMaxWaitMs, whichever is first.
constexpr size_t kLogBufferBytes = 16384;
constexpr size_t kLogWriteChunkBytes = 4096;
constexpr uint32_t kLogMaxWaitMs = 500;
// Each call into the file is at most one 512-byte card sector, so the SD
// library only ever does single-block writes (see writeBuffer() in logger.cpp).
constexpr size_t kLogCardWriteBytes = 512;
// Mount-time card check: a scratch file of two clusters plus a sector, at
// most this big (a 32 KiB-cluster card would otherwise write 64.5 KiB).
constexpr uint32_t kLogCardCheckMaxBytes = 65536;
// Make the data safe on the card (fsync: data and file size committed) this
// often. A power cut loses at most this much plus the queue.
constexpr uint32_t kLogFlushIntervalMs = 1000;
// Start a new file inside one boot once a file reaches this size (or a
// quarter of a smaller card, canlog::maxFileBytes()).
constexpr uint64_t kLogMaxFileBytes = 64ull * 1024u * 1024u;
// Keep this much of the card free (or an eighth of a smaller card,
// canlog::reserveBytes()): below it the oldest log is deleted; with
// nothing left to delete, logging stops (logger state "error").
constexpr uint64_t kLogMinFreeBytes = 4ull * 1024u * 1024u;
// Re-check the free space after this many bytes written.
constexpr uint32_t kLogSpaceCheckBytes = 1024u * 1024u;
// Deleting old logs stops after about this long and goes on in the next logger
// cycle, so a long cleanup never holds up the queue or the 5 s task watchdog.
constexpr uint32_t kLogCleanupStepMs = 500;
// No card, or a card error: retry the mount after 1 s, doubling to 30 s.
constexpr uint32_t kLogRetryMinMs = 1000;
constexpr uint32_t kLogRetryMaxMs = 30000;
// SD card SPI clock (the card starts at 400 kHz; the SD library caps at 25 MHz).
constexpr uint32_t kSdSpiHz = 20000000;
// Wait at most this long for the SD bus mutex (the logger task; the garage
// Wi-Fi download uses kGarageCardLockMs).
constexpr uint32_t kSdLockTimeoutMs = 1000;
// Console summary of the logger, at most once per this period.
constexpr uint32_t kLogStatsPeriodMs = 5000;

static_assert(kLogWriteChunkBytes * 2 <= kLogBufferBytes, "Logger buffer must hold two chunks");
static_assert(kLogCardWriteBytes > 0 && kLogCardWriteBytes <= 512, "One card sector per write at most");
static_assert(kLogFlushIntervalMs >= kLogTaskPeriodMs && kLogMaxWaitMs >= kLogTaskPeriodMs,
              "Logger flush faster than its task runs");
static_assert(kLogCleanupStepMs <= 1000, "Cleanup step too long for the logger queue");

// ---------------------------------------------------------------------------
// Garage Wi-Fi: log download (src/node_a/garage_wifi.*, rules in lib/p914_garage).
// docs/wifi_service.md. The radio is off unless a garage session is open.
// ---------------------------------------------------------------------------
constexpr uint32_t kGarageTaskPeriodMs = 100;   // session rules and web requests
constexpr uint32_t kGarageTaskStack = 8192;     // web server, FatFs names, page text
constexpr uint32_t kGarageTaskPrio = 1;         // as low as the logger: never delays CAN or sensors
// A request waits this long for key off and engine stopped.
constexpr uint32_t kGarageRequestMs = 10u * 60u * 1000u;
// Key off and engine stopped this long before the radio starts.
constexpr uint32_t kGarageKeyOffSettleMs = 5000;
constexpr uint32_t kGarageEngineStoppedMs = 5000;
// A session ends after this long without a device, and never runs longer
// than kGarageMaxMs.
constexpr uint32_t kGarageIdleMs = 15u * 60u * 1000u;
constexpr uint32_t kGarageMaxMs = 60u * 60u * 1000u;
// Node C's speed (0x301) at or above this, fresh, ends or refuses a session.
constexpr uint16_t kGarageMovingKphX10 = 30;      // 3 km/h
constexpr uint32_t kGarageGpsFreshMs = 2000;
// Hotspot: default channel, one device at a time.
constexpr uint8_t kGarageDefaultChannel = 6;
// One phone or PC. A second place exists only for the node being updated:
// garage_wifi.cpp sends any other second device away.
constexpr uint8_t kGarageMaxDevices = 2;
// Web login: this many wrong passwords lock the page for kGarageLockoutMs.
constexpr uint8_t kGarageLoginStrikes = 5;
constexpr uint32_t kGarageLockoutMs = 15u * 60u * 1000u;
// In Wokwi (client mode) a web request counts as a connected device for this long.
constexpr uint32_t kGarageClientActiveMs = 60000;
// Downloads: piece size, SD bus lock per piece, and the longest one piece may
// wait for the card before the download is abandoned.
constexpr size_t kGarageChunkBytes = 4096;
constexpr uint32_t kGarageCardLockMs = 200;
constexpr uint32_t kGarageCardRetryMs = 1500;
// Web server socket timeouts (seconds). Ending a session waits for the web
// server to stop: at most one send timeout plus one card wait, which must
// stay well inside the 5 s task watchdog of the garage task.
constexpr uint16_t kGarageSocketTimeoutS = 2;
// Newest logs listed on the page.
constexpr size_t kGarageListMax = 40;
// Wokwi only (bench mode, `wifi on wokwi`): Wokwi's simulated open network.
constexpr const char* kGarageWokwiSsid = "Wokwi-GUEST";
constexpr uint8_t kGarageWokwiChannel = 6;

// Firmware updates (src/node_a/ota_update.*, docs/wifi_service.md step 2): a new
// firmware is kept once it has run this long with the board check passed and
// CAN up; if CAN has not started by kOtaGiveUpMs it is rolled back.
constexpr uint32_t kOtaConfirmMs = 60000;
constexpr uint32_t kOtaGiveUpMs = 120000;
// Print upload progress every this many bytes.
constexpr size_t kOtaProgressBytes = 256u * 1024u;
constexpr size_t kOtaSignatureBytes = 512;  // signature at the end of firmware_signed.bin
// Node B and Node E files wait in PSRAM (src/node_a/node_updates.*). Their app
// slots hold 6.5 MB; the PSRAM is shared with the log buffers.
constexpr size_t kNodeUpdateMaxBytes = 6u * 1024u * 1024u;

static_assert(kGarageIdleMs <= kGarageMaxMs, "Idle limit longer than the session limit");
static_assert(kGarageChunkBytes % 512 == 0, "Download pieces are whole card sectors");
static_assert(kGarageSocketTimeoutS * 1000u + kGarageCardRetryMs + kGarageCardLockMs < 4000u,
              "Stopping the web server could trip the 5 s task watchdog");
static_assert(kGarageTaskPrio <= kLogTaskPrio, "Garage Wi-Fi must not outrank the logger");

// ---------------------------------------------------------------------------
// Ignition sense and the latched telemetry supply (src/node_a/power_hold.*, rules in
// lib/p914_power, docs/wifi_service.md "As built (step 3)").
// ---------------------------------------------------------------------------
constexpr uint32_t kPowerTaskPeriodMs = 50;
constexpr uint32_t kPowerTaskStack = 4096;
constexpr uint32_t kPowerTaskPrio = 2;  // above the logger, below the sensors
// Ignition sense must read the same this many times in a row (200 ms).
constexpr uint8_t kIgnitionDebounceSamples = 4;
// At key-off, wait at most this long for the logger to close its file.
constexpr uint32_t kPowerLogCloseMs = 5000;
// A new firmware (after an update) must confirm within this, key off.
constexpr uint32_t kPowerOtaHoldMs = 150000;
// Longest hold for a garage session, a little above the session's own cap.
constexpr uint32_t kPowerGarageMaxMs = kGarageMaxMs + 2u * 60u * 1000u;
// MCP23008 I2C GPIO expander on the supply board (A2..A0 to GND). Its RESET
// pin is tied high on the board, never to the ESP32 reset, so the hold
// output stays as it is through a restart (needed after an update).
constexpr uint8_t kPowerExpanderAddress = 0x20;
constexpr uint8_t kPowerHoldBit = 0;  // GP0: hold the supply on (high)
// Retry a missing expander this often (it may be on a board not fitted yet).
constexpr uint32_t kPowerExpanderRetryMs = 2000;

static_assert(kOtaGiveUpMs < kPowerOtaHoldMs, "The hold must outlast the update's own give-up time");
static_assert(kOtaConfirmMs < kPowerOtaHoldMs, "The hold must outlast the update confirmation");
static_assert(kPowerGarageMaxMs > kGarageMaxMs, "The garage hold must outlast the session cap");
static_assert(kPowerExpanderAddress != kAds1115Address && kPowerExpanderAddress != kIna226Address,
              "I2C address clash");
static_assert(kBme280Address != kAds1115Address && kBme280Address != kPowerExpanderAddress &&
                  kBme280AltAddress != kAds1115Address && kBme280AltAddress != kPowerExpanderAddress,
              "I2C address clash");
static_assert(kPowerTaskPrio > kLogTaskPrio, "The power task must not wait behind the logger");

// ---------------------------------------------------------------------------
// Sensor registry
// ---------------------------------------------------------------------------
constexpr uint32_t kMaxSensors = 16;

// ---------------------------------------------------------------------------
// Node E: knock monitor (src/node_e/, logic in lib/p914_knock). Defaults
// below; the console changes them and saves them in NVS (key kNvsKeyKnock).
// See docs/architecture.md "Node E: knock monitor".
// ---------------------------------------------------------------------------
// Engine: 103 mm bore Type 4, four cylinders, so 180 crank degrees and one
// ignition pulse between sparks, two sparks per revolution.
constexpr float kKnockBoreMm = 103.0f;
constexpr float kKnockDegBetweenSparks = 180.0f;
constexpr float kKnockSparksPerRev = kRpmPulsesPerRev;

// Starting settings (James approved 2026-12-14).
constexpr float kKnockDefaultBandHz = 5480.0f;  // TPIC8101 setting nearest 5.4 kHz (103 mm bore)
constexpr float kKnockDefaultGain = 1.0f;
constexpr float kKnockDefaultWindowStartDeg = 20.0f;  // crank degrees after the spark
constexpr float kKnockDefaultWindowEndDeg = 80.0f;
constexpr float kKnockDefaultThreshold = 2.0f;  // x the learned background
constexpr float kKnockDefaultMinRpm = 1500.0f;
constexpr float kKnockDefaultMaxRpm = 7000.0f;
constexpr uint8_t kKnockSettingsVersion = 1;

// TPIC8101 clock: the ESP32 drives the chip's XIN with an 8 MHz square wave
// from LEDC, so the chip needs no crystal. Off in the Wokwi build: the model
// does not need it and an 8 MHz pin would slow the simulator down.
constexpr uint32_t kKnockChipClockHz = 8000000;
constexpr bool kKnockClockFromEsp32 = !kSimulator;
constexpr uint32_t kKnockSpiHz = 1000000;  // SPI mode 1, one byte per chip select

// Listening window on the INT/HOLD pin, made by the RMT peripheral so its
// timing does not depend on the task. One tick = 1 us; one RMT symbol holds
// at most 32767 ticks, which covers a full window down to 1000 rpm.
constexpr uint32_t kKnockRmtTickHz = 1000000;
constexpr uint32_t kKnockRmtMaxTicks = 32767;
constexpr uint32_t kKnockMinLeadUs = 100;  // skip a window that would open sooner than this
static_assert(60.0e6f / (1000.0f * kKnockSparksPerRev) * (kKnockDegBetweenSparks - 10.0f) /
                      kKnockDegBetweenSparks <
                  static_cast<float>(kKnockRmtMaxTicks),
              "A window at the lowest allowed rpm must fit one RMT symbol");
static_assert(kKnockDefaultWindowEndDeg < kKnockDegBetweenSparks - 10.0f,
              "The window must close well before the next spark");

constexpr uint32_t kKnockChipRetryMs = 2000;   // re-init a chip that stopped answering
constexpr uint32_t kKnockAliveCheckMs = 1000;  // ask the chip for its advanced-mode echo
constexpr uint32_t kKnockTaskWaitMs = 20;      // knock task wakes at least this often
constexpr uint32_t kKnockFramePeriodMs = 50;   // 0x110, 20 Hz
constexpr uint32_t kKnockDetailPeriodMs = 500; // 0x111, 2 Hz
constexpr uint32_t kKnockStatusPrintMs = 5000; // console summary
constexpr uint32_t kKnockTaskStack = 4096;
constexpr uint32_t kKnockTaskPrio = 6;         // above CAN: the window timing matters most
constexpr uint32_t kKnockFrameTaskStack = 4096;
constexpr uint32_t kKnockFrameTaskPrio = 3;
constexpr const char* kNvsKeyKnock = "knock";  // blob: knock settings (Node E only)

// ---------------------------------------------------------------------------
// Node F: GPS (BN-220 on UART1). Link timings are in lib/p914_gps LinkConfig.
// ---------------------------------------------------------------------------
constexpr uint32_t kGpsTaskPeriodMs = 10;
constexpr uint32_t kGpsTaskStack = 4096;
constexpr uint32_t kGpsTaskPrio = 4;
constexpr size_t kGpsRxBufferBytes = 1024;  // ~90 ms of 115200 baud; allocated once at boot
constexpr uint32_t kGpsMaxAgeMs = 500;      // an older solution is not sent
constexpr uint32_t kGpsPosPeriodMs = 100;   // 0x300, 10 Hz (also the frame task's tick)
constexpr uint32_t kGpsStatusPeriodMs = 200;  // 0x301, 5 Hz
constexpr uint32_t kGpsTimePeriodMs = 1000;   // 0x050, 1 Hz
constexpr uint32_t kGpsPrintPeriodMs = 5000;  // console summary
constexpr uint32_t kGpsFrameTaskStack = 4096;
constexpr uint32_t kGpsFrameTaskPrio = 3;

}  // namespace cfg
