// key_sense.h - Node A's ignition sense and what happens at key-off
// (docs/wifi_service.md "As built (step 3)"; rules in lib/p914_power).
//
// Every 50 ms the power task reads the ignition sense input (pins::kIgnitionIn,
// low = key on, debounced) and runs the key-off rules. It tells the SD logger
// when to record: with the key on only, so the log file is closed cleanly soon
// after the key goes off. The garage Wi-Fi session asks it for the key.
//
// It switches nothing: James's latched relay powers the node
// (docs/supply_board.md). The ignition line is only read, through an
// optocoupler.
#pragma once

#include <stdint.h>

#include <power_rules.h>

namespace key_sense {

struct Status {
  power::State state;
  bool key_on;               // debounced ignition sense
  bool log_close_timed_out;  // the logger was late at the last key-off
  uint32_t key_offs;         // since boot
  uint32_t in_state_s;       // time in the current state
};

// Set up the ignition input. Call from setup().
void begin();

// FreeRTOS task body (cfg::kPowerTaskPrio, period cfg::kPowerTaskPeriodMs).
void task(void*);

// Debounced key state (false until the task has run once). Any task.
bool keyOn();
Status status();

}  // namespace key_sense
