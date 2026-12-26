// main.cpp - P914 Node F: GPS.
//
// Reads the Beitian BN-220 and puts time, position and speed on the bus:
// 0x050 (time, 1 Hz), 0x300 (position, 10 Hz), 0x301 (speed, heading,
// satellites and fix, 5 Hz) and its heartbeat 0x706. See docs/node_f_gps.md.
//
// Same board and the same board self-test as Node A: the boot check runs
// first, and a failed check blocks live operation (heartbeat state 3 only).
//
// Tasks (periodic work uses vTaskDelayUntil; every task feeds the watchdog):
//   gps        - BN-220 UART, setup and parsing (src/node_f/gps_receiver.*)
//   frames     - 0x050, 0x300, 0x301, heartbeat, console summary
//   can_rx     - drains received frames (Node F listens to nothing yet)
//   can_health - bus-off recovery with backoff
#include <Arduino.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>

#include <gps.h>
#include <p914_can.h>

#include "../node_a/board_checks.h"
#include "../shared/boot_info.h"
#include "../shared/can_bus.h"
#include "../node_a/config.h"
#include "../node_a/pins.h"
#include "gps_receiver.h"

namespace {

BootInfo g_boot;

// Written once in setup() before the tasks start.
bool g_blocked = false;
bool g_gps_started = false;
char g_board_summary[96] = {};

void subscribeWatchdog(const char* task_name) {
  if (esp_task_wdt_add(nullptr) != ESP_OK) {
    Serial.printf("WARNING: task '%s' could not subscribe to the watchdog\r\n", task_name);
  }
}

// The GPS talks and its last solution is recent enough to send.
bool isLive(const gps_receiver::Snapshot& g) {
  return g.has_pvt && g.pvt_age_ms <= cfg::kGpsMaxAgeMs && g.link == gps::LinkState::kRunning;
}

p914::NodeState nodeState(const gps_receiver::Snapshot& g) {
  if (g_blocked) return p914::NodeState::kFault;
  return !g_gps_started || g.faulty ? p914::NodeState::kDegraded : p914::NodeState::kRunning;
}

// Transmit failures are counted by the CAN driver.
void sendPosition(const gps_receiver::Snapshot& g) {
  p914::GpsPos pos;  // not available without a fix
  if (isLive(g) && gps::hasFix(g.pvt)) {
    pos.lat_e7 = g.pvt.lat_e7;
    pos.lon_e7 = g.pvt.lon_e7;
  }
  p914::CanFrame f;
  p914::packGpsPos(pos, f);
  can_bus::transmit(f);
}

void sendStatus(const gps_receiver::Snapshot& g, uint8_t seq) {
  p914::GpsStatus st;  // everything not available while no GPS data arrives
  if (isLive(g)) {
    st.sats = g.pvt.num_sv;
    st.fix_type = gps::canFixType(g.pvt);
    if (gps::hasFix(g.pvt)) {
      st.speed_kph_x10 = gps::speedKphX10(g.pvt);
      st.heading_x10 = gps::headingX10(g.pvt);
    }
  }
  st.seq = seq;
  p914::CanFrame f;
  p914::packGpsStatus(st, f);
  can_bus::transmit(f);
}

void sendTime(const gps_receiver::Snapshot& g, uint8_t seq) {
  p914::TimeSync ts;
  if (isLive(g) && gps::timeValid(g.pvt)) {
    // The solution's time plus how long ago it arrived.
    const uint32_t ms_total = gps::milliseconds(g.pvt) + g.pvt_age_ms;
    ts.unix_s = gps::unixSeconds(g.pvt) + ms_total / 1000;
    ts.ms = static_cast<uint16_t>(ms_total % 1000);
    ts.time_source = p914::time_source::kGps;
  }
  ts.seq = seq;
  p914::CanFrame f;
  p914::packTimeSync(ts, f);
  can_bus::transmit(f);
}

void sendHeartbeat(const gps_receiver::Snapshot& g) {
  p914::Heartbeat hb;
  hb.uptime_s = static_cast<uint32_t>(esp_timer_get_time() / 1000000);
  hb.node_state = nodeState(g);
  hb.reset_reason = g_boot.reset_reason;
  hb.node_specific = static_cast<uint8_t>(g_boot.boot_count & 0xFF);
  p914::CanFrame f;
  p914::packHeartbeat(cfg::kNodeId, hb, f);
  can_bus::transmit(f);
}

void printSummary(const gps_receiver::Snapshot& g) {
  if (g_blocked) {
    Serial.printf("[BOARD] check FAILED (%s): live operation blocked. Fix the board, then "
                  "re-run the bring-up firmware.\r\n",
                  g_board_summary);
    return;
  }
  const bool live = isLive(g);
  const bool fix = live && gps::hasFix(g.pvt);
  char speed[12] = "--";
  if (fix) {
    const uint16_t kph = gps::speedKphX10(g.pvt);
    snprintf(speed, sizeof(speed), "%u.%u", kph / 10u, kph % 10u);
  }
  Serial.printf("[GPS] link=%s baud=%lu fix=%s sats=%u speed=%s km/h lat=%.6f lon=%.6f "
                "time=%s setups=%lu lost=%lu ck_err=%lu\r\n",
                gps::linkStateName(g.link), static_cast<unsigned long>(g.baud),
                !live ? "--" : !fix ? "none" : gps::canFixType(g.pvt) == 3 ? "3D" : "2D",
                live ? g.pvt.num_sv : 0u, speed,
                fix ? static_cast<double>(g.pvt.lat_e7) / 1e7 : 0.0,
                fix ? static_cast<double>(g.pvt.lon_e7) / 1e7 : 0.0,
                live && gps::timeValid(g.pvt) ? "ok" : "--", static_cast<unsigned long>(g.setups),
                static_cast<unsigned long>(g.losses),
                static_cast<unsigned long>(g.checksum_errors));
}

void frameTask(void*) {
  subscribeWatchdog("frames");
  constexpr uint32_t kStatusEvery = cfg::kGpsStatusPeriodMs / cfg::kGpsPosPeriodMs;
  constexpr uint32_t kTimeEvery = cfg::kGpsTimePeriodMs / cfg::kGpsPosPeriodMs;
  constexpr uint32_t kHeartbeatEvery = cfg::kHeartbeatIntervalMs / cfg::kGpsPosPeriodMs;
  constexpr uint32_t kPrintEvery = cfg::kGpsPrintPeriodMs / cfg::kGpsPosPeriodMs;
  static_assert(kStatusEvery > 0 && kTimeEvery > 0 && kHeartbeatEvery > 0 && kPrintEvery > 0,
                "Frame periods");
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(cfg::kGpsPosPeriodMs);
  uint8_t seq_status = 0;
  uint8_t seq_time = 0;
  uint32_t ticks = 0;
  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    esp_task_wdt_reset();
    ++ticks;
    const gps_receiver::Snapshot g = gps_receiver::snapshot();
    if (!g_blocked) {
      sendPosition(g);
      if (ticks % kStatusEvery == 0) sendStatus(g, seq_status++);
      if (ticks % kTimeEvery == 0) sendTime(g, seq_time++);
    }
    if (ticks % kHeartbeatEvery == 0) sendHeartbeat(g);
    if (ticks % kPrintEvery == 0) printSummary(g);
  }
}

void canRxTask(void*) {
  subscribeWatchdog("can_rx");
  p914::CanFrame frame;
  for (;;) {
    esp_task_wdt_reset();
    can_bus::receive(frame, cfg::kCanRxWaitMs);  // nothing to act on: keep the queue empty
  }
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
    const can_bus::Counters c = can_bus::counters();
    Serial.printf("[CAN] state=%s tx=%lu tx_err=%lu rx=%lu rx_drop=%lu | bus_off=%lu "
                  "recovered=%lu | TEC=%lu REC=%lu\r\n",
                  can_bus::stateName(c.state), static_cast<unsigned long>(c.tx_queued),
                  static_cast<unsigned long>(c.tx_errors), static_cast<unsigned long>(c.rx_frames),
                  static_cast<unsigned long>(c.rx_dropped),
                  static_cast<unsigned long>(c.bus_off_events),
                  static_cast<unsigned long>(c.recoveries), static_cast<unsigned long>(c.tec),
                  static_cast<unsigned long>(c.rec));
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
  Serial.println("=== P914 Node F - GPS ===");
  Serial.printf("Chip: %s rev %d | Flash: %lu bytes\r\n", ESP.getChipModel(),
                ESP.getChipRevision(), static_cast<unsigned long>(ESP.getFlashChipSize()));
  if (!psramInit()) Serial.println("WARNING: PSRAM not detected");

  g_boot = readBootInfo();
  Serial.printf("Boot #%lu, reset reason: %s (%u)%s\r\n",
                static_cast<unsigned long>(g_boot.boot_count),
                resetReasonName(g_boot.reset_reason), g_boot.reset_reason,
                g_boot.nvs_ok ? "" : " - NVS unavailable, boot counter not saved");
  Serial.printf("Protocol version %u, node %u, %s mode\r\n", p914::kProtocolVersion, cfg::kNodeId,
                cfg::kLiveMode ? "live" : "bench");

  // Board check before anything touches the bus. Node F has no supply monitors.
  esp_task_wdt_add(nullptr);
  const selftest::Report board = board_checks::runBootCheck(g_boot, false, false);
  esp_task_wdt_delete(nullptr);
  g_blocked = board.blocksLiveOperation();
  board_checks::listChecks(g_blocked ? board.failMask() : board.warnMask(), g_board_summary,
                           sizeof(g_board_summary));

  bool can_ok = false;
  if ((board.failMask() & p914::board_check::kCanLoopback) == 0) {
    can_ok = can_bus::begin();
    Serial.printf("CAN: %s (%lu bit/s, TX=GPIO%u RX=GPIO%u, %s)\r\n", can_ok ? "started" : "FAILED",
                  static_cast<unsigned long>(cfg::kCanBitrate), pins::kCanTx, pins::kCanRx,
                  cfg::kCanSelfTestLoopback ? "self-test loopback" : "normal");
  } else {
    Serial.println("CAN: NOT started - loopback check failed, staying off the bus");
  }

  if (g_blocked) {
    Serial.printf("LIVE OPERATION BLOCKED by the board check (%s). GPS not started; only the "
                  "heartbeat (state 3 = fault) is sent.\r\n",
                  g_board_summary);
  } else {
    g_gps_started = gps_receiver::begin();
    Serial.printf("GPS: %s (UART1 RX=GPIO%u TX=GPIO%u; looking at 115200, then 9600 baud)\r\n",
                  g_gps_started ? "started" : "FAILED to start", pins::gps_node::kGpsRx,
                  pins::gps_node::kGpsTx);
  }

  // Without a started driver receive() returns at once, so no RX task then.
  if (can_ok) startTask(canRxTask, "can_rx", cfg::kCanRxTaskStack, cfg::kCanRxTaskPrio);
  startTask(canHealthTask, "can_health", cfg::kCanHealthTaskStack, cfg::kCanHealthTaskPrio);
  startTask(frameTask, "frames", cfg::kGpsFrameTaskStack, cfg::kGpsFrameTaskPrio);
}

void loop() {
  // All work runs in dedicated tasks; free the Arduino loop task.
  vTaskDelete(nullptr);
}
