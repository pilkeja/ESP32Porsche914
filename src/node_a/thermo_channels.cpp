#include "thermo_channels.h"

#include <p914_can.h>

#include "config.h"
#include "pins.h"

namespace sc = p914::sensor_channel;

const ThermoChannelDef kThermoChannels[kThermoChannelCount] = {
    {"cht1", pins::kCsCht1, SignalId::kCht1, SignalId::kCht1ColdJunction,
     SignalId::kCht1ChipFaults, SignalId::kCht1BadReads, sc::kCht1, &cfg::kChtSensor},
    {"cht2", pins::kCsCht2, SignalId::kCht2, SignalId::kCht2ColdJunction,
     SignalId::kCht2ChipFaults, SignalId::kCht2BadReads, sc::kCht2, &cfg::kChtSensor},
    {"egt1", pins::kCsEgt1, SignalId::kEgt1, SignalId::kEgt1ColdJunction,
     SignalId::kEgt1ChipFaults, SignalId::kEgt1BadReads, sc::kEgt1, &cfg::kEgtSensor},
    {"egt2", pins::kCsEgt2, SignalId::kEgt2, SignalId::kEgt2ColdJunction,
     SignalId::kEgt2ChipFaults, SignalId::kEgt2BadReads, sc::kEgt2, &cfg::kEgtSensor},
};

const ThermoChannelDef& thermoChannel(ThermoChannel ch) {
  const size_t i = static_cast<size_t>(ch);
  return kThermoChannels[i < kThermoChannelCount ? i : 0];
}
