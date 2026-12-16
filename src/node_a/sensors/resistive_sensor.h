// resistive_sensor.h - The slow resistive senders (oil temperature, fuel
// level) on an ADS1115 16-bit ADC, through the I2cBus wrapper.
//
// One sensor drives the chip and every row of src/node_a/resistive_channels.cpp.
// Each poll it finishes the conversion it started last time and starts the
// next input, in turn: pull-up reference rail (AIN2), oil temperature
// (AIN0), fuel level (AIN1). Nothing waits on the chip: a conversion takes
// about 8 ms and the next poll comes 50 ms later.
//
// lib/p914_resistive turns each reading into a value, state and fault bits:
//   - not installed: "not fitted", no fault, nothing read for that input
//     (and nothing at all when neither channel is installed);
//   - installed: OK, or fault (open circuit, short to ground, out of range,
//     no answer from the ADS1115, reference rail out of range). A bad read is
//     reported only after a few in a row; until then the last value stays.
// Each channel's sender curve is the preset chosen in the NVS settings
// (console `sender`); a change takes effect at the next reading.
#pragma once

#include <Arduino.h>

#include <resistive_math.h>

#include "../i2c_bus.h"
#include "../resistive_channels.h"
#include "../sensor_types.h"

class ResistiveSensor final : public ISensor {
 public:
  // Latest reading of one channel, for the console (copied under a spinlock).
  struct Snapshot {
    bool installed = false;
    bool read_ok = false;  // false: the ADS1115 did not answer
    float sender_mv = 0.0f;
    float ref_mv = 0.0f;
    float ohms = 0.0f;
    float value = 0.0f;
    p914::SignalState state = p914::SignalState::kNotFitted;
    uint8_t faults = 0;
  };

  explicit ResistiveSensor(I2cBus& bus);

  const char* name() const override { return "ads1115"; }
  bool init() override;
  uint32_t pollIntervalMs() const override;
  SensorStatus sample(int64_t now_us, SignalStore& store) override;
  uint8_t faults() const override;

  Snapshot snapshot(ResistiveChannel ch) const;
  // Bus errors so far (no answer or timeout), for the console.
  uint32_t busErrors() const { return bus_.errors() + bus_.lockTimeouts(); }

 private:
  // Finish the conversion started last poll. NaN if it failed.
  float finishConversion();
  void startConversion(uint8_t input);
  void processChannel(size_t i, float mv, int64_t now_us, SignalStore& store);
  // Load channel i's sender from the settings if it changed.
  void applySender(size_t i);
  void publish(size_t i, const Snapshot& s);

  I2cBus& bus_;
  resistive::Processor processors_[kResistiveChannelCount];
  SenderChoice senders_[kResistiveChannelCount];  // what processors_ use now
  bool sender_loaded_[kResistiveChannelCount] = {};
  // Tables for beta-model NTC presets (built once per change, no heap).
  resistive::Point beta_tables_[kResistiveChannelCount][resistive::kBetaPoints] = {};
  uint8_t channel_faults_[kResistiveChannelCount] = {};  // sensor task only
  bool started_ = false;  // a conversion is running
  uint16_t start_word_ = 0;
  uint8_t input_ = 0;      // ADS1115 input of the running conversion
  uint8_t next_slot_ = 0;  // position in the reference / oil / fuel cycle
  float ref_mv_ = NAN;     // last reference reading, NaN if it failed
  bool ref_read_ok_ = false;

  mutable portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
  Snapshot snapshots_[kResistiveChannelCount];  // guarded by mux_
};
