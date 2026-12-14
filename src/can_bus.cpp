#include "can_bus.h"

#include <atomic>

#include <esp_log.h>
#include <freertos/FreeRTOS.h>

// The installed toolchain (Arduino-ESP32 4.x / ESP-IDF 6.x) marks the legacy
// driver/twai.h deprecated in favour of esp_twai.h. The legacy API is still
// fully supported and is used intentionally here; silence only that #warning.
#ifndef CONFIG_TWAI_SUPPRESS_DEPRECATE_WARN
#define CONFIG_TWAI_SUPPRESS_DEPRECATE_WARN 1
#endif
#include <driver/twai.h>

#include "config.h"
#include "pins.h"

static_assert(cfg::kCanBitrate == 500000,
              "can_bus.cpp uses TWAI_TIMING_CONFIG_500KBITS; update the preset");

namespace can_bus {
namespace {

const char* TAG = "can_bus";

std::atomic<uint32_t> g_tx_queued{0};
std::atomic<uint32_t> g_tx_errors{0};
std::atomic<uint32_t> g_rx_frames{0};
std::atomic<uint32_t> g_bus_off_events{0};
std::atomic<uint32_t> g_recoveries{0};
std::atomic<bool> g_installed{false};

constexpr uint32_t kAlerts = TWAI_ALERT_BUS_OFF | TWAI_ALERT_BUS_RECOVERED |
                             TWAI_ALERT_ERR_PASS | TWAI_ALERT_ERR_ACTIVE |
                             TWAI_ALERT_ABOVE_ERR_WARN | TWAI_ALERT_RX_QUEUE_FULL |
                             TWAI_ALERT_RX_FIFO_OVERRUN | TWAI_ALERT_TX_FAILED;

State toState(twai_state_t s) {
  switch (s) {
    case TWAI_STATE_RUNNING: return State::kRunning;
    case TWAI_STATE_BUS_OFF: return State::kBusOff;
    case TWAI_STATE_RECOVERING: return State::kRecovering;
    case TWAI_STATE_STOPPED:
    default: return State::kStopped;
  }
}

}  // namespace

bool begin() {
  const twai_mode_t mode =
      cfg::kCanSelfTestLoopback ? TWAI_MODE_NO_ACK : TWAI_MODE_NORMAL;

  twai_general_config_t g_config = TWAI_GENERAL_CONFIG_DEFAULT(
      static_cast<gpio_num_t>(pins::kCanTx), static_cast<gpio_num_t>(pins::kCanRx), mode);
  g_config.tx_queue_len = cfg::kCanTxQueueLen;
  g_config.rx_queue_len = cfg::kCanRxQueueLen;
  g_config.alerts_enabled = kAlerts;

  const twai_timing_config_t t_config = TWAI_TIMING_CONFIG_500KBITS();
  const twai_filter_config_t f_config = TWAI_FILTER_CONFIG_ACCEPT_ALL();

  esp_err_t err = twai_driver_install(&g_config, &t_config, &f_config);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "twai_driver_install failed: %s", esp_err_to_name(err));
    return false;
  }
  g_installed = true;

  err = twai_start();
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "twai_start failed: %s", esp_err_to_name(err));
    return false;
  }

  ESP_LOGI(TAG, "TWAI started: %lu bit/s, TX=GPIO%u RX=GPIO%u, mode=%s",
           static_cast<unsigned long>(cfg::kCanBitrate), pins::kCanTx, pins::kCanRx,
           cfg::kCanSelfTestLoopback ? "NO_ACK+self-rx (loopback)" : "NORMAL");
  return true;
}

bool transmit(const CanFrame& frame) {
  if (!g_installed || frame.dlc > TWAI_FRAME_MAX_DLC) {
    ++g_tx_errors;
    return false;
  }

  twai_message_t msg = {};
  msg.identifier = frame.id;
  msg.data_length_code = frame.dlc;
  msg.extd = frame.extended ? 1 : 0;
  msg.rtr = frame.rtr ? 1 : 0;
  msg.self = cfg::kCanSelfTestLoopback ? 1 : 0;  // self-reception request
  for (uint8_t i = 0; i < frame.dlc; ++i) msg.data[i] = frame.data[i];

  const esp_err_t err = twai_transmit(&msg, pdMS_TO_TICKS(cfg::kCanTxTimeoutMs));
  if (err != ESP_OK) {
    ++g_tx_errors;
    return false;
  }
  ++g_tx_queued;
  return true;
}

bool receive(CanFrame& out, uint32_t timeout_ms) {
  if (!g_installed) return false;

  twai_message_t msg;
  if (twai_receive(&msg, pdMS_TO_TICKS(timeout_ms)) != ESP_OK) return false;

  out.id = msg.identifier;
  out.extended = msg.extd != 0;
  out.rtr = msg.rtr != 0;
  out.dlc = msg.data_length_code > TWAI_FRAME_MAX_DLC ? TWAI_FRAME_MAX_DLC
                                                      : msg.data_length_code;
  for (uint8_t i = 0; i < 8; ++i) out.data[i] = (i < out.dlc && !out.rtr) ? msg.data[i] : 0;
  ++g_rx_frames;
  return true;
}

void service() {
  if (!g_installed) return;

  uint32_t alerts = 0;
  if (twai_read_alerts(&alerts, 0) == ESP_OK) {
    if (alerts & TWAI_ALERT_ABOVE_ERR_WARN) ESP_LOGW(TAG, "Error counter above warning limit");
    if (alerts & TWAI_ALERT_ERR_PASS) ESP_LOGW(TAG, "Controller is error-passive");
    if (alerts & TWAI_ALERT_ERR_ACTIVE) ESP_LOGI(TAG, "Controller is error-active");
    if (alerts & TWAI_ALERT_TX_FAILED) ESP_LOGW(TAG, "Transmission failed");
    if (alerts & TWAI_ALERT_RX_QUEUE_FULL) ESP_LOGW(TAG, "RX queue full - frame lost");
    if (alerts & TWAI_ALERT_RX_FIFO_OVERRUN) ESP_LOGW(TAG, "RX FIFO overrun");
    if (alerts & TWAI_ALERT_BUS_OFF) {
      ++g_bus_off_events;
      ESP_LOGE(TAG, "BUS-OFF detected");
    }
    if (alerts & TWAI_ALERT_BUS_RECOVERED) ESP_LOGI(TAG, "Bus recovery complete");
  }

  // State-driven recovery: robust even if an alert was coalesced or missed.
  twai_status_info_t status;
  if (twai_get_status_info(&status) != ESP_OK) return;

  if (status.state == TWAI_STATE_BUS_OFF) {
    if (twai_initiate_recovery() == ESP_OK) {
      ESP_LOGW(TAG, "Initiated bus-off recovery (waiting for 128x11 recessive bits)");
    }
  } else if (status.state == TWAI_STATE_STOPPED) {
    // After recovery the driver lands in STOPPED; restart it.
    if (twai_start() == ESP_OK) {
      ++g_recoveries;
      ESP_LOGI(TAG, "TWAI restarted after recovery");
    }
  }
}

Counters counters() {
  Counters c = {};
  c.tx_queued = g_tx_queued;
  c.tx_errors = g_tx_errors;
  c.rx_frames = g_rx_frames;
  c.bus_off_events = g_bus_off_events;
  c.recoveries = g_recoveries;
  c.state = State::kUninstalled;

  twai_status_info_t status;
  if (g_installed && twai_get_status_info(&status) == ESP_OK) {
    c.hw_tx_failed = status.tx_failed_count;
    c.hw_rx_missed = status.rx_missed_count;
    c.hw_rx_overrun = status.rx_overrun_count;
    c.hw_bus_errors = status.bus_error_count;
    c.tec = status.tx_error_counter;
    c.rec = status.rx_error_counter;
    c.state = toState(status.state);
  }
  return c;
}

const char* stateName(State s) {
  switch (s) {
    case State::kStopped: return "STOPPED";
    case State::kRunning: return "RUNNING";
    case State::kBusOff: return "BUS_OFF";
    case State::kRecovering: return "RECOVERING";
    case State::kUninstalled: return "UNINSTALLED";
  }
  return "?";
}

}  // namespace can_bus
