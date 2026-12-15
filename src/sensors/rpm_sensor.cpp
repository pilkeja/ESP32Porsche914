#include "rpm_sensor.h"

#include <esp_timer.h>
#include <math.h>

#include "../config.h"
#include "../pins.h"
#include "../settings.h"
#include "../signal_store.h"

namespace {

constexpr uint32_t kZeroTimeoutUs = cfg::kRpmZeroTimeoutMs * 1000u;

constexpr rpm::Config kRpmConfig = {
    cfg::kRpmPulsesPerRev, kZeroTimeoutUs,           cfg::kRpmMaxValid,
    cfg::kRpmEmaAlpha,     cfg::kRpmGlitchWindowSamples,
};

}  // namespace

RpmSensor::RpmSensor() : processor_(kRpmConfig) {}

bool RpmSensor::init() {
  pinMode(pins::kRpmIn, INPUT);
  attachInterruptArg(pins::kRpmIn, &RpmSensor::onEdgeIsr, this, RISING);
  faults_ = SensorFault::kNone;
  return true;
}

uint32_t RpmSensor::pollIntervalMs() const { return cfg::kRpmSampleIntervalMs; }

// Timestamp and count only: no Serial, logging, malloc or float.
void ARDUINO_ISR_ATTR RpmSensor::onEdgeIsr(void* arg) {
  RpmSensor* self = static_cast<RpmSensor*>(arg);
  const int64_t t_us = esp_timer_get_time();
  portENTER_CRITICAL_ISR(&self->mux_);
  rpm::onEdge(self->window_, t_us, cfg::kRpmMinEdgeGapUs, kZeroTimeoutUs);
  portEXIT_CRITICAL_ISR(&self->mux_);
}

SensorStatus RpmSensor::sample(int64_t now_us, SignalStore& store) {
  using p914::SignalState;

  portENTER_CRITICAL(&mux_);
  const rpm::EdgeWindow snapshot = rpm::drain(window_);
  portEXIT_CRITICAL(&mux_);

  // Switched off in the settings: every RPM signal reads "not fitted", no fault.
  if (!settings::installed(p914::sensor_channel::kRpm)) {
    faults_ = SensorFault::kNone;
    turning_.store(false, std::memory_order_relaxed);
    for (SignalId id : {SignalId::kRpm, SignalId::kRpmRaw, SignalId::kRpmPeriodUs,
                        SignalId::kRpmBits, SignalId::kRpmGlitches}) {
      store.set(id, NAN, SignalState::kNotFitted, now_us);
    }
    return SensorStatus::kNotReady;
  }

  const rpm::Output r = processor_.update(snapshot, now_us);
  turning_.store(!r.stopped, std::memory_order_relaxed);

  faults_ = r.over_rev ? SensorFault::kOutOfRange : SensorFault::kNone;
  // Over-rev keeps the value (for diagnostics) and marks it as a fault.
  const SignalState speed_state = r.over_rev ? SignalState::kFault : SignalState::kOk;

  uint8_t bits = 0;
  if (r.stopped) bits |= p914::rpm_bits::kEngineStopped;
  if (r.glitches_in_window > 0) bits |= p914::rpm_bits::kGlitchSeen;

  store.set(SignalId::kRpm, r.rpm, speed_state, now_us);
  store.set(SignalId::kRpmRaw, r.rpm_raw, speed_state, now_us);
  // No period while stopped: kStale makes the frame send "not available".
  store.set(SignalId::kRpmPeriodUs, r.period_us, r.stopped ? SignalState::kStale : SignalState::kOk,
            now_us);
  store.set(SignalId::kRpmBits, static_cast<float>(bits), SignalState::kOk, now_us);
  // 0xFF on the bus means "not available", so a real count stops at 254.
  const uint32_t glitches = r.glitches_in_window < 254u ? r.glitches_in_window : 254u;
  store.set(SignalId::kRpmGlitches, static_cast<float>(glitches), SignalState::kOk, now_us);

  return r.over_rev ? SensorStatus::kError : SensorStatus::kOk;
}
