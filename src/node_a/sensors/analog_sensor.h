// analog_sensor.h - One 0-5 V analog sender on an ADC1 pin (oil and fuel
// pressure, MAP, TPS, wideband AFR, battery voltage, 5 V sensor supply).
//
// Every channel uses this one class; the differences (pin, signal, sender
// curve, sample rate) come from its row in src/node_a/analog_channels.cpp, and the
// calibration and installed flag from the NVS settings.
//
// Each sample averages a few ADC readings, then lib/p914_analog turns them
// into a value, state and fault bits:
//   - not installed: "not fitted", no fault, nothing read;
//   - installed: OK, or fault (open circuit, short, out of range), or not
//     ready (wideband warming up).
// Ratiometric senders are corrected with the 5 V sensor supply signal when
// that channel is installed and OK; otherwise a nominal 5.000 V is assumed.
#pragma once

#include <Arduino.h>

#include <analog_math.h>

#include "../analog_channels.h"
#include "../sensor_types.h"

class AnalogSensor final : public ISensor {
 public:
  // Latest reading, for the console (copied under a spinlock).
  struct Snapshot {
    bool installed = false;
    float pin_mv = 0.0f;
    float sender_mv = 0.0f;
    float value = 0.0f;
    p914::SignalState state = p914::SignalState::kNotFitted;
    uint8_t faults = 0;
  };

  explicit AnalogSensor(AnalogChannel channel);

  const char* name() const override { return def_.name; }
  bool init() override;
  uint32_t pollIntervalMs() const override { return def_.interval_ms; }
  SensorStatus sample(int64_t now_us, SignalStore& store) override;
  uint8_t faults() const override { return faults_; }

  AnalogChannel channel() const { return channel_; }
  const AnalogChannelDef& def() const { return def_; }
  Snapshot snapshot() const;

 private:
  void publish(const Snapshot& s);

  const AnalogChannel channel_;
  const AnalogChannelDef& def_;
  analog::Processor processor_;
  uint8_t faults_ = SensorFault::kNotInitialized;  // sensor task only

  mutable portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
  Snapshot snapshot_;  // guarded by mux_
};
