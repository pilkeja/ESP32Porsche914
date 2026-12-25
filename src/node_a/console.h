// console.h - Serial console commands for setting up sensors without
// reflashing. Type a command in the serial monitor and press Enter:
//
//   help                          list the commands
//   sensors                       every channel: installed, pin, value, state
//   install <name|all> on|off     switch a sensor channel on or off
//   cal <name> <offset> <scale>   value = reading x scale + offset
//   cal <name> reset              back to offset 0, scale 1
//   dash install <name|all> on|off  bench only: send the dash's CAN command
//
// Names: rpm, supply, tps, map, oil, fuel, afr, batt, cht1, cht2, egt1, egt2, oiltemp,
// fuellevel, transtemp. Changes are saved to NVS at once (src/node_a/settings.*) and survive a reboot. The dash Sensors screen
// sends the same "installed" change over CAN (0x602); this task carries it
// out too (src/node_a/can_commands.*), so it stays the only settings writer.
//
// Runs in its own low-priority task (polls Serial every cfg::kConsolePeriodMs)
// and only reads sensor snapshots, so it never blocks the sensor task.
#pragma once

#include <stddef.h>

class AnalogSensor;
class ThermocoupleSensor;
class ResistiveSensor;
class AirSensor;
class SupplySensor;

namespace console {

// The sensors (not owned) are listed by the `sensors` command. Call before
// starting the task.
void begin(AnalogSensor* const* analog, size_t analog_count, ThermocoupleSensor* const* thermo,
           size_t thermo_count, ResistiveSensor* resistive, AirSensor* air, SupplySensor* feed);

// FreeRTOS task body.
void task(void*);

}  // namespace console
