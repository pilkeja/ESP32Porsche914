// main.cpp - P914 Telemetry Node A: firmware foundation + TWAI loopback test.
//
// Data flow: sensors -> SignalStore -> frame table -> CAN and the SD logger.
// See docs/architecture.md.
//
// Hardware gate: setup() runs the board check first. If it fails, live
// operation is blocked: no sensors start, only the heartbeat (state 3 fault)
// and the 0x1F0 diagnostics go out, and the console repeats why. If the CAN
// loopback itself failed, the node stays off the bus.
//
// Tasks (all periodic work uses vTaskDelayUntil; no delay()). Each one
// subscribes to the task watchdog and feeds it once per loop.
//   sensorTask    - sensor registry, then the frame scheduler
//   canRxTask     - blocks on the TWAI RX queue, rate-limited decoded summaries;
//                   queues commands for Node A (the dash's "set installed")
//   canHealthTask - logs TWAI state changes, runs bus-off recovery, dumps counters
//   console       - serial commands: installed sensors and calibration (NVS);
//                   also carries out queued CAN commands and replies on 0x681
//   logger        - SD card black box: every frame sent and received (lowest
//                   priority; producers never wait on it, see src/node_a/logger.*)
//   garage        - garage Wi-Fi session: radio off unless requested with the
//                   key off and the engine stopped; log download web page
//                   (src/node_a/garage_wifi.*, docs/wifi_service.md)
//
// SPI: each bus goes through SpiBus (src/node_a/spi_bus.*), which holds a mutex: the
// thermocouples on SPI2 (sensor task), the SD card on SPI3 (logger task).
// I2C: the ADS1115 (oil temperature, fuel level) and the optional BME280 and
// INA226 go through I2cBus
// (src/node_a/i2c_bus.*) the same way.
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <ota_image.h>
#include <p914_build_stamp.h>

#include "board_checks.h"
#include "boot_info.h"
#include "can_bus.h"
#include "can_commands.h"
#include "can_monitor.h"
#include "config.h"
#include "console.h"
#include "frame_table.h"
#include "garage_wifi.h"
#include "ota_update.h"
#include "power_hold.h"
#include "i2c_bus.h"
#include "sensors/air_sensor.h"
#include "logger.h"
#include "node_updates.h"
#include "pins.h"
#include "sensor_registry.h"
#include "sensors/analog_sensor.h"
#include "sensors/node_health_sensor.h"
#include "sensors/resistive_sensor.h"
#include "sensors/rpm_sensor.h"
#include "sensors/supply_sensor.h"
#include "sensors/thermocouple_sensor.h"
#include "settings.h"
#include "signal_store.h"
#include "spi_bus.h"

// Firmware updates (src/node_a/ota_update.*): Arduino-ESP32 would confirm a new
// firmware as soon as it starts. Node A confirms it itself, only after the
// board check passed and it ran 60 s with CAN up; until then any reset makes
// the bootloader go back to the previous firmware.
extern "C" bool verifyRollbackLater() { return true; }

namespace {

// This firmware's image record: an update file is accepted only if its
// record names the same node and chip and a newer build. The build number is
// the build time (tools/ota_tools.py writes p914_build_stamp.h).
constexpr ota::Record kImageRecord =
    ota::makeRecord("p914-node-a", "esp32s3", build_stamp::kUnixSeconds);

// Owned by the sensor task after setup(): registry, store and scheduler run
// in that one task, so they need no locks.
SensorRegistry g_registry;
SignalStore g_store;
FrameScheduler g_scheduler;
BootInfo g_boot;
RpmSensor g_rpm;

// One per row of src/node_a/analog_channels.cpp, in that order (the 5 V supply
// first, so the ratiometric senders see a fresh supply reading).
AnalogSensor g_supply(AnalogChannel::kSensorSupply);
AnalogSensor g_tps(AnalogChannel::kTps);
AnalogSensor g_map(AnalogChannel::kMap);
AnalogSensor g_oil(AnalogChannel::kOilPressure);
AnalogSensor g_fuel(AnalogChannel::kFuelPressure);
AnalogSensor g_afr(AnalogChannel::kAfr);
AnalogSensor g_batt(AnalogChannel::kBattery);
AnalogSensor* const g_analog[] = {&g_supply, &g_tps, &g_map, &g_oil, &g_fuel, &g_afr, &g_batt};
static_assert(sizeof(g_analog) / sizeof(g_analog[0]) == kAnalogChannelCount,
              "One AnalogSensor per analog channel");

// Thermocouples: one MAX31855K each on the SPI2 thermocouple bus, in the
// order of src/node_a/thermo_channels.cpp.
SpiBus g_thermo_bus(FSPI, "thermo");
ThermocoupleSensor g_cht1(ThermoChannel::kCht1, g_thermo_bus);
ThermocoupleSensor g_cht2(ThermoChannel::kCht2, g_thermo_bus);
ThermocoupleSensor g_egt1(ThermoChannel::kEgt1, g_thermo_bus);
ThermocoupleSensor g_egt2(ThermoChannel::kEgt2, g_thermo_bus);
ThermocoupleSensor* const g_thermo[] = {&g_cht1, &g_cht2, &g_egt1, &g_egt2};
static_assert(sizeof(g_thermo) / sizeof(g_thermo[0]) == kThermoChannelCount,
              "One ThermocoupleSensor per thermocouple channel");

// Slow resistive senders (oil temperature, fuel level) on the ADS1115, I2C0.
I2cBus g_i2c(Wire, "i2c0");
ResistiveSensor g_resistive(g_i2c);
// Air pressure, temperature and humidity (BME280) on the same bus: logged only.
AirSensor g_air(g_i2c);
// Volts and amps of the telemetry 12 V feed (INA226, optional), same bus.
SupplySensor g_feed(g_i2c);

logger::AirNote airNoteForLog() {
  const AirSensor::Snapshot s = g_air.snapshot();
  logger::AirNote n;
  n.valid = s.reading_valid && s.faults == SensorFault::kNone;
  n.press_hpa = s.press_hpa;
  n.temp_c = s.temp_c;
  n.has_humidity = s.has_humidity;
  n.humidity_pct = s.humidity_pct;
  return n;
}

// Board check result, written once in setup() before the tasks start.
bool g_blocked = false;
char g_board_summary[96] = {};

// Frame sink fan-out: every frame that goes to the bus is also logged. The
// logger push never waits (a full queue drops and counts).
bool emitFrame(const p914::CanFrame& frame) {
  const bool sent = can_bus::transmit(frame);
  if (sent) logger::push(frame, canlog::Direction::kTx, esp_timer_get_time());
  return sent;
}

bool engineTurning() { return g_rpm.engineTurning(); }

void subscribeWatchdog(const char* task_name) {
  const esp_err_t err = esp_task_wdt_add(nullptr);
  if (err != ESP_OK) {
    Serial.printf("WARNING: task '%s' could not subscribe to the watchdog: %s\r\n", task_name,
                  esp_err_to_name(err));
  }
}

void sensorTask(void*) {
  subscribeWatchdog("sensors");
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(cfg::kSensorTaskPeriodMs);
  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    esp_task_wdt_reset();
    const int64_t now_us = esp_timer_get_time();
    g_registry.poll(now_us, g_store);
    g_scheduler.run(now_us, g_store, &emitFrame);
  }
}

void canRxTask(void*) {
  subscribeWatchdog("can_rx");
  CanMonitor monitor;
  p914::CanFrame frame;
  for (;;) {
    esp_task_wdt_reset();
    // Event-driven: blocks on the driver's RX queue with a bounded timeout,
    // well inside the watchdog period.
    if (!can_bus::receive(frame, cfg::kCanRxWaitMs)) continue;
    const int64_t now_us = esp_timer_get_time();
    logger::push(frame, canlog::Direction::kRx, now_us);
    can_commands::onFrame(frame);
    garage_wifi::onFrame(frame, now_us);
    node_updates::onFrame(frame, static_cast<uint32_t>(now_us / 1000));
    monitor.onFrame(frame, now_us);
  }
}

// Heap health next to the [LOG] line, to show on a long run whether log
// rotation (the SD library's allocations, see CLAUDE.md) fragments memory.
// "lowest" is the allocator's low-water mark since boot. The largest free
// block has no such mark, so the smallest one seen at these prints is kept.
void printMemory() {
  static size_t smallest_block = SIZE_MAX;
  const size_t block = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
  if (block < smallest_block) smallest_block = block;
  Serial.printf("[MEM] internal free=%luKiB lowest=%luKiB largest_block=%luKiB "
                "smallest_largest_block=%luKiB | psram free=%luKiB lowest=%luKiB\r\n",
                static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024u),
                static_cast<unsigned long>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024u),
                static_cast<unsigned long>(block / 1024u),
                static_cast<unsigned long>(smallest_block / 1024u),
                static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024u),
                static_cast<unsigned long>(heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM) / 1024u));
}

void canHealthTask(void*) {
  subscribeWatchdog("can_health");
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(cfg::kCanHealthPeriodMs);
  const int64_t stats_period_us = static_cast<int64_t>(cfg::kCanStatsPeriodMs) * 1000;
  int64_t next_stats_us = esp_timer_get_time() + stats_period_us;

  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    esp_task_wdt_reset();
    can_bus::service();

    const int64_t now_us = esp_timer_get_time();
    if (now_us < next_stats_us) continue;
    next_stats_us += stats_period_us;

    // Plain counters written by the sensor task; a torn read only skews one
    // console line.
    const can_bus::Counters c = can_bus::counters();
    const SensorRegistry::Stats s = g_registry.stats();
    const FrameScheduler::Stats f = g_scheduler.stats();
    Serial.printf(
        "[CAN] state=%s tx=%lu tx_err=%lu tx_fail=%lu tx_unconf=%lu rx=%lu rx_drop=%lu | "
        "bus_off=%lu recovered=%lu | TEC=%lu REC=%lu bus_err=%lu | frames sent=%lu dropped=%lu | "
        "samples ok=%lu fail=%lu\r\n",
        can_bus::stateName(c.state), static_cast<unsigned long>(c.tx_queued),
        static_cast<unsigned long>(c.tx_errors), static_cast<unsigned long>(c.tx_failed),
        static_cast<unsigned long>(c.tx_unconfirmed),
        static_cast<unsigned long>(c.rx_frames), static_cast<unsigned long>(c.rx_dropped),
        static_cast<unsigned long>(c.bus_off_events), static_cast<unsigned long>(c.recoveries),
        static_cast<unsigned long>(c.tec), static_cast<unsigned long>(c.rec),
        static_cast<unsigned long>(c.bus_errors), static_cast<unsigned long>(f.frames_sent),
        static_cast<unsigned long>(f.frames_dropped), static_cast<unsigned long>(s.samples_ok),
        static_cast<unsigned long>(s.samples_failed));
    const logger::Stats l = logger::stats();
    Serial.printf("[LOG] state=%s (%s) file=LOG%05lu.LOG frames=%lu dropped=%lu bytes=%lu "
                  "free=%luKiB write_err=%lu deleted=%lu\r\n",
                  logger::stateName(l.state), logger::detailName(l.detail),
                  static_cast<unsigned long>(l.file_number),
                  static_cast<unsigned long>(l.frames_logged),
                  static_cast<unsigned long>(l.frames_dropped),
                  static_cast<unsigned long>(l.bytes_written),
                  static_cast<unsigned long>(l.free_kib),
                  static_cast<unsigned long>(l.write_errors),
                  static_cast<unsigned long>(l.files_deleted));
    printMemory();
    if (g_blocked) {
      Serial.printf("[BOARD] check FAILED (%s): live operation blocked. Fix the board, then "
                    "re-run the bring-up firmware.\r\n",
                    g_board_summary);
    }
  }
}

void initPsram() {
  // psramInit() is idempotent: the core already brings PSRAM up when
  // BOARD_HAS_PSRAM is set; this confirms it and reports the result.
  if (psramInit()) {
    Serial.printf("PSRAM OK: total=%lu free=%lu bytes\r\n",
                  static_cast<unsigned long>(ESP.getPsramSize()),
                  static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
  } else {
    Serial.println("WARNING: PSRAM not detected - continuing without it");
  }
}

void startTask(TaskFunction_t fn, const char* name, uint32_t stack, UBaseType_t prio) {
  if (xTaskCreatePinnedToCore(fn, name, stack, nullptr, prio, nullptr, ARDUINO_RUNNING_CORE) !=
      pdPASS) {
    Serial.printf("FATAL: could not create task '%s'\r\n", name);
  }
}

}  // namespace

void setup() {
  Serial.begin(cfg::kSerialBaud);
  Serial.println();
  Serial.println("=== P914 Telemetry Node A - RPM, analog, thermocouples, oil temp, fuel level, SD log / CAN Loopback ===");
  Serial.printf("Chip: %s rev %d | Flash: %lu bytes\r\n", ESP.getChipModel(),
                ESP.getChipRevision(), static_cast<unsigned long>(ESP.getFlashChipSize()));

  initPsram();

  g_boot = readBootInfo();
  Serial.printf("Boot #%lu, reset reason: %s (%u)%s\r\n",
                static_cast<unsigned long>(g_boot.boot_count),
                resetReasonName(g_boot.reset_reason), g_boot.reset_reason,
                g_boot.nvs_ok ? "" : " - NVS unavailable, boot counter not saved");
  Serial.printf("Protocol version %u, node %u, %s mode\r\n", p914::kProtocolVersion, cfg::kNodeId,
                cfg::kLiveMode ? "live" : "bench");

  settings::begin();
  Serial.printf("Settings: %s, installed sensors 0x%04X\r\n",
                settings::loadedFromNvs() ? "loaded from NVS" : "defaults (nothing saved yet)",
                static_cast<unsigned>(settings::installedMask()));

  // Board check before anything touches the bus or the sensors. The loop
  // task is subscribed to the watchdog while it runs.
  esp_task_wdt_add(nullptr);
  const selftest::Report board =
      board_checks::runBootCheck(g_boot, settings::installed(p914::sensor_channel::kBattery),
                                 settings::installed(p914::sensor_channel::kSensorSupply));
  esp_task_wdt_delete(nullptr);
  g_blocked = board.blocksLiveOperation();
  board_checks::listChecks(g_blocked ? board.failMask() : board.warnMask(), g_board_summary,
                           sizeof(g_board_summary));
  const bool can_hw_ok = (board.failMask() & p914::board_check::kCanLoopback) == 0;

  bool can_ok = false;
  if (can_hw_ok) {
    can_ok = can_bus::begin();
    Serial.printf("CAN: %s (%lu bit/s, TX=GPIO%u RX=GPIO%u, %s)\r\n",
                  can_ok ? "started" : "FAILED", static_cast<unsigned long>(cfg::kCanBitrate),
                  pins::kCanTx, pins::kCanRx,
                  cfg::kCanSelfTestLoopback ? "self-test loopback" : "normal");
  } else {
    Serial.println("CAN: NOT started - loopback check failed, staying off the bus");
  }

  // Built once here because it needs the boot info; lives for the whole run.
  static NodeHealthSensor health(g_registry, g_boot.reset_reason, g_boot.boot_count,
                                 board_checks::toCan(board, g_boot));
  g_registry.add(&health);
  // I2C starts even on a failed board: the supply hold expander shares it,
  // so the log still closes cleanly at key-off.
  const bool i2c_ok = g_i2c.begin(pins::kI2cSda, pins::kI2cScl, cfg::kI2cHz, cfg::kI2cTimeoutMs);
  if (g_blocked) {
    Serial.printf("LIVE OPERATION BLOCKED by the board check (%s). Sensors not started; only "
                  "the heartbeat (state 3 = fault) and 0x1F0 diagnostics are sent.\r\n",
                  g_board_summary);
  } else {
    g_registry.add(&g_rpm);
    for (AnalogSensor* a : g_analog) g_registry.add(a);
    // MISO pulled up: a missing MAX31855 then reads 0xFFFFFFFF (no response)
    // instead of a believable 0 C.
    // No MOSI pin (-1): the MAX31855 only sends, and GPIO 11 is the EGT2 chip select.
    const bool spi_ok = g_thermo_bus.begin(pins::kThermoSck, pins::kThermoMiso, -1, true);
    Serial.printf("Thermocouples: SPI2 %s (SCK=GPIO%u MISO=GPIO%u, no MOSI, %lu Hz), "
                  "CS CHT1=GPIO%u CHT2=GPIO%u EGT1=GPIO%u EGT2=GPIO%u\r\n",
                  spi_ok ? "started" : "FAILED", pins::kThermoSck, pins::kThermoMiso,
                  static_cast<unsigned long>(cfg::kThermoSpiHz), pins::kCsCht1, pins::kCsCht2,
                  pins::kCsEgt1, pins::kCsEgt2);
    for (ThermocoupleSensor* t : g_thermo) g_registry.add(t);
    Serial.printf("Oil temp / fuel level / trans temp: I2C0 %s (SDA=GPIO%u SCL=GPIO%u, %lu Hz), ADS1115 at "
                  "0x%02X\r\n",
                  i2c_ok ? "started" : "FAILED", pins::kI2cSda, pins::kI2cScl,
                  static_cast<unsigned long>(cfg::kI2cHz), cfg::kAds1115Address);
    g_registry.add(&g_resistive);
    Serial.printf("Air: BME280 looked for at I2C 0x%02X / 0x%02X (logged, not shown on the dash)\r\n",
                  cfg::kBme280Address, cfg::kBme280AltAddress);
    g_registry.add(&g_air);
    Serial.printf("12 V feed: INA226 looked for at I2C 0x%02X (optional; type 'ina')\r\n",
                  cfg::kIna226Address);
    g_registry.add(&g_feed);
  }

  const int64_t now_us = esp_timer_get_time();
  const size_t ready = g_registry.initAll(now_us);
  Serial.printf("Sensors: %u/%u initialized\r\n", static_cast<unsigned>(ready),
                static_cast<unsigned>(g_registry.count()));
  if (!g_blocked) {
    Serial.printf("RPM: GPIO%u, %.1f pulses/rev, stopped after %lu ms without a pulse\r\n",
                  pins::kRpmIn, static_cast<double>(cfg::kRpmPulsesPerRev),
                  static_cast<unsigned long>(cfg::kRpmZeroTimeoutMs));
  }
  if (!g_blocked) {
    Serial.println("Analog: type 'sensors' for the list, 'help' for commands. Channels not "
                   "installed are sent as not fitted.");
  }
  g_scheduler.setDiagnosticsOnly(g_blocked);
  g_scheduler.begin(now_us);
  Serial.printf("Frame table: %u frames\r\n", static_cast<unsigned>(frame_table::frameCount()));

  // SD logger: runs even when live operation is blocked, so the diagnostics
  // frames of a failed board are recorded too.
  const bool log_ok = logger::begin(g_boot.boot_count, g_boot.reset_reason,
                                    resetReasonName(g_boot.reset_reason));
  Serial.printf("SD logger: %s (SPI3 SCK=GPIO%u MOSI=GPIO%u MISO=GPIO%u CS=GPIO%u)\r\n",
                log_ok ? "started, looking for a card" : "FAILED to start", pins::kSdSck,
                pins::kSdMosi, pins::kSdMiso, pins::kSdCs);
  logger::setAirNoteSource(&airNoteForLog);
  startTask(logger::task, "logger", cfg::kLogTaskStack, cfg::kLogTaskPrio);


  // A new firmware that failed the board check rolls back here; otherwise it
  // is confirmed by the garage task after 60 s.
  ota_update::begin(kImageRecord, !g_blocked, can_ok);

  // Garage Wi-Fi: the radio stays off until `wifi on` and the session rules
  // allow it. A board that failed its check never turns the radio on.
  node_updates::begin(&emitFrame);
  garage_wifi::begin(!g_blocked, &engineTurning);
  startTask(garage_wifi::task, "garage", cfg::kGarageTaskStack, cfg::kGarageTaskPrio);

  // Ignition sense and the latched supply: tells the logger when to record
  // and holds the supply after key-off (log close, update, garage session).
  power_hold::begin(g_i2c);
  startTask(power_hold::task, "power", cfg::kPowerTaskStack, cfg::kPowerTaskPrio);

  can_commands::begin(&emitFrame, &engineTurning);
  startTask(canRxTask, "can_rx", cfg::kCanRxTaskStack, cfg::kCanRxTaskPrio);
  startTask(canHealthTask, "can_health", cfg::kCanHealthTaskStack, cfg::kCanHealthTaskPrio);
  startTask(sensorTask, "sensors", cfg::kSensorTaskStack, cfg::kSensorTaskPrio);
  console::begin(g_analog, kAnalogChannelCount, g_thermo, kThermoChannelCount, &g_resistive,
                 g_blocked ? nullptr : &g_air, g_blocked ? nullptr : &g_feed);
  startTask(console::task, "console", cfg::kConsoleTaskStack, cfg::kConsoleTaskPrio);
}

void loop() {
  // All work runs in dedicated tasks; free the Arduino loop task.
  vTaskDelete(nullptr);
}
