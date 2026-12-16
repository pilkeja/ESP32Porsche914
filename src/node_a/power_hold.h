// power_hold.h - Node A's ignition sense and the latched telemetry supply
// (docs/wifi_service.md "As built (step 3)"; rules in lib/p914_power).
//
// Every 50 ms the power task reads the ignition sense input (pins::kIgnitionIn,
// low = key on, debounced), runs the key-off rules and drives the supply's
// hold output, GP0 of an MCP23008 I2C GPIO expander (Node A has no free GPIO).
// It also tells the SD logger when to record: with the key on only, so the
// log file is closed cleanly before the supply switches off.
//
// The expander keeps its output through a Node A restart (its RESET pin is
// not wired to the ESP32), so a restart after an update does not drop the
// supply. At power-up the expander's pins are inputs and a pull-down keeps
// the hold off. A missing or failing expander never stops the node: the
// supply then simply follows the key, and garage sessions are refused.
//
// Nothing here touches ignition, fuel or the immobilizer: the ignition line
// is only read, through an optocoupler.
#pragma once

#include <stdint.h>

#include <power_rules.h>

class I2cBus;

namespace power_hold {

struct Status {
  power::State state;
  power::Release last_release;
  bool key_on;            // debounced ignition sense
  bool hold_on;           // what the rules want
  bool expander_ok;       // the expander answered and holds what we wrote
  bool held_at_boot;      // the hold was already on when Node A started
  uint32_t key_offs;      // since boot
  uint32_t in_state_s;    // time in the current state
  uint32_t expander_errors;
};

// Set up the ignition input and look for the expander. Call from setup()
// after the I2C bus is started (it may have failed; then the hold is off).
void begin(I2cBus& bus);

// FreeRTOS task body (cfg::kPowerTaskPrio, period cfg::kPowerTaskPeriodMs).
void task(void*);

// Debounced key state (false until the task has run once). Any task.
bool keyOn();
// The supply can be held for a garage session (expander answering). Any task.
bool canHold();
Status status();

}  // namespace power_hold
