// board_checks.h - Node A's part of the board self-test (hardware gate): the
// GPIO, ADC and supply checks, and the list run at every boot. The checks that
// are the same on every board are in src/shared/shared_checks.h, included
// here. Nodes E and F are the same board type and use this file too.
//
// Two users:
//   - the bring-up firmware (src/node_a/bringup/), flashed first on every new board,
//     runs every check and records a pass in NVS;
//   - the main firmware runs runBootCheck() at every boot and blocks live
//     operation if it fails.
#pragma once

#include "../shared/shared_checks.h"

namespace board_checks {

// Bare board only: internal pulls and pin-to-pin shorts on every planned GPIO.
void gpio(selftest::Report& r);
// Bare board only: every ADC1 input reads its own pull-down and pull-up.
void adc(selftest::Report& r);
// Bring-up only, after a failed CAN loopback on a real board: drives the CAN
// TX pin as a plain GPIO and reads the RX pin, both ways, and prints whether
// the jumper (or transceiver) is seen. Tells a broken connection from a CAN
// controller problem. Never called in the main firmware.
void canPinsDiagnosis();
// Battery and 5 V sensor supply, each only while its sensor channel is
// installed (NVS settings). A battery out of range warns; a 5 V supply out of
// range, or either divider open, fails.
void supply(selftest::Report& r, bool battery_installed, bool supply_installed);

// The short check run at every boot of the main firmware. The supply checks
// run only for the monitors that are installed (Node A's NVS settings; Node
// E has none).
selftest::Report runBootCheck(const BootInfo& boot, bool battery_installed,
                              bool supply_installed);

}  // namespace board_checks
