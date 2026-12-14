#include "node_health_sensor.h"

#include <esp_heap_caps.h>

#include "../config.h"
#include "../signal_store.h"

uint32_t NodeHealthSensor::pollIntervalMs() const { return cfg::kNodeHealthIntervalMs; }

SensorStatus NodeHealthSensor::sample(int64_t now_us, SignalStore& store) {
  using p914::SignalState;
  const uint8_t faults = registry_.faultSummary();
  const p914::NodeState state =
      faults == SensorFault::kNone ? p914::NodeState::kRunning : p914::NodeState::kDegraded;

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
  return SensorStatus::kOk;
}
