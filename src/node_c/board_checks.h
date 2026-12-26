// board_checks.h - Node C's part of the board self-test (hardware gate,
// CLAUDE.md), for the ESP32-S3 on the LILYGO T-SIM7080G: GPIO, ADC, power chip
// and modem, and the list run at every boot. The checks that are the same on
// every board are in src/shared/shared_checks.h, included here.
//
// Users: the bring-up firmware (src/node_c/bringup/) runs every check and
// records a pass in NVS; the Node C main firmware runs runBootCheck() at every
// boot and keeps the node out of live operation (relay held off) on a fail.
#pragma once

#include "../shared/shared_checks.h"

namespace board_checks {

// Bare board: internal pulls and shorts on every pull-capable planned pin,
// plus the relay drive -> relay feedback jumper (GPIO 17-18).
void gpio(selftest::Report& r);
// Bare board: GPIO 10 (12 V monitor, ADC1) follows GPIO 11 through its jumper.
void adc(selftest::Report& r);

// The AXP2101 power chip answers on I2C and sees VBUS. Not one of the 16 CAN
// board-check bits: the result is returned and printed, and the bring-up
// counts a fail. Starts the I2C bus on the first call.
selftest::Outcome powerChip(bool required);

// The SIM7080G modem answers "AT" after the power chip switches its rails on
// and the power key is pulsed. Same reporting as powerChip().
selftest::Outcome modem(bool required);

// The short check run at every boot of the main firmware.
selftest::Report runBootCheck(const BootInfo& boot);

}  // namespace board_checks
