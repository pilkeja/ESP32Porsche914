// main.cpp - P914 Telemetry Node A: core firmware spine + TWAI loopback test.
//
// Tasks (all periodic work uses vTaskDelayUntil; no delay()):
//   sensorTask    - drives SensorRegistry, transmits produced CAN frames
//   canRxTask     - blocks on the TWAI RX queue, logs every received frame
//   canHealthTask - services TWAI alerts / bus-off recovery, dumps counters
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>

#include "can_bus.h"
#include "config.h"
#include "pins.h"
#include "sensor_registry.h"
#include "sensors/heartbeat_sensor.h"

namespace {

SensorRegistry g_registry;
HeartbeatSensor g_heartbeat;

bool sendFrame(const CanFrame& frame) { return can_bus::transmit(frame); }

void sensorTask(void*) {
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(cfg::kSensorTaskPeriodMs);
  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    g_registry.poll(esp_timer_get_time(), &sendFrame);
  }
}

void canRxTask(void*) {
  CanFrame frame;
  for (;;) {
    // Event-driven: blocks on the driver's RX queue with a bounded timeout.
    if (!can_bus::receive(frame, cfg::kCanRxWaitMs)) continue;

    uint32_t uptime_s, heap_kib, psram_kib;
    if (HeartbeatSensor::decode(frame, uptime_s, heap_kib, psram_kib)) {
      Serial.printf("[RX] 0x%03lX HEARTBEAT uptime=%lus heap=%luKiB psram=%luKiB\n",
                    static_cast<unsigned long>(frame.id), static_cast<unsigned long>(uptime_s),
                    static_cast<unsigned long>(heap_kib), static_cast<unsigned long>(psram_kib));
      continue;
    }

    Serial.printf("[RX] 0x%0*lX %s dlc=%u :", frame.extended ? 8 : 3,
                  static_cast<unsigned long>(frame.id), frame.rtr ? "RTR" : "DATA",
                  frame.dlc);
    for (uint8_t i = 0; i < frame.dlc && !frame.rtr; ++i) Serial.printf(" %02X", frame.data[i]);
    Serial.println();
  }
}

void canHealthTask(void*) {
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(cfg::kCanHealthPeriodMs);
  const int64_t stats_period_us = static_cast<int64_t>(cfg::kCanStatsPeriodMs) * 1000;
  int64_t next_stats_us = esp_timer_get_time() + stats_period_us;

  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    can_bus::service();

    const int64_t now_us = esp_timer_get_time();
    if (now_us < next_stats_us) continue;
    next_stats_us += stats_period_us;

    const can_bus::Counters c = can_bus::counters();
    const SensorRegistry::Stats& s = g_registry.stats();
    Serial.printf(
        "[CAN] state=%s tx=%lu tx_err=%lu rx=%lu | bus_off=%lu recovered=%lu | "
        "TEC=%lu REC=%lu hw_tx_fail=%lu rx_miss=%lu bus_err=%lu | sensor ok=%lu fail=%lu\n",
        can_bus::stateName(c.state), static_cast<unsigned long>(c.tx_queued),
        static_cast<unsigned long>(c.tx_errors), static_cast<unsigned long>(c.rx_frames),
        static_cast<unsigned long>(c.bus_off_events), static_cast<unsigned long>(c.recoveries),
        static_cast<unsigned long>(c.tec), static_cast<unsigned long>(c.rec),
        static_cast<unsigned long>(c.hw_tx_failed),
        static_cast<unsigned long>(c.hw_rx_missed + c.hw_rx_overrun),
        static_cast<unsigned long>(c.hw_bus_errors), static_cast<unsigned long>(s.reads_ok),
        static_cast<unsigned long>(s.reads_failed));
  }
}

void initPsram() {
  // psramInit() is idempotent: the core already brings PSRAM up when
  // BOARD_HAS_PSRAM is set; this confirms it and reports the result.
  if (psramInit()) {
    Serial.printf("PSRAM OK: total=%lu free=%lu bytes\n",
                  static_cast<unsigned long>(ESP.getPsramSize()),
                  static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
  } else {
    Serial.println("WARNING: PSRAM not detected - continuing without it");
  }
}

void startTask(TaskFunction_t fn, const char* name, uint32_t stack, UBaseType_t prio) {
  if (xTaskCreatePinnedToCore(fn, name, stack, nullptr, prio, nullptr, ARDUINO_RUNNING_CORE) !=
      pdPASS) {
    Serial.printf("FATAL: could not create task '%s'\n", name);
  }
}

}  // namespace

void setup() {
  Serial.begin(cfg::kSerialBaud);
  Serial.println();
  Serial.println("=== P914 Telemetry Node A - Core Spine / CAN Loopback ===");
  Serial.printf("Chip: %s rev %d | Flash: %lu bytes\n", ESP.getChipModel(),
                ESP.getChipRevision(), static_cast<unsigned long>(ESP.getFlashChipSize()));

  initPsram();

  const bool can_ok = can_bus::begin();
  Serial.printf("CAN: %s (%lu bit/s, TX=GPIO%u RX=GPIO%u, %s)\n", can_ok ? "started" : "FAILED",
                static_cast<unsigned long>(cfg::kCanBitrate), pins::kCanTx, pins::kCanRx,
                cfg::kCanSelfTestLoopback ? "NO_ACK self-test loopback" : "normal");

  g_registry.add(&g_heartbeat);
  const size_t ready = g_registry.initAll();
  Serial.printf("Sensors: %u/%u initialized\n", static_cast<unsigned>(ready),
                static_cast<unsigned>(g_registry.count()));

  startTask(canRxTask, "can_rx", cfg::kCanRxTaskStack, cfg::kCanRxTaskPrio);
  startTask(canHealthTask, "can_health", cfg::kCanHealthTaskStack, cfg::kCanHealthTaskPrio);
  startTask(sensorTask, "sensors", cfg::kSensorTaskStack, cfg::kSensorTaskPrio);
}

void loop() {
  // All work runs in dedicated tasks; free the Arduino loop task.
  vTaskDelete(nullptr);
}
