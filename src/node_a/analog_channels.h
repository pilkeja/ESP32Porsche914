// analog_channels.h - The analog sender channels on Node A: which pin, which
// signal, which installed-flag bit and which sender curve each one uses.
//
// One AnalogSensor (src/node_a/sensors/analog_sensor.*) runs per row. The 5 V
// sensor supply comes first, so the ratiometric senders after it read a
// fresh supply value in the same sensor-task cycle.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <analog_math.h>

#include "signal_store.h"

struct AnalogChannelDef {
  const char* name;  // console name, e.g. "oil"
  const char* unit;  // console unit, e.g. "psi"
  uint8_t pin;
  SignalId signal;
  uint8_t can_channel;  // p914::sensor_channel bit
  const analog::ChannelConfig* sender;
  uint32_t interval_ms;
};

enum class AnalogChannel : uint8_t {
  kSensorSupply,
  kTps,
  kMap,
  kOilPressure,
  kFuelPressure,
  kAfr,
  kBattery,
  kCount
};

constexpr size_t kAnalogChannelCount = static_cast<size_t>(AnalogChannel::kCount);

// Rows in AnalogChannel order.
extern const AnalogChannelDef kAnalogChannels[kAnalogChannelCount];

const AnalogChannelDef& analogChannel(AnalogChannel ch);
