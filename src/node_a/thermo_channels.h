// thermo_channels.h - The thermocouple channels on Node A: which chip-select
// pin, which signals, which installed-flag bit and which limits each uses.
//
// One ThermocoupleSensor (src/node_a/sensors/thermocouple_sensor.*) runs per row,
// all on the one thermocouple SPI bus.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <thermo_math.h>

#include "signal_store.h"

struct ThermoChannelDef {
  const char* name;  // console name, e.g. "cht1"
  uint8_t cs_pin;
  SignalId signal;        // temperature, deg C (0x103)
  SignalId cold_junction; // diagnostics (0x1F0 thermocouple record)
  SignalId chip_faults;
  SignalId bad_reads;
  uint8_t can_channel;  // p914::sensor_channel bit, also the 0x1F0 record index
  const thermo::ChannelConfig* limits;
};

enum class ThermoChannel : uint8_t {
  kCht1,
  kCht2,
  kEgt1,
  kEgt2,
  kCount
};

constexpr size_t kThermoChannelCount = static_cast<size_t>(ThermoChannel::kCount);

// Rows in ThermoChannel order.
extern const ThermoChannelDef kThermoChannels[kThermoChannelCount];

const ThermoChannelDef& thermoChannel(ThermoChannel ch);
