// thermocouple_sensor.h - One Type-K thermocouple on a MAX31855K converter
// (CHT1, CHT2, EGT1), all sharing the thermocouple SPI bus.
//
// Every channel uses this one class; the differences (chip select, signals,
// limits) come from its row in src/node_a/thermo_channels.cpp, and the calibration
// and installed flag from the NVS settings.
//
// Each sample reads the chip's 32-bit word through the SpiBus wrapper, then
// lib/p914_thermo turns it into a value, state and fault bits:
//   - not installed: "not fitted", no fault, nothing read;
//   - installed: OK, or fault (probe open, probe shorted to GND or VCC, no
//     answer on SPI, out of range). A fault is never sent as a temperature.
// A bad read is only reported after a few in a row (ignition noise on the
// leads causes one-off glitches); every bad read is counted for the 0x1F0
// thermocouple record.
#pragma once

#include <Arduino.h>

#include <thermo_math.h>

#include "../sensor_types.h"
#include "../spi_bus.h"
#include "../thermo_channels.h"

class ThermocoupleSensor final : public ISensor {
 public:
  // Latest reading, for the console (copied under a spinlock).
  struct Snapshot {
    bool installed = false;
    uint32_t raw = 0;     // last word read from the chip
    bool read_ok = false; // false: the SPI bus was busy or not started
    float value = 0.0f;
    float cj_c = 0.0f;
    p914::SignalState state = p914::SignalState::kNotFitted;
    uint8_t faults = 0;
    uint8_t chip_faults = 0;
    uint16_t bad_reads = 0;
  };

  ThermocoupleSensor(ThermoChannel channel, SpiBus& bus);

  const char* name() const override { return def_.name; }
  bool init() override;
  uint32_t pollIntervalMs() const override;
  SensorStatus sample(int64_t now_us, SignalStore& store) override;
  uint8_t faults() const override { return faults_; }

  ThermoChannel channel() const { return channel_; }
  const ThermoChannelDef& def() const { return def_; }
  Snapshot snapshot() const;

 private:
  void publish(const Snapshot& s);

  const ThermoChannel channel_;
  const ThermoChannelDef& def_;
  SpiBus& bus_;
  thermo::Processor processor_;
  uint8_t faults_ = SensorFault::kNotInitialized;  // sensor task only

  mutable portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
  Snapshot snapshot_;  // guarded by mux_
};
