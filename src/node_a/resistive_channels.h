// resistive_channels.h - The slow resistive sender channels on Node A (oil
// temperature, fuel level): which ADS1115 input, which signal, which
// installed-flag bit and which sender presets each one offers.
//
// One ResistiveSensor (src/node_a/sensors/resistive_sensor.*) reads them all, one
// ADS1115 input per poll, with the pull-up reference rail in between. The
// chosen preset (and, for a beta-model NTC, its R25 and B) is kept in the
// NVS settings and picked with the console `sender` command.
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
  const resistive::Preset* presets;
  uint8_t preset_count;
  uint8_t default_preset;
  // Limits and filter for a beta-model preset (nullptr if the channel has none).
  const resistive::ChannelConfig* beta_base;
  float beta_default_r25;
  float beta_default_b;
};

enum class ResistiveChannel : uint8_t {
  kOilTemp,
  kFuelLevel,
  kTransTemp,
  kCount
};

constexpr size_t kResistiveChannelCount = static_cast<size_t>(ResistiveChannel::kCount);

// Which sender a channel uses (NVS settings).
struct SenderChoice {
  uint8_t preset = 0;
  float r25 = 0.0f;   // beta-model NTC only
  float beta = 0.0f;  // beta-model NTC only
};

// Rows in ResistiveChannel order.
extern const ResistiveChannelDef kResistiveChannels[kResistiveChannelCount];

const ResistiveChannelDef& resistiveChannel(ResistiveChannel ch);

// The factory choice for a channel.
SenderChoice defaultSender(ResistiveChannel ch);

// Index of the preset called `name`, or -1.
int findPreset(ResistiveChannel ch, const char* name);

// True if `choice` names a preset of this channel (and, for a beta-model
// preset, valid R25 and B).
bool senderValid(ResistiveChannel ch, const SenderChoice& choice);

// The channel config for `choice`. A beta-model preset builds its table in
// `beta_buf` (resistive::kBetaPoints, must outlive `out`). False if the
// choice is not valid.
bool senderConfig(ResistiveChannel ch, const SenderChoice& choice, resistive::Point* beta_buf,
                  resistive::ChannelConfig& out);

// Calibration limits depend on the sender's span: true if `cal` is valid for
// the channel with `choice`; `offset_max` gets the largest allowed |offset|.
bool calibrationValid(ResistiveChannel ch, const SenderChoice& choice,
                      const resistive::Calibration& cal, float* offset_max = nullptr);
