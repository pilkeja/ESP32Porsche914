#include "gps_receiver.h"

#include <Arduino.h>
#include <HardwareSerial.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>

#include "../node_a/config.h"
#include "../node_a/pins.h"

namespace gps_receiver {

namespace {

HardwareSerial& g_port = Serial1;
gps::Parser g_parser;  // used only by the GPS task
gps::Link g_link;      // used only by the GPS task

// Shared with snapshot() under the spinlock: the task writes, others copy.
portMUX_TYPE g_lock = portMUX_INITIALIZER_UNLOCKED;
gps::NavPvt g_pvt;
bool g_has_pvt = false;
uint32_t g_pvt_ms = 0;
gps::LinkState g_state = gps::LinkState::kProbeFast;
bool g_faulty = false;
uint32_t g_baud = 0;
uint32_t g_setups = 0;
uint32_t g_losses = 0;
uint32_t g_checksum_errors = 0;

uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

void apply(const gps::Action& a) {
  if (a.baud != 0) {
    g_port.flush();  // let a pending setup message finish at the old rate
    g_port.updateBaudRate(a.baud);
  }
  if (a.send != gps::SetupStep::kNone) {
    uint8_t buf[gps::kMaxSetupFrame];
    const size_t n = g_link.buildStep(a.send, buf, sizeof(buf));
    if (n > 0) g_port.write(buf, n);  // the UART driver buffers it; never blocks long
  }
}

void publish(bool new_pvt, uint32_t now_ms) {
  portENTER_CRITICAL(&g_lock);
  if (new_pvt) {
    g_pvt = g_parser.navPvt();
    g_has_pvt = true;
    g_pvt_ms = now_ms;
  }
  g_state = g_link.state();
  g_faulty = g_link.faulty();
  g_baud = g_link.baud();
  g_setups = g_link.setups();
  g_losses = g_link.losses();
  g_checksum_errors = g_parser.checksumErrors();
  portEXIT_CRITICAL(&g_lock);
}

void gpsTask(void*) {
  if (esp_task_wdt_add(nullptr) != ESP_OK) {
    Serial.println("WARNING: task 'gps' could not subscribe to the watchdog");
  }
  apply(g_link.start(nowMs()));
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(cfg::kGpsTaskPeriodMs);
  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    esp_task_wdt_reset();
    bool new_pvt = false;
    // At most one RX buffer's worth per cycle, so a stuck line cannot hog the task.
    for (size_t i = 0; i < cfg::kGpsRxBufferBytes && g_port.available() > 0; ++i) {
      const int c = g_port.read();
      if (c < 0) break;
      const gps::Event e = g_parser.feed(static_cast<uint8_t>(c));
      if (e == gps::Event::kNone) continue;
      if (e == gps::Event::kNavPvt) new_pvt = true;
      apply(g_link.onEvent(e, g_parser.ackClass(), g_parser.ackId(), nowMs()));
    }
    const uint32_t now = nowMs();
    apply(g_link.tick(now));
    publish(new_pvt, now);
  }
}

}  // namespace

bool begin() {
  g_port.setRxBufferSize(cfg::kGpsRxBufferBytes);
  g_port.begin(gps::LinkConfig().fast_baud, SERIAL_8N1, pins::gps_node::kGpsRx,
               pins::gps_node::kGpsTx);
  return xTaskCreatePinnedToCore(gpsTask, "gps", cfg::kGpsTaskStack, nullptr, cfg::kGpsTaskPrio,
                                 nullptr, ARDUINO_RUNNING_CORE) == pdPASS;
}

Snapshot snapshot() {
  Snapshot s;
  const uint32_t now = nowMs();
  portENTER_CRITICAL(&g_lock);
  s.pvt = g_pvt;
  s.has_pvt = g_has_pvt;
  s.pvt_age_ms = g_has_pvt ? now - g_pvt_ms : UINT32_MAX;
  s.link = g_state;
  s.faulty = g_faulty;
  s.baud = g_baud;
  s.setups = g_setups;
  s.losses = g_losses;
  s.checksum_errors = g_checksum_errors;
  portEXIT_CRITICAL(&g_lock);
  return s;
}

}  // namespace gps_receiver
