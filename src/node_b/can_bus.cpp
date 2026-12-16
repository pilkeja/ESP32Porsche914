// Node B copy of src/node_a/can_bus.cpp (same code, built against Node B's config.h and pins.h).
// Keep it in step with Node A until the driver moves into a shared library.
#include "can_bus.h"

#include <stddef.h>

#include <atomic>

#include <esp_attr.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <esp_twai.h>
#include <esp_twai_onchip.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>

#include "config.h"
#include "pins.h"

namespace can_bus {

using p914::CanFrame;

namespace {

const char* TAG = "can_bus";

// The esp_twai driver keeps a pointer to every queued twai_frame_t (and its
// data buffer) until on_tx_done fires, so frames cannot live on the caller's
// stack. They come from this fixed pool; free slot indices sit in g_tx_free.
struct TxSlot {
  twai_frame_t frame;  // must stay first: on_tx_done gives back &frame
  uint8_t data[TWAI_FRAME_MAX_LEN];
  std::atomic<bool> in_use;
};
static_assert(offsetof(TxSlot, frame) == 0, "TxSlot::frame must be the first member");
static_assert(cfg::kCanTxQueueLen > 0 && cfg::kCanTxQueueLen <= 255, "TX pool index is a uint8_t");

TxSlot g_tx_slots[cfg::kCanTxQueueLen];
QueueHandle_t g_tx_free = nullptr;      // uint8_t slot indices
QueueHandle_t g_rx_queue = nullptr;     // CanFrame
SemaphoreHandle_t g_tx_lock = nullptr;  // serializes submit vs. slot reclaim

twai_node_handle_t g_node = nullptr;
std::atomic<bool> g_enabled{false};

std::atomic<uint32_t> g_tx_queued{0};
std::atomic<uint32_t> g_tx_errors{0};
std::atomic<uint32_t> g_tx_failed{0};
std::atomic<uint32_t> g_tx_unconfirmed{0};
std::atomic<uint32_t> g_rx_frames{0};
std::atomic<uint32_t> g_rx_dropped{0};
std::atomic<uint32_t> g_bus_errors{0};
// Set by onError, cleared by onTxDone: was there a bus error while the
// current frame was being sent? Both callbacks run in the TWAI ISR.
std::atomic<bool> g_error_since_tx_done{false};
std::atomic<uint32_t> g_bus_off_events{0};
std::atomic<uint32_t> g_recoveries{0};

// Bus-off policy state. Written only by service() (one task); read by
// counters(), hence atomic.
std::atomic<bool> g_recovering{false};
std::atomic<bool> g_failed{false};
bool g_recovery_scheduled = false;
int64_t g_next_recovery_us = 0;
int64_t g_on_bus_since_us = 0;
uint32_t g_consecutive_bus_offs = 0;
twai_error_state_t g_last_logged_state = TWAI_ERROR_ACTIVE;

void releaseSlot(uint8_t idx, BaseType_t* woken) {
  g_tx_slots[idx].in_use = false;
  if (woken != nullptr) {
    xQueueSendFromISR(g_tx_free, &idx, woken);
  } else {
    xQueueSend(g_tx_free, &idx, 0);
  }
}

// ---------------------------------------------------------------------------
// Driver callbacks (ISR context: no logging, no blocking calls)
// ---------------------------------------------------------------------------
bool IRAM_ATTR onTxDone(twai_node_handle_t, const twai_tx_done_event_data_t* e, void*) {
  // is_tx_success comes from the controller's "transmission complete" status
  // bit. A real failure (with retransmit-until-sent it can only end in an
  // abort or bus-off) always comes with bus errors, which on_error reports.
  // Some setups (seen in the Wokwi simulator in self-test loopback) report
  // not-successful with no error at all although the frame was sent and
  // received back; count those separately so they never hide or fake a
  // real failure.
  const bool had_error = g_error_since_tx_done.exchange(false);
  if (!e->is_tx_success) {
    if (had_error) {
      ++g_tx_failed;
    } else {
      ++g_tx_unconfirmed;
    }
  }
  const TxSlot* slot = reinterpret_cast<const TxSlot*>(e->done_tx_frame);
  BaseType_t woken = pdFALSE;
  releaseSlot(static_cast<uint8_t>(slot - g_tx_slots), &woken);
  return woken == pdTRUE;
}

bool IRAM_ATTR onRxDone(twai_node_handle_t node, const twai_rx_done_event_data_t*, void*) {
  uint8_t buf[TWAI_FRAME_MAX_LEN];
  twai_frame_t rx = {};
  rx.buffer = buf;
  rx.buffer_len = sizeof(buf);
  if (twai_node_receive_from_isr(node, &rx) != ESP_OK) return false;

  CanFrame f;
  f.id = rx.header.id;
  f.extended = rx.header.ide != 0;
  f.rtr = rx.header.rtr != 0;
  // Classic CAN: DLC 9..15 still means 8 data bytes.
  f.dlc = rx.header.dlc > TWAI_FRAME_MAX_DLC ? TWAI_FRAME_MAX_DLC
                                             : static_cast<uint8_t>(rx.header.dlc);
  if (!f.rtr) {
    for (uint8_t i = 0; i < f.dlc; ++i) f.data[i] = buf[i];
  }

  BaseType_t woken = pdFALSE;
  if (xQueueSendFromISR(g_rx_queue, &f, &woken) != pdTRUE) ++g_rx_dropped;
  return woken == pdTRUE;
}

bool IRAM_ATTR onStateChange(twai_node_handle_t, const twai_state_change_event_data_t* e,
                             void*) {
  if (e->new_sta == TWAI_ERROR_BUS_OFF && e->old_sta != TWAI_ERROR_BUS_OFF) {
    ++g_bus_off_events;
  } else if (e->old_sta == TWAI_ERROR_BUS_OFF && e->new_sta == TWAI_ERROR_ACTIVE) {
    // Only a real bus-off -> active transition counts; enabling the node at
    // startup does not go through this callback.
    ++g_recoveries;
  }
  return false;
}

bool IRAM_ATTR onError(twai_node_handle_t, const twai_error_event_data_t*, void*) {
  ++g_bus_errors;
  g_error_since_tx_done = true;
  return false;
}

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
twai_error_state_t hwState() {
  twai_node_status_t st = {};
  if (twai_node_get_info(g_node, &st, nullptr) != ESP_OK) return TWAI_ERROR_BUS_OFF;
  return st.state;
}

const char* hwStateName(twai_error_state_t s) {
  switch (s) {
    case TWAI_ERROR_ACTIVE: return "error-active";
    case TWAI_ERROR_WARNING: return "error-warning";
    case TWAI_ERROR_PASSIVE: return "error-passive";
    case TWAI_ERROR_BUS_OFF: return "bus-off";
  }
  return "?";
}

// A frame that is on the wire when the node goes bus-off is dropped by the
// driver without an on_tx_done callback, so its pool slot would leak. Once
// the node is back and the driver has drained its queue, every slot still
// marked in use is one of those; give them back.
void reclaimLostTxSlots() {
  if (xSemaphoreTake(g_tx_lock, pdMS_TO_TICKS(cfg::kCanTxTimeoutMs)) != pdTRUE) return;
  if (twai_node_transmit_wait_all_done(g_node, static_cast<int>(cfg::kCanHealthPeriodMs)) ==
      ESP_OK) {
    uint32_t reclaimed = 0;
    for (uint8_t i = 0; i < cfg::kCanTxQueueLen; ++i) {
      if (g_tx_slots[i].in_use) {
        releaseSlot(i, nullptr);
        ++reclaimed;
      }
    }
    if (reclaimed > 0) {
      ESP_LOGW(TAG, "Reclaimed %lu TX frame(s) lost at bus-off",
               static_cast<unsigned long>(reclaimed));
    }
  }
  xSemaphoreGive(g_tx_lock);
}

}  // namespace

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------
bool begin() {
  g_tx_free = xQueueCreate(cfg::kCanTxQueueLen, sizeof(uint8_t));
  g_rx_queue = xQueueCreate(cfg::kCanRxQueueLen, sizeof(CanFrame));
  g_tx_lock = xSemaphoreCreateMutex();
  if (g_tx_free == nullptr || g_rx_queue == nullptr || g_tx_lock == nullptr) {
    ESP_LOGE(TAG, "Out of memory creating CAN queues");
    return false;
  }
  for (uint8_t i = 0; i < cfg::kCanTxQueueLen; ++i) releaseSlot(i, nullptr);

  twai_onchip_node_config_t node_cfg = {};
  node_cfg.io_cfg.tx = static_cast<gpio_num_t>(pins::kCanTx);
  node_cfg.io_cfg.rx = static_cast<gpio_num_t>(pins::kCanRx);
  node_cfg.io_cfg.quanta_clk_out = GPIO_NUM_NC;
  node_cfg.io_cfg.bus_off_indicator = GPIO_NUM_NC;
  node_cfg.bit_timing.bitrate = cfg::kCanBitrate;
  node_cfg.bit_timing.sp_permill = cfg::kCanSamplePointPermill;
  node_cfg.fail_retry_cnt = -1;  // standard CAN: retransmit until sent or bus-off
  node_cfg.tx_queue_depth = cfg::kCanTxQueueLen;
  node_cfg.flags.enable_self_test = cfg::kCanSelfTestLoopback;
  node_cfg.flags.enable_loopback = cfg::kCanSelfTestLoopback;
  // No filter is configured: the driver accepts every frame by default.

  esp_err_t err = twai_new_node_onchip(&node_cfg, &g_node);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "twai_new_node_onchip failed: %s", esp_err_to_name(err));
    g_node = nullptr;
    return false;
  }

  twai_event_callbacks_t cbs = {};
  cbs.on_tx_done = onTxDone;
  cbs.on_rx_done = onRxDone;
  cbs.on_state_change = onStateChange;
  cbs.on_error = onError;
  err = twai_node_register_event_callbacks(g_node, &cbs, nullptr);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "twai_node_register_event_callbacks failed: %s", esp_err_to_name(err));
    return false;
  }

  err = twai_node_enable(g_node);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "twai_node_enable failed: %s", esp_err_to_name(err));
    return false;
  }
  g_enabled = true;

  ESP_LOGI(TAG, "TWAI started: %lu bit/s, TX=GPIO%u RX=GPIO%u, mode=%s",
           static_cast<unsigned long>(cfg::kCanBitrate), pins::kCanTx, pins::kCanRx,
           cfg::kCanSelfTestLoopback ? "self-test loopback" : "normal");
  return true;
}

bool transmit(const CanFrame& frame) {
  const uint32_t id_mask = frame.extended ? TWAI_EXT_ID_MASK : TWAI_STD_ID_MASK;
  if (!g_enabled || frame.dlc > TWAI_FRAME_MAX_DLC || (frame.id & ~id_mask) != 0) {
    ++g_tx_errors;
    return false;
  }

  const TickType_t wait = pdMS_TO_TICKS(cfg::kCanTxTimeoutMs);
  if (xSemaphoreTake(g_tx_lock, wait) != pdTRUE) {
    ++g_tx_errors;
    return false;
  }

  uint8_t idx = 0;
  bool ok = false;
  if (xQueueReceive(g_tx_free, &idx, wait) == pdTRUE) {
    TxSlot& slot = g_tx_slots[idx];
    slot.frame = twai_frame_t{};
    slot.frame.header.id = frame.id;
    slot.frame.header.ide = frame.extended ? 1 : 0;
    slot.frame.header.rtr = frame.rtr ? 1 : 0;
    slot.frame.header.dlc = frame.dlc;
    for (uint8_t i = 0; i < frame.dlc; ++i) slot.data[i] = frame.data[i];
    slot.frame.buffer = slot.data;
    slot.frame.buffer_len = frame.rtr ? 0 : frame.dlc;
    slot.in_use = true;

    // The pool is no larger than the driver queue, so this never waits.
    ok = twai_node_transmit(g_node, &slot.frame, 0) == ESP_OK;
    if (!ok) releaseSlot(idx, nullptr);
  }
  xSemaphoreGive(g_tx_lock);

  if (ok) {
    ++g_tx_queued;
  } else {
    ++g_tx_errors;
  }
  return ok;
}

bool receive(CanFrame& out, uint32_t timeout_ms) {
  if (g_rx_queue == nullptr) {
    // CAN never started (failed board check). Wait out the timeout anyway:
    // returning at once makes the high-priority RX task spin, starve every
    // lower-priority task on its core and trip the task watchdog.
    vTaskDelay(pdMS_TO_TICKS(timeout_ms));
    return false;
  }
  if (xQueueReceive(g_rx_queue, &out, pdMS_TO_TICKS(timeout_ms)) != pdTRUE) return false;
  ++g_rx_frames;
  return true;
}

void service() {
  if (!g_enabled || g_failed) return;

  const int64_t now_us = esp_timer_get_time();
  const twai_error_state_t state = hwState();

  if (state != g_last_logged_state) {
    if (state == TWAI_ERROR_ACTIVE) {
      ESP_LOGI(TAG, "Controller %s", hwStateName(state));
    } else {
      ESP_LOGW(TAG, "Controller %s", hwStateName(state));
    }
    g_last_logged_state = state;
  }

  if (state != TWAI_ERROR_BUS_OFF) {
    if (g_recovering) {
      g_recovering = false;
      ESP_LOGI(TAG, "Bus-off recovery complete");
      reclaimLostTxSlots();
    }
    if (g_consecutive_bus_offs > 0) {
      if (g_on_bus_since_us == 0) {
        g_on_bus_since_us = now_us;
      } else if (now_us - g_on_bus_since_us >=
                 static_cast<int64_t>(cfg::kCanBusOffStableMs) * 1000) {
        ESP_LOGI(TAG, "Bus stable for %lu ms, bus-off retry budget reset",
                 static_cast<unsigned long>(cfg::kCanBusOffStableMs));
        g_consecutive_bus_offs = 0;
        g_on_bus_since_us = 0;
      }
    }
    return;
  }

  // Bus-off. If recovery is already running, the hardware is waiting for
  // 128x11 recessive bits; nothing to do until the state changes.
  g_on_bus_since_us = 0;
  if (g_recovering) return;

  if (!g_recovery_scheduled) {
    ++g_consecutive_bus_offs;
    if (g_consecutive_bus_offs > cfg::kCanBusOffMaxRetries) {
      g_failed = true;
      ESP_LOGE(TAG, "%lu consecutive bus-offs: staying off the bus until reboot",
               static_cast<unsigned long>(g_consecutive_bus_offs));
      return;
    }
    uint32_t delay_ms = cfg::kCanBusOffBackoffMinMs;
    for (uint32_t i = 1; i < g_consecutive_bus_offs && delay_ms < cfg::kCanBusOffBackoffMaxMs;
         ++i) {
      delay_ms *= 2;
    }
    if (delay_ms > cfg::kCanBusOffBackoffMaxMs) delay_ms = cfg::kCanBusOffBackoffMaxMs;
    g_next_recovery_us = now_us + static_cast<int64_t>(delay_ms) * 1000;
    g_recovery_scheduled = true;
    ESP_LOGW(TAG, "Bus-off #%lu: recovering in %lu ms",
             static_cast<unsigned long>(g_consecutive_bus_offs),
             static_cast<unsigned long>(delay_ms));
  }

  if (now_us < g_next_recovery_us) return;
  g_recovery_scheduled = false;
  const esp_err_t err = twai_node_recover(g_node);
  if (err == ESP_OK) {
    g_recovering = true;
    ESP_LOGW(TAG, "Bus-off recovery started (waiting for 128x11 recessive bits)");
  } else {
    ESP_LOGE(TAG, "twai_node_recover failed: %s", esp_err_to_name(err));
  }
}

Counters counters() {
  Counters c = {};
  c.tx_queued = g_tx_queued;
  c.tx_errors = g_tx_errors;
  c.tx_failed = g_tx_failed;
  c.tx_unconfirmed = g_tx_unconfirmed;
  c.rx_frames = g_rx_frames;
  c.rx_dropped = g_rx_dropped;
  c.bus_errors = g_bus_errors;
  c.bus_off_events = g_bus_off_events;
  c.recoveries = g_recoveries;

  if (g_node == nullptr) {
    c.state = State::kUninstalled;
    return c;
  }
  if (!g_enabled) {
    c.state = State::kStopped;
    return c;
  }

  twai_node_status_t st = {};
  if (twai_node_get_info(g_node, &st, nullptr) != ESP_OK) {
    c.state = State::kStopped;
    return c;
  }
  c.tec = st.tx_error_count;
  c.rec = st.rx_error_count;
  switch (st.state) {
    case TWAI_ERROR_ACTIVE: c.state = State::kRunning; break;
    case TWAI_ERROR_WARNING: c.state = State::kErrorWarning; break;
    case TWAI_ERROR_PASSIVE: c.state = State::kErrorPassive; break;
    case TWAI_ERROR_BUS_OFF:
      c.state = g_failed ? State::kFailed : g_recovering ? State::kRecovering : State::kBusOff;
      break;
  }
  return c;
}

const char* stateName(State s) {
  switch (s) {
    case State::kUninstalled: return "UNINSTALLED";
    case State::kStopped: return "STOPPED";
    case State::kRunning: return "RUNNING";
    case State::kErrorWarning: return "ERROR_WARNING";
    case State::kErrorPassive: return "ERROR_PASSIVE";
    case State::kBusOff: return "BUS_OFF";
    case State::kRecovering: return "RECOVERING";
    case State::kFailed: return "FAILED";
  }
  return "?";
}

}  // namespace can_bus
