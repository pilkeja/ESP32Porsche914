// resistive_channels.h - The slow resistive sender channels on Node A (oil
// temperature, fuel level): which ADS1115 input, which signal, which
// installed-flag bit and which sender table each one uses.
//
// One ResistiveSensor (src/sensors/resistive_sensor.*) reads them all, one
// ADS1115 input per poll, with the pull-up reference rail in between.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <resistive_math.h>

#include "signal_store.h"

struct ResistiveChannelDef {
  const char* name;  // console name, e.g. "oiltemp"
  const char* unit;  // console unit, e.g. "C"
  uint8_t ads_input;  // ADS1115 AINx
  SignalId signal;
  uint8_t can_channel;  // p914::sensor_channel bit
  const resistive::ChannelConfig* sender;
};

enum class ResistiveChannel : uint8_t {
  kOilTemp,
  kFuelLevel,
  kCount
};

constexpr size_t kResistiveChannelCount = static_cast<size_t>(ResistiveChannel::kCount);

// Rows in ResistiveChannel order.
extern const ResistiveChannelDef kResistiveChannels[kResistiveChannelCount];

const ResistiveChannelDef& resistiveChannel(ResistiveChannel ch);
