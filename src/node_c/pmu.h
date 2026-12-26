// pmu.h - Node C's AXP2101 power chip on the T-SIM7080G (docs/node_c.md).
//
// The chip sits on the board's own I2C bus (pins::kPmuSda / kPmuScl) and
// switches the modem's supply rails. This module is the only code that talks
// to it: one mutex covers every transaction (CLAUDE.md: I2C only through one
// owner with a mutex). The chip driver is the XPowersLib library.
//
// begin() runs once from setup(). The calls after it may come from any task.
#pragma once

#include <stdint.h>

namespace pmu {

struct Status {
  bool vbus_in = false;       // USB / external 5 V present
  uint16_t vbus_mv = 0;
  uint16_t sys_mv = 0;
  bool battery = false;       // an 18650 is fitted
  uint16_t batt_mv = 0;
  uint16_t dc3_mv = 0;        // modem supply (when on)
  uint16_t bldo1_mv = 0;      // level shifter supply (when on)
};

// Start the I2C bus and look for the AXP2101. False if it does not answer.
bool begin();
bool present();

// Read the power status. False if the chip is missing, did not answer or the
// bus was busy; `out` is then not to be used.
bool status(Status& out);

// Switch on the modem's supplies in the order LILYGO's example uses: DC3 at
// 3.0 V, then BLDO1 at 3.3 V. Does not touch the modem's power key.
bool modemPowerOn();
// Switch the modem's supplies off again.
bool modemPowerOff();
// BLDO2 at 3.3 V feeds the GNSS antenna (LILYGO's GPS example).
bool gnssAntenna(bool on);

// Before a sleep: the chip pulls its interrupt line low when car power returns.
bool wakeOnCarPower();
// Switch the whole board off. Car power returning starts it again.
void shutdown();

}  // namespace pmu
