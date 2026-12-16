#include "analog_channels.h"

#include <p914_can.h>

#include "config.h"
#include "pins.h"

namespace sc = p914::sensor_channel;

const AnalogChannelDef kAnalogChannels[kAnalogChannelCount] = {
    {"supply", "mV", pins::kSensorSupplySense, SignalId::kSensorSupplyMv, sc::kSensorSupply,
     &cfg::kSensorSupplySender, cfg::kAnalogMediumIntervalMs},
    {"tps", "%", pins::kTpsIn, SignalId::kTps, sc::kTps, &cfg::kTpsSender,
     cfg::kAnalogFastIntervalMs},
    {"map", "kPa", pins::kMapIn, SignalId::kMap, sc::kMap, &cfg::kMapSender,
     cfg::kAnalogFastIntervalMs},
    {"oil", "psi", pins::kOilPressureIn, SignalId::kOilPressure, sc::kOilPressure,
     &cfg::kOilPressureSender, cfg::kAnalogMediumIntervalMs},
    {"fuel", "psi", pins::kFuelPressureIn, SignalId::kFuelPressure, sc::kFuelPressure,
     &cfg::kFuelPressureSender, cfg::kAnalogMediumIntervalMs},
    {"afr", "AFR", pins::kAfrIn, SignalId::kAfr, sc::kAfr, &cfg::kAfrSender,
     cfg::kAnalogMediumIntervalMs},
    {"batt", "mV", pins::kBatterySense, SignalId::kBatteryMv, sc::kBattery, &cfg::kBatterySender,
     cfg::kAnalogSlowIntervalMs},
};

const AnalogChannelDef& analogChannel(AnalogChannel ch) {
  const size_t i = static_cast<size_t>(ch);
  return kAnalogChannels[i < kAnalogChannelCount ? i : 0];
}
