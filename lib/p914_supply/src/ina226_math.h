// ina226_math.h - INA226 supply monitor: registers, conversions and the rules
// for what a reading means (not fitted, ok, fault).
//
// The module sits between the latched relay's fuse and the DROK converter and
// measures the 12 V feed of Nodes A, B, E and F: volts at VBUS, and amps as
// the voltage across its 10 mOhm shunt (docs/supply_board.md).
//
// Numbers are from the TI data sheet SBOS547C (August 2026). The current is
// worked out here from the shunt voltage register, not read from the chip's
// own current register: that one reads 0 until its calibration register is
// programmed, so a chip that quietly reset would report "0 A".
//
// Pure C++17, no hardware calls: unit tested on native. The driver is
// src/node_a/sensors/supply_sensor.*.
#pragma once

#include <stdint.h>

#include <p914_can.h>

namespace ina226 {

// Registers: 16 bits each, MSB first.
constexpr uint8_t kRegConfig = 0x00;
constexpr uint8_t kRegShunt = 0x01;  // signed, 2.5 uV per count
constexpr uint8_t kRegBus = 0x02;    // 1.25 mV per count, bit 15 always 0
constexpr uint8_t kRegMask = 0x06;   // bit 3: conversion ready
constexpr uint8_t kRegManufacturerId = 0xFE;
constexpr uint8_t kRegDieId = 0xFF;

constexpr uint16_t kManufacturerId = 0x5449;  // "TI"
constexpr uint16_t kConversionReady = 1u << 3;

// Continuous shunt and bus conversions of 1.1 ms each, average of 64: a new
// result about every 141 ms (bit 14 is fixed, as in the reset value 0x4127).
constexpr uint16_t kConfigValue = 0x4000 | (3u << 9) | (4u << 6) | (4u << 3) | 7u;
constexpr uint32_t kUpdateMs = 141;

constexpr float kBusMvPerCount = 1.25f;
constexpr float kShuntUvPerCount = 2.5f;
// The data sheet allows at most 36 V on the inputs.
constexpr float kBusMaxMv = 36000.0f;

// True for an INA226: the low 4 bits of the die ID are the revision (the data
// sheet lists 0x2260 and 0x2261).
constexpr bool isIna226(uint16_t manufacturer_id, uint16_t die_id) {
  return manufacturer_id == kManufacturerId && (die_id & 0xFFF0u) == 0x2260u;
}

constexpr float busMv(uint16_t raw) { return static_cast<float>(raw) * kBusMvPerCount; }

// uV across the shunt divided by mOhm is mA.
constexpr float currentMa(int16_t raw, float shunt_mohm) {
  return static_cast<float>(raw) * kShuntUvPerCount / shunt_mohm;
}

// The shunt reading is at the end of its +-81.92 mV range: the real current is
// this much or more (about 8.2 A with 10 mOhm).
constexpr bool shuntClipped(int16_t raw) { return raw == INT16_MAX || raw == INT16_MIN; }

// What the driver reports, decided from what the chip answered.
//
// - Never found: not fitted, no fault, whatever else happens.
// - 0 V and 0 A are good readings (Node A on USB with the car supply off).
// - Amps at the end of the range, or volts above 36 V: fault on that value
//   only, value kept.
// - `bad_to_fault` failed reads in a row: both faulted (last values kept,
//   comm error) until the chip answers again.
class Tracker {
 public:
  Tracker(float shunt_mohm, uint8_t bad_to_fault)
      : shunt_mohm_(shunt_mohm), bad_to_fault_(bad_to_fault) {}

  void onReading(uint16_t bus_raw, int16_t shunt_raw);
  void onFailedRead();

  bool hasReading() const { return has_reading_; }
  float millivolts() const { return mv_; }
  float milliamps() const { return ma_; }
  p914::SignalState voltsState() const { return volts_state_; }
  p914::SignalState ampsState() const { return amps_state_; }
  uint8_t faults() const { return faults_; }  // p914::fault bits
  // The chip stopped answering for bad_to_fault reads.
  bool lost() const { return (faults_ & p914::fault::kCommError) != 0; }

 private:
  float shunt_mohm_;
  uint8_t bad_to_fault_;
  uint8_t bad_reads_ = 0;
  bool has_reading_ = false;
  float mv_ = 0.0f;
  float ma_ = 0.0f;
  p914::SignalState volts_state_ = p914::SignalState::kNotFitted;
  p914::SignalState amps_state_ = p914::SignalState::kNotFitted;
  uint8_t faults_ = p914::fault::kNone;
};

}  // namespace ina226
