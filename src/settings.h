// settings.h - Node A settings kept in NVS: which sensor channels are
// installed, and the calibration of each analog, thermocouple and resistive
// (oil temperature, fuel level) channel, and which sender preset each
// resistive channel uses.
//
// Defaults come from config.h. A versioned blob in NVS overrides them; it is
// written only when a value changes. Readers (the sensor task, the frame
// table) and the writer (the console task) share it under a spinlock.
//
// A channel that is not installed is sent as "not fitted" and never counts as
// a fault (docs/node_b_ui.md, "Installed sensors").
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <analog_math.h>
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
bool setCalibration(AnalogChannel ch, const analog::Calibration& cal);
bool setThermoCalibration(ThermoChannel ch, const thermo::Calibration& cal);
bool setResistiveCalibration(ResistiveChannel ch, const resistive::Calibration& cal);
// Switch sender preset; also resets that channel's calibration.
bool setResistiveSender(ResistiveChannel ch, const SenderChoice& choice);

}  // namespace settings
