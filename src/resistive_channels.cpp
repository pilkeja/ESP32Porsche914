#include "resistive_channels.h"

#include <p914_can.h>

#include "config.h"

namespace sc = p914::sensor_channel;

const ResistiveChannelDef kResistiveChannels[kResistiveChannelCount] = {
    {"oiltemp", "C", cfg::kAdsInputOilTemp, SignalId::kOilTemp, sc::kOilTemp,
     &cfg::kOilTempSender},
    {"fuellevel", "%", cfg::kAdsInputFuelLevel, SignalId::kFuelLevel, sc::kFuelLevel,
     &cfg::kFuelLevelSender},
};

const ResistiveChannelDef& resistiveChannel(ResistiveChannel ch) {
  const size_t i = static_cast<size_t>(ch);
  return kResistiveChannels[i < kResistiveChannelCount ? i : 0];
}
