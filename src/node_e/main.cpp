// main.cpp - P914 Node E: knock monitor.
//
// Two piezo knock sensors (bank 1 = cylinders 1-2, bank 2 = 3-4) on a
// TPIC8101, listening in a crank-angle window after every spark. Sends 0x110
// (knock, 20 Hz), 0x111 (detail, 2 Hz) and its heartbeat 0x705. Monitor only:
// it never changes timing and never cuts anything. See docs/architecture.md
// "Node E: knock monitor".
//
// Same board and the same board self-test as Node A: the boot check runs
// first, and a failed check blocks live operation (heartbeat state 3 only).
//
// Tasks (periodic work uses vTaskDelayUntil; every task feeds the watchdog):
//   knock      - woken by each spark: read the last window, arm the next
//   frames     - 0x110, 0x111, heartbeat, console summary
//   can_rx     - drains received frames; passes on firmware offers from Node A
//   can_health - bus-off recovery with backoff
//   console    - knock status and settings, Wi-Fi password for updates
//   update     - firmware updates through Node A (src/node_update); radio off otherwise
#include <Arduino.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>

#include <ota_image.h>
#include <p914_build_stamp.h>
#include <p914_can.h>

#include "../node_a/board_checks.h"
#include "../node_a/boot_info.h"
#include "../node_a/can_bus.h"
#include "../node_a/config.h"
#include "../node_a/pins.h"
#include "../node_update/node_update.h"
#include "knock_console.h"
#include "knock_sensor.h"
#include "knock_settings.h"

// A new firmware is confirmed by src/node_update after 60 s of clean running,
// not by Arduino-ESP32 at start; until then a reset brings the old one back.
extern "C" bool verifyRollbackLater() { return true; }

namespace {

// Update files are accepted only for this node, this chip and a newer build.
constexpr ota::Record kImageRecord =
    ota::makeRecord("p914-node-e", "esp32s3", build_stamp::kUnixSeconds);

KnockSensor g_knock;
BootInfo g_boot;
bool g_blocked = false;
char g_board_summary[96] = {};
uint32_t g_frames_sent = 0;     // frame task only
uint32_t g_frames_dropped = 0;  // frame task only

void subscribeWatchdog(const char* task_name) {
  if (esp_task_wdt_add(nullptr) != ESP_OK) {
    Serial.printf("WARNING: task '%s' could not subscribe to the watchdog\r\n", task_name);
  }
}

void send(const p914::CanFrame& f) {
  if (can_bus::transmit(f)) {
    ++g_frames_sent;
  } else {
    ++g_frames_dropped;
  }
}

p914::NodeState nodeState(const KnockSensor::Snapshot& k) {
  if (g_blocked) return p914::NodeState::kFault;
  for (const knock::BankStatus& b : k.bank) {
    if (b.state == p914::SignalState::kFault) return p914::NodeState::kDegraded;
  }
  if (k.diag_bits & p914::knock_diag::kClockFault) return p914::NodeState::kDegraded;
  return p914::NodeState::kRunning;
}

const char* levelWord(p914::KnockLevel l) {
  switch (l) {
    case p914::KnockLevel::kNone:
      return "none";
    case p914::KnockLevel::kKnock:
      return "KNOCK";
    case p914::KnockLevel::kHeavy:
      return "HEAVY";
    case p914::KnockLevel::kUnknown:
      break;
  }
  return "n/a";
}

void frameTask(void*) {
  subscribeWatchdog("frames");
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(cfg::kKnockFramePeriodMs);
  uint8_t seq_knock = 0;
  uint8_t seq_detail = 0;
  uint32_t ticks = 0;
  uint32_t last_missed = 0;
  constexpr uint32_t kDetailEvery = cfg::kKnockDetailPeriodMs / cfg::kKnockFramePeriodMs;
  constexpr uint32_t kHeartbeatEvery = cfg::kHeartbeatIntervalMs / cfg::kKnockFramePeriodMs;
  constexpr uint32_t kPrintEvery = cfg::kKnockStatusPrintMs / cfg::kKnockFramePeriodMs;
  static_assert(kDetailEvery > 0 && kHeartbeatEvery > 0 && kPrintEvery > 0, "Frame periods");

  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    esp_task_wdt_reset();
    ++ticks;
    p914::CanFrame f;
    const KnockSensor::Snapshot k = g_blocked ? g_knock.peek() : g_knock.takeFrame();

    if (!g_blocked) {
      p914::Knock m;
      for (uint8_t b = 0; b < knock::kBanks; ++b) {
        const bool usable = k.bank[b].state == p914::SignalState::kOk;
        (b == 0 ? m.ratio1_x10 : m.ratio2_x10) = usable ? k.peak_x10[b] : p914::kNaU8;
      }
      m.events1 = k.events[0];
      m.events2 = k.events[1];
      m.level = k.level;
      m.threshold_x10 = k.threshold_x10;
      m.bank1_state = k.bank[0].state;
      m.bank2_state = k.bank[1].state;
      m.seq = seq_knock++;
      p914::packKnock(m, f);
      send(f);
    }

    if (!g_blocked && ticks % kDetailEvery == 0) {
      p914::KnockDetail d;
      for (uint8_t b = 0; b < knock::kBanks; ++b) {
        const knock::BankStatus& bs = k.bank[b];
        const bool known = bs.state != p914::SignalState::kNotFitted && !bs.learning;
        (b == 0 ? d.background1 : d.background2) =
            known ? p914::encodeU16(bs.background, 1.0f) : p914::kNaU16;
      }
      d.rpm = k.rpm > 0.0f ? p914::encodeU16(k.rpm, 1.0f) : p914::kNaU16;
      d.diag_bits = k.diag_bits;
      if (k.missed != last_missed) d.diag_bits |= p914::knock_diag::kWindowMissed;
      last_missed = k.missed;
      d.seq = seq_detail++;
      p914::packKnockDetail(d, f);
      send(f);
    }

    if (ticks % kHeartbeatEvery == 0) {
      p914::Heartbeat hb;
      hb.uptime_s = static_cast<uint32_t>(esp_timer_get_time() / 1000000);
      hb.node_state = nodeState(k);
      hb.reset_reason = g_boot.reset_reason;
      hb.node_specific = static_cast<uint8_t>(g_boot.boot_count & 0xFF);
      p914::packHeartbeat(cfg::kNodeId, hb, f);
      send(f);
    }

    if (ticks % kPrintEvery == 0) {
      if (g_blocked) {
        Serial.printf("[BOARD] check FAILED (%s): live operation blocked. Fix the board, then "
                      "re-run the bring-up firmware.\r\n",
                      g_board_summary);
      } else {
        Serial.printf("[KNOCK] level=%s rpm=%.0f %s | bank1 %s bg=%.0f ev=%u | bank2 %s bg=%.0f "
                      "ev=%u | chip=%s windows=%lu missed=%lu | frames sent=%lu dropped=%lu\r\n",
                      levelWord(k.level), static_cast<double>(k.rpm),
                      k.monitoring ? "monitoring" : "idle", p914::stateName(k.bank[0].state),
                      static_cast<double>(k.bank[0].background), k.events[0],
                      p914::stateName(k.bank[1].state), static_cast<double>(k.bank[1].background),
                      k.events[1], k.chip_ok ? "ok" : "NO ANSWER",
                      static_cast<unsigned long>(k.windows), static_cast<unsigned long>(k.missed),
                      static_cast<unsigned long>(g_frames_sent),
                      static_cast<unsigned long>(g_frames_dropped));
      }
    }
  }
}

void canRxTask(void*) {
  subscribeWatchdog("can_rx");
  p914::CanFrame frame;
  for (;;) {
    esp_task_wdt_reset();
    // Only a firmware offer from Node A matters here; nothing received may
    // change timing or cut anything.
    if (can_bus::receive(frame, cfg::kCanRxWaitMs)) node_update::onFrame(frame);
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

// This node's own evidence for an update: no sparks on its ignition input.
bool engineStopped() { return !(g_knock.peek().rpm > 0.0f); }

void startTask(TaskFunction_t fn, const char* name, uint32_t stack, UBaseType_t prio,
               void* arg = nullptr) {
  if (xTaskCreatePinnedToCore(fn, name, stack, arg, prio, nullptr, ARDUINO_RUNNING_CORE) != pdPASS) {
    Serial.printf("FATAL: could not create task '%s'\r\n", name);
  }
}

}  // namespace

void setup() {
  Serial.begin(cfg::kSerialBaud);
  Serial.println();
  Serial.println("=== P914 Node E - knock monitor ===");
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

  knock_settings::begin();
  Serial.printf("Knock settings: %s\r\n",
                knock_settings::loadedFromNvs() ? "loaded from NVS" : "defaults (nothing saved yet)");

  // Board check before anything touches the bus. Node E has no supply monitors.
  esp_task_wdt_add(nullptr);
  const selftest::Report board = board_checks::runBootCheck(g_boot, false, false);
  esp_task_wdt_delete(nullptr);
  g_blocked = board.blocksLiveOperation();
  board_checks::listChecks(g_blocked ? board.failMask() : board.warnMask(), g_board_summary,
                           sizeof(g_board_summary));
  const bool can_hw_ok = (board.failMask() & p914::board_check::kCanLoopback) == 0;

  bool can_ok = false;
  if (can_hw_ok) {
    can_ok = can_bus::begin();
    Serial.printf("CAN: %s (%lu bit/s, TX=GPIO%u RX=GPIO%u, %s)\r\n", can_ok ? "started" : "FAILED",
                  static_cast<unsigned long>(cfg::kCanBitrate), pins::kCanTx, pins::kCanRx,
                  cfg::kCanSelfTestLoopback ? "self-test loopback" : "normal");
  } else {
    Serial.println("CAN: NOT started - loopback check failed, staying off the bus");
  }

  if (g_blocked) {
    Serial.printf("LIVE OPERATION BLOCKED by the board check (%s). Knock monitor not started; only "
                  "the heartbeat (state 3 = fault) is sent.\r\n",
                  g_board_summary);
  } else {
    const bool ok = g_knock.begin();
    Serial.printf("Knock: ignition GPIO%u, TPIC8101 SPI2 SCK=GPIO%u MISO=GPIO%u MOSI=GPIO%u "
                  "CS=GPIO%u, INT/HOLD=GPIO%u, clock %s%s\r\n",
                  pins::knock_node::kIgnitionIn, pins::knock_node::kSpiSck,
                  pins::knock_node::kSpiMiso, pins::knock_node::kSpiMosi, pins::knock_node::kCs,
                  pins::knock_node::kIntHold,
                  cfg::kKnockClockFromEsp32 ? "8 MHz on GPIO16" : "off (simulator)",
                  ok ? "" : " - SOME PARTS FAILED, see above");
    startTask(&KnockSensor::task, "knock", cfg::kKnockTaskStack, cfg::kKnockTaskPrio, &g_knock);
    knock_console::begin(&g_knock);
    startTask(knock_console::task, "console", cfg::kConsoleTaskStack, cfg::kConsoleTaskPrio);
    Serial.println("Type 'knock' for the status, 'help' for commands.");
  }

  node_update::Config update;
  update.node = cfg::kNodeId;
  update.board_ok = !g_blocked;
  update.can_ok = can_ok;
  update.send = &can_bus::transmit;
  update.safe = &engineStopped;
  node_update::begin(kImageRecord, update);
  startTask(node_update::task, "update", node_update::kTaskStack, node_update::kTaskPrio);

  // Without a started driver receive() returns at once, so no RX task then.
  if (can_ok) startTask(canRxTask, "can_rx", cfg::kCanRxTaskStack, cfg::kCanRxTaskPrio);
  startTask(canHealthTask, "can_health", cfg::kCanHealthTaskStack, cfg::kCanHealthTaskPrio);
  startTask(frameTask, "frames", cfg::kKnockFrameTaskStack, cfg::kKnockFrameTaskPrio);
}

void loop() {
  // All work runs in dedicated tasks; free the Arduino loop task.
  vTaskDelete(nullptr);
}
