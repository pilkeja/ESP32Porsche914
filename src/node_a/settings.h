// settings.h - Node A settings kept in NVS: which sensor channels are
// installed, and the calibration of each analog, thermocouple and resistive
// (oil temperature, fuel level) channel, and which sender preset each
// resistive channel uses.
//
// Defaults come from config.h. A versioned blob in NVS overrides them; it is
// written only when a value changes. Readers (the sensor task, the frame
// table) and the one writer (the console task, which also carries out the
// dash's "set installed" CAN command, src/node_a/can_commands.*) share it under a
// spinlock.
//
// A channel that is not installed is sent as "not fitted" and never counts as
// a fault (docs/node_b_ui.md, "Installed sensors").
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <analog_math.h>
#include <fuel_blend.h>
#include <resistive_math.h>
#include <thermo_math.h>

#include "analog_channels.h"
#include "resistive_channels.h"
#include "thermo_channels.h"

namespace settings {

// Load from NVS (defaults if missing, from an older version, or invalid).
// Call once in setup() before the board check and the sensors.
void begin();

// True when begin() found a saved blob (false = defaults in use).
bool loadedFromNvs();

// Installed flags, one bit per p914::sensor_channel.
uint16_t installedMask();
bool installed(uint8_t can_channel);

analog::Calibration calibration(AnalogChannel ch);
thermo::Calibration thermoCalibration(ThermoChannel ch);
resistive::Calibration resistiveCalibration(ResistiveChannel ch);
// Which sender preset (and NTC R25/B) a resistive channel uses.
SenderChoice resistiveSender(ResistiveChannel ch);

// Change a value and save it to NVS if it changed. Return false if the value
// was rejected or could not be saved (the RAM copy then stays unchanged).
bool setInstalled(uint8_t can_channel, bool on);
// Several channels at once, in one NVS write: each channel in change_mask
// becomes installed or not as its bit in installed_bits says (the CAN
// "set installed" command, already checked with p914::checkSetInstalled).
bool setInstalledBits(uint16_t change_mask, uint16_t installed_bits);
bool setCalibration(AnalogChannel ch, const analog::Calibration& cal);
bool setThermoCalibration(ThermoChannel ch, const thermo::Calibration& cal);
bool setResistiveCalibration(ResistiveChannel ch, const resistive::Calibration& cal);
// Switch sender preset; also resets that channel's calibration.
bool setResistiveSender(ResistiveChannel ch, const SenderChoice& choice);

// Fuel blend that goes into every log (own NVS key "fuel", set from the dash
// Settings screen over CAN or by the console `fuel` command). "Never set" is
// a state of its own: the log then says so instead of guessing.
bool fuelSet();
fuel::Blend fuelBlend();
// Counts every change (and the first set): the frame table sends 0x107 at once when it moves.
uint32_t fuelRevision();
// Save a new blend (no NVS write when it equals the saved one). False if it is
// not valid or could not be saved (nothing changes then).
bool setFuel(const fuel::Blend& blend);

}  // namespace settings
