// shift_light_task.h - Node C: runs the shift light strip. The decisions are
// dash::ShiftRemote (lib/p914_dash, native tests); the output is shift_leds.
#pragma once

#include <stdint.h>

#include <p914_can.h>

namespace shift_light_task {

// Claim the RMT output and start the 100 Hz task. False if either failed.
bool begin();

// Feed a received CAN frame. True if it was a shift light frame (0x100, 0x400).
bool onFrame(const p914::CanFrame& frame, int64_t now_us);

// Play the sweep now (console "leds test"). False if the task is not running.
bool test();

}  // namespace shift_light_task
