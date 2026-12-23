#include "resistive_channels.h"

#include <string.h>

#include <p914_can.h>

#include "config.h"

namespace sc = p914::sensor_channel;

const ResistiveChannelDef kResistiveChannels[kResistiveChannelCount] = {
    {"oiltemp", "C", cfg::kAdsInputOilTemp, SignalId::kOilTemp, sc::kOilTemp,
     cfg::kOilTempPresets,
     static_cast<uint8_t>(sizeof(cfg::kOilTempPresets) / sizeof(cfg::kOilTempPresets[0])),
     cfg::kOilTempDefaultPreset, &cfg::kOilBetaBase, cfg::kOilBetaDefaultR25,
     cfg::kOilBetaDefaultB},
    {"fuellevel", "%", cfg::kAdsInputFuelLevel, SignalId::kFuelLevel, sc::kFuelLevel,
     cfg::kFuelLevelPresets,
     static_cast<uint8_t>(sizeof(cfg::kFuelLevelPresets) / sizeof(cfg::kFuelLevelPresets[0])),
     cfg::kFuelLevelDefaultPreset, nullptr, 0.0f, 0.0f},
    {"transtemp", "C", cfg::kAdsInputTransTemp, SignalId::kTransTemp, sc::kTransTemp,
     cfg::kTransTempPresets,
     static_cast<uint8_t>(sizeof(cfg::kTransTempPresets) / sizeof(cfg::kTransTempPresets[0])),
     cfg::kTransTempDefaultPreset, &cfg::kOilBetaBase, cfg::kOilBetaDefaultR25,
     cfg::kOilBetaDefaultB},
};

const ResistiveChannelDef& resistiveChannel(ResistiveChannel ch) {
  const size_t i = static_cast<size_t>(ch);
  return kResistiveChannels[i < kResistiveChannelCount ? i : 0];
}

SenderChoice defaultSender(ResistiveChannel ch) {
  const ResistiveChannelDef& def = resistiveChannel(ch);
  SenderChoice c;
  c.preset = def.default_preset;
  c.r25 = def.beta_default_r25;
  c.beta = def.beta_default_b;
  return c;
}

int findPreset(ResistiveChannel ch, const char* name) {
  if (name == nullptr) return -1;
  const ResistiveChannelDef& def = resistiveChannel(ch);
  for (uint8_t i = 0; i < def.preset_count; ++i) {
    if (strcmp(def.presets[i].name, name) == 0) return i;
  }
  return -1;
}

bool senderConfig(ResistiveChannel ch, const SenderChoice& choice, resistive::Point* beta_buf,
                  resistive::ChannelConfig& out) {
  const ResistiveChannelDef& def = resistiveChannel(ch);
  if (choice.preset >= def.preset_count) return false;
  const resistive::Preset& p = def.presets[choice.preset];
  if (p.config != nullptr) {
    out = *p.config;
    return resistive::tableValid(out);
  }
  if (def.beta_base == nullptr || beta_buf == nullptr) return false;
  return resistive::betaConfig(choice.r25, choice.beta, *def.beta_base, beta_buf, out);
}

bool senderValid(ResistiveChannel ch, const SenderChoice& choice) {
  resistive::Point buf[resistive::kBetaPoints];
  resistive::ChannelConfig conf{};
  return senderConfig(ch, choice, buf, conf);
}

bool calibrationValid(ResistiveChannel ch, const SenderChoice& choice,
                      const resistive::Calibration& cal, float* offset_max) {
  resistive::Point buf[resistive::kBetaPoints];
  resistive::ChannelConfig conf{};
  if (!senderConfig(ch, choice, buf, conf)) return false;
  if (offset_max != nullptr) {
    *offset_max = resistive::tableSpan(conf) * resistive::kCalOffsetSpanFraction;
  }
  return resistive::calibrationValid(cal, conf);
}
