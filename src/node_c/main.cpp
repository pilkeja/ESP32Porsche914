// main.cpp - P914 Node C (LILYGO T-SIM7000G): GPS, cellular, immobilizer.
//
// Steps 1-3 of docs/node_c.md: board check at every boot, CAN with bus-off
// recovery, the 1 Hz heartbeat 0x703, the BN-220 GPS (0x050 time, 0x300
// position, 0x301 speed and fix) and the immobilizer (relay, ignition sense,
// relay feedback, hidden button, USB console). The modem / SMS is step 4.
//
// Safety: the relay drive pin is driven low first thing in setup() (it also
// has an external 10k pull-down). Only the immobilizer task drives it, and
// only by the rule in lib/p914_immob: never while the key was already on,
// never from anything received over CAN. A failed board check keeps the node
// out of live operation: the immobilizer does not start, the relay stays
// off, only the heartbeat (state 3 = fault) goes out, and the console repeats
// why.
//
// Tasks (periodic work uses vTaskDelayUntil; each task feeds the watchdog):
//   canRxTask     - drains the TWAI RX queue, counts heartbeats from other nodes
//   canHealthTask - TWAI state changes, bus-off recovery, counters every 5 s
//   heartbeatTask - 0x703 once a second
//   frameTask     - GPS frames 0x300 (10 Hz), 0x301 (5 Hz), 0x050 (1 Hz)
//   gps           - BN-220 UART, setup and parsing (src/node_c/gps_receiver.*)
//   immob         - immobilizer, 10 ms (src/node_c/immobilizer_task.*)
//   console       - USB console commands (src/node_c/console.*)
#include <Arduino.h>

#include <atomic>

#include <esp_heap_caps.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>

#include <p914_can.h>

#include "board_checks.h"
#include "boot_info.h"
#include "can_bus.h"
#include "config.h"
#include "console.h"
#include "gps_receiver.h"
#include "immobilizer_task.h"
#include "pins.h"

namespace {

BootInfo g_boot;

// Written once in setup() before the tasks start.
bool g_blocked = false;
bool g_degraded = false;
bool g_can_ok = false;
bool g_gps_started = false;
bool g_immob_started = false;
char g_board_summary[96] = {};

// Heartbeats heard from other nodes (bit n = node n). Written by canRxTask,
// read by canHealthTask for the console.
std::atomic<uint32_t> g_nodes_heard{0};
std::atomic<uint32_t> g_heartbeats_rx{0};

void subscribeWatchdog(const char* task_name) {
  const esp_err_t err = esp_task_wdt_add(nullptr);
  if (err != ESP_OK) {
    Serial.printf("WARNING: task '%s' could not subscribe to the watchdog: %s\r\n", task_name,
                  esp_err_to_name(err));
  }
}

p914::NodeState nodeState() {
  if (g_blocked) return p914::NodeState::kFault;
  if (g_degraded || !g_can_ok) return p914::NodeState::kDegraded;
  if (g_gps_started && gps_receiver::snapshot().faulty) return p914::NodeState::kDegraded;
  if (!g_immob_started || immobilizer_task::snapshot().fault != immob::Fault::kNone) {
    return p914::NodeState::kDegraded;
  }
  return p914::NodeState::kRunning;
}

void heartbeatTask(void*) {
  subscribeWatchdog("heartbeat");
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(cfg::kHeartbeatIntervalMs);
  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    esp_task_wdt_reset();
    p914::Heartbeat hb;
    hb.uptime_s = static_cast<uint32_t>(esp_timer_get_time() / 1000000);
    hb.node_state = nodeState();
    hb.reset_reason = g_boot.reset_reason;
    hb.node_specific = cfg::kHeartbeatNodeSpecificNa;
    p914::CanFrame f;
    p914::packHeartbeat(cfg::kNodeId, hb, f);
    can_bus::transmit(f);  // failures are counted by the driver
  }
}

// A solution is "current" while it is younger than kGpsMaxAgeMs.
bool current(const gps_receiver::Snapshot& g) {
  return g.has_pvt && g.pvt_age_ms <= cfg::kGpsMaxAgeMs;
}

void frameTask(void*) {
  subscribeWatchdog("frames");
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(cfg::kFrameTaskPeriodMs);
  uint32_t elapsed_ms = 0;
  uint8_t status_seq = 0;
  uint8_t time_seq = 0;
  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    esp_task_wdt_reset();
    elapsed_ms += cfg::kFrameTaskPeriodMs;
    const gps_receiver::Snapshot g = gps_receiver::snapshot();
    const bool live = current(g) && g.link == gps::LinkState::kRunning;
    const bool fix = live && gps::hasFix(g.pvt);
    p914::CanFrame f;

    if (elapsed_ms % cfg::kFrameGpsPosPeriodMs == 0) {
      p914::GpsPos pos;  // not available unless there is a current fix
      if (fix) {
        pos.lat_e7 = g.pvt.lat_e7;
        pos.lon_e7 = g.pvt.lon_e7;
      }
      p914::packGpsPos(pos, f);
      can_bus::transmit(f);
    }
    if (elapsed_ms % cfg::kFrameGpsStatusPeriodMs == 0) {
      p914::GpsStatus st;  // speed/heading 0xFFFF, sats/fix 0xFF when not live
      if (live) {
        st.sats = g.pvt.num_sv;
        st.fix_type = gps::canFixType(g.pvt);
      }
      if (fix) {
        st.speed_kph_x10 = gps::speedKphX10(g.pvt);
        st.heading_x10 = gps::headingX10(g.pvt);
      }
      const immobilizer_task::Snapshot im = immobilizer_task::snapshot();
      // Status only. Bit 7 (cellular link) stays clear until the modem (step 4).
      st.immobilizer_state =
          im.running
              ? p914::immobilizerState(static_cast<p914::ImmobilizerMode>(im.can_mode), false)
              : cfg::kImmobilizerStateNa;
      st.seq = status_seq++;
      p914::packGpsStatus(st, f);
      can_bus::transmit(f);
    }
    if (elapsed_ms % cfg::kFrameTimeSyncPeriodMs == 0) {
      elapsed_ms = 0;
      p914::TimeSync ts;
      if (live && gps::timeValid(g.pvt)) {
        // The solution's time plus how long ago it arrived.
        const uint32_t ms_total = gps::milliseconds(g.pvt) + g.pvt_age_ms;
        ts.unix_s = gps::unixSeconds(g.pvt) + ms_total / 1000;
        ts.ms = static_cast<uint16_t>(ms_total % 1000);
        ts.time_source = p914::time_source::kGps;
      }
      ts.seq = time_seq++;
      p914::packTimeSync(ts, f);
      can_bus::transmit(f);
    }
  }
}

void canRxTask(void*) {
  subscribeWatchdog("can_rx");
  p914::CanFrame frame;
  for (;;) {
    esp_task_wdt_reset();
    if (!can_bus::receive(frame, cfg::kCanRxWaitMs)) continue;
    uint8_t node = 0;
    p914::Heartbeat hb;
    if (p914::decodeHeartbeat(frame, node, hb)) {
      ++g_heartbeats_rx;
      g_nodes_heard |= (1u << node);
    }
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
    char nodes[12] = {};
    size_t used = 0;
    const uint32_t heard = g_nodes_heard;
    for (uint8_t n = 1; n <= p914::kNodeMax && used + 2 < sizeof(nodes); ++n) {
      if (heard & (1u << n)) nodes[used++] = static_cast<char>('A' + n - 1);
    }
    if (g_gps_started) {
      const gps_receiver::Snapshot g = gps_receiver::snapshot();
      const bool live = current(g) && g.link == gps::LinkState::kRunning;
      const bool fix = live && gps::hasFix(g.pvt);
      char speed[12] = "--";
      if (fix) {
        const uint16_t kph = gps::speedKphX10(g.pvt);
        snprintf(speed, sizeof(speed), "%u.%u", kph / 10u, kph % 10u);
      }
      Serial.printf("[GPS] link=%s baud=%lu fix=%s sats=%u speed=%s km/h lat=%.6f lon=%.6f "
                    "time=%s setups=%lu lost=%lu ck_err=%lu\r\n",
                    gps::linkStateName(g.link), static_cast<unsigned long>(g.baud),
                    !live ? "--" : fix ? (gps::canFixType(g.pvt) == 3 ? "3D" : "2D") : "none",
                    live ? g.pvt.num_sv : 0u, speed,
                    fix ? static_cast<double>(g.pvt.lat_e7) / 1e7 : 0.0,
                    fix ? static_cast<double>(g.pvt.lon_e7) / 1e7 : 0.0,
                    live && gps::timeValid(g.pvt) ? "ok" : "--",
                    static_cast<unsigned long>(g.setups), static_cast<unsigned long>(g.losses),
                    static_cast<unsigned long>(g.checksum_errors));
    }
    Serial.printf(
        "[NODE C] state=%u relay=%s | CAN %s tx=%lu tx_err=%lu tx_fail=%lu tx_unconf=%lu "
        "rx=%lu rx_drop=%lu bus_off=%lu recovered=%lu TEC=%lu REC=%lu | heartbeats rx=%lu "
        "from [%s]\r\n",
        static_cast<unsigned>(nodeState()), immobilizer_task::snapshot().relay_on ? "ON" : "OFF",
        can_bus::stateName(c.state),
        static_cast<unsigned long>(c.tx_queued), static_cast<unsigned long>(c.tx_errors),
        static_cast<unsigned long>(c.tx_failed), static_cast<unsigned long>(c.tx_unconfirmed),
        static_cast<unsigned long>(c.rx_frames), static_cast<unsigned long>(c.rx_dropped),
        static_cast<unsigned long>(c.bus_off_events), static_cast<unsigned long>(c.recoveries),
        static_cast<unsigned long>(c.tec), static_cast<unsigned long>(c.rec),
        static_cast<unsigned long>(g_heartbeats_rx.load()), nodes);
    if (g_blocked) {
      Serial.printf("[BOARD] check FAILED (%s): live operation blocked, relay held off. Fix the "
                    "board, then re-run the Node C bring-up firmware.\r\n",
                    g_board_summary);
    }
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
  // Kill relay off before anything else (docs/node_c.md: relay off = car runs).
  pinMode(pins::kRelayDrive, OUTPUT);
  digitalWrite(pins::kRelayDrive, LOW);

  Serial.begin(cfg::kSerialBaud);
  Serial.println();
  Serial.println("=== P914 Node C - GPS / cellular / immobilizer (step 3: immobilizer) ===");
  Serial.printf("Chip: %s rev %d | Flash: %lu bytes | PSRAM: %lu bytes\r\n", ESP.getChipModel(),
                ESP.getChipRevision(), static_cast<unsigned long>(ESP.getFlashChipSize()),
                static_cast<unsigned long>(ESP.getPsramSize()));

  g_boot = readBootInfo();
  Serial.printf("Boot #%lu, reset reason: %s (%u)%s\r\n",
                static_cast<unsigned long>(g_boot.boot_count), resetReasonName(g_boot.reset_reason),
                g_boot.reset_reason,
                g_boot.nvs_ok ? "" : " - NVS unavailable, boot counter not saved");
  Serial.printf("Protocol version %u, node %u (C), %s mode%s\r\n", p914::kProtocolVersion,
                cfg::kNodeId, cfg::kLiveMode ? "live" : "bench",
                cfg::kSimulator ? " (Wokwi build)" : "");

  esp_task_wdt_add(nullptr);
  const selftest::Report board = board_checks::runBootCheck(g_boot);
  esp_task_wdt_delete(nullptr);
  g_blocked = board.blocksLiveOperation();
  g_degraded = board.verdict() == p914::BoardVerdict::kPassWithWarnings;
  board_checks::listChecks(g_blocked ? board.failMask() : board.warnMask(), g_board_summary,
                           sizeof(g_board_summary));

  const bool can_hw_ok = (board.failMask() & p914::board_check::kCanLoopback) == 0;
  if (can_hw_ok) {
    g_can_ok = can_bus::begin();
    Serial.printf("CAN: %s (%lu bit/s, TX=GPIO%u RX=GPIO%u, %s)\r\n",
                  g_can_ok ? "started" : "FAILED", static_cast<unsigned long>(cfg::kCanBitrate),
                  pins::kCanTx, pins::kCanRx,
                  cfg::kCanSelfTestLoopback ? "self-test loopback" : "normal");
  } else {
    Serial.println("CAN: NOT started - loopback check failed, staying off the bus");
  }

  if (g_blocked) {
    Serial.printf("LIVE OPERATION BLOCKED by the board check (%s). Relay held off; only the "
                  "heartbeat (state 3 = fault) is sent.\r\n",
                  g_board_summary);
  }
  if (!g_blocked) {
    g_gps_started = gps_receiver::begin();
    Serial.printf("GPS: %s (UART2 RX=GPIO%u TX=GPIO%u; looking at 115200, then 9600 baud)\r\n",
                  g_gps_started ? "started" : "FAILED to start", pins::kGpsRx, pins::kGpsTx);
    const bool power_on = g_boot.reset_reason == selftest::reset::kPowerOn;
    g_immob_started = immobilizer_task::begin(g_gps_started, power_on);
    if (!g_immob_started) {
      Serial.println("Immobilizer: FAILED to start - relay held OFF, the car can run");
    }
    if (!console::begin()) Serial.println("Console: FAILED to start");
    Serial.println("Console: type 'help' for the immobilizer commands");
  } else {
    Serial.println("Relay: OFF (GPIO23 low). Immobilizer not started: board check failed.");
  }

  if (g_can_ok) {
    startTask(canRxTask, "can_rx", cfg::kCanRxTaskStack, cfg::kCanRxTaskPrio);
    startTask(heartbeatTask, "heartbeat", cfg::kHeartbeatTaskStack, cfg::kHeartbeatTaskPrio);
    if (!g_blocked) startTask(frameTask, "frames", cfg::kFrameTaskStack, cfg::kFrameTaskPrio);
  }
  startTask(canHealthTask, "can_health", cfg::kCanHealthTaskStack, cfg::kCanHealthTaskPrio);
}

void loop() {
  // All work runs in tasks; free the Arduino loop task.
  vTaskDelete(nullptr);
}
