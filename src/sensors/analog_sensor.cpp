#include "analog_sensor.h"

#include <math.h>

#include "../config.h"
#include "../settings.h"
#include "../signal_store.h"

AnalogSensor::AnalogSensor(AnalogChannel channel)
    : channel_(channel), def_(analogChannel(channel)), processor_(*def_.sender) {}

bool AnalogSensor::init() {
  // 11 dB: 0-3.1 V on the S3, enough for the 5.5 V / 2.9 V divider.
  analogSetPinAttenuation(def_.pin, ADC_11db);
  faults_ = SensorFault::kNone;
  return true;
}

SensorStatus AnalogSensor::sample(int64_t now_us, SignalStore& store) {
  using p914::SignalState;

  Snapshot snap;
  snap.installed = settings::installed(def_.can_channel);
  if (!snap.installed) {
    processor_.reset();
    faults_ = SensorFault::kNone;
    store.set(def_.signal, NAN, SignalState::kNotFitted, now_us);
    publish(snap);
    return SensorStatus::kNotReady;
  }

  int32_t sum = 0;
  for (uint32_t i = 0; i < cfg::kAnalogOversample; ++i) sum += analogReadMilliVolts(def_.pin);
  snap.pin_mv = static_cast<float>(sum) / static_cast<float>(cfg::kAnalogOversample);

  // 0 = unknown: the maths then assumes the nominal 5.000 V.
  float supply_mv = 0.0f;
  if (def_.sender->ratiometric) {
    const SignalReading supply = store.get(SignalId::kSensorSupplyMv, now_us);
    if (supply.state == SignalState::kOk) supply_mv = supply.value;
  }
  const bool warming_up = now_us < static_cast<int64_t>(cfg::kAfrWarmupMs) * 1000;

  const analog::Result r =
      processor_.update(snap.pin_mv, supply_mv, settings::calibration(channel_), warming_up);
  faults_ = r.faults;
  store.set(def_.signal, r.value, r.state, now_us);

  snap.sender_mv = r.sender_mv;
  snap.value = r.value;
  snap.state = r.state;
  snap.faults = r.faults;
  publish(snap);

  if (r.state == SignalState::kFault) return SensorStatus::kError;
  return r.state == SignalState::kOk ? SensorStatus::kOk : SensorStatus::kNotReady;
}

void AnalogSensor::publish(const Snapshot& s) {
  portENTER_CRITICAL(&mux_);
  snapshot_ = s;
  portEXIT_CRITICAL(&mux_);
}

AnalogSensor::Snapshot AnalogSensor::snapshot() const {
  portENTER_CRITICAL(&mux_);
  const Snapshot s = snapshot_;
  portEXIT_CRITICAL(&mux_);
  return s;
}
