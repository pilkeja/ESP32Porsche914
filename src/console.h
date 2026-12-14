// console.h - Serial console commands for setting up sensors without
// reflashing. Type a command in the serial monitor and press Enter:
//
//   help                          list the commands
//   sensors                       every channel: installed, pin, value, state
//   install <name|all> on|off     switch a sensor channel on or off
//   cal <name> <offset> <scale>   value = sender curve x scale + offset
//   cal <name> reset              back to offset 0, scale 1
//
// Names: rpm, supply, tps, map, oil, fuel, afr, batt. Changes are saved to
// NVS at once (src/settings.*) and survive a reboot. The dash Sensors screen
// will send the same "installed" change over CAN later.
//
// Runs in its own low-priority task (polls Serial every cfg::kConsolePeriodMs)
// and only reads sensor snapshots, so it never blocks the sensor task.
#pragma once

#include <stddef.h>

class AnalogSensor;

namespace console {

// `sensors` (not owned) are listed by the `sensors` command. Call before
// starting the task.
void begin(AnalogSensor* const* sensors, size_t count);

// FreeRTOS task body.
void task(void*);

}  // namespace console
