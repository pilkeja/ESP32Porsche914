#include "node_health_sensor.h"

#include <esp_heap_caps.h>

#include "../config.h"
#include "../garage_wifi.h"
#include "../logger.h"
#include "../signal_store.h"

uint32_t NodeHealthSensor::pollIntervalMs() const { return cfg::kNodeHealthIntervalMs; }

SensorStatus NodeHealthSensor::sample(int64_t now_us, SignalStore& store) {
  using p914::SignalState;
  const uint8_t faults = registry_.faultSummary();
  const p914::LoggerState logger_state = logger::state();
  p914::NodeState state = p914::NodeState::kRunning;
  if (board_.verdict == p914::BoardVerdict::kFail) {
    state = p914::NodeState::kFault;
  } else if (faults != SensorFault::kNone ||
             board_.verdict == p914::BoardVerdict::kPassWithWarnings ||
             logger_state == p914::LoggerState::kError) {
    state = p914::NodeState::kDegraded;
  }

  const float heap_kib = static_cast<float>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024u);
  const float psram_kib = static_cast<float>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024u);

  store.set(SignalId::kUptimeS, static_cast<float>(now_us / 1000000), SignalState::kOk, now_us);
  store.set(SignalId::kNodeState, static_cast<float>(static_cast<uint8_t>(state)),
            SignalState::kOk, now_us);
  store.set(SignalId::kNodeFaults, static_cast<float>(faults), SignalState::kOk, now_us);
  store.set(SignalId::kResetReason, static_cast<float>(reset_reason_), SignalState::kOk, now_us);
  store.set(SignalId::kBootCount, static_cast<float>(boot_count_), SignalState::kOk, now_us);
  store.set(SignalId::kFreeHeapKib, heap_kib, SignalState::kOk, now_us);
  store.set(SignalId::kFreePsramKib, psram_kib, SignalState::kOk, now_us);
  store.set(SignalId::kLoggerState, static_cast<float>(static_cast<uint8_t>(logger_state)),
            SignalState::kOk, now_us);
  store.set(SignalId::kGarageWifi, static_cast<float>(garage_wifi::wifiStatusByte()),
            SignalState::kOk, now_us);
  store.set(SignalId::kBoardVerdict, static_cast<float>(static_cast<uint8_t>(board_.verdict)),
            SignalState::kOk, now_us);
  store.set(SignalId::kBoardFailMask, static_cast<float>(board_.fail_mask), SignalState::kOk, now_us);
  store.set(SignalId::kBoardWarnMask, static_cast<float>(board_.warn_mask), SignalState::kOk, now_us);
  store.set(SignalId::kResetStreak, static_cast<float>(board_.reset_streak), SignalState::kOk, now_us);
  store.set(SignalId::kBringUpVersion, static_cast<float>(board_.bringup_version), SignalState::kOk,
            now_us);
  return SensorStatus::kOk;
}
