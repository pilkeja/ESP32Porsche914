// board_checks.h - Node B's part of the board self-test (hardware gate,
// CLAUDE.md), for the Waveshare ESP32-S3-Touch-LCD-2.8C: the GPIO and ADC
// checks, and the list run at every boot. The checks that are the same on
// every board are in src/shared/shared_checks.h, included here. Node B has no
// supply monitor: a brownout shows in the reset history.
//
// The display, touch, backlight, buzzer and I2C chips are checked by
// src/node_b/dash_hw.* (they are not among the 16 CAN board-check bits).
#pragma once

#include "../shared/shared_checks.h"

namespace board_checks {

// Bare board: GPIO 19 and 20 follow each other through their jumper, both
// ways, and GPIO 0 (LED data, BOOT button pull-up) reads high.
void gpio(selftest::Report& r);
// Battery ADC (GPIO 4) gives a sane reading.
void adc(selftest::Report& r);

// The short check the dash firmware runs at every boot (hardware gate):
// chip, flash and PSRAM size, a PSRAM pattern on part of it, internal RAM,
// NVS, CAN loopback, reset history and the bring-up record. The display,
// touch and I2C chips are checked by the dash firmware with dash_hw.
selftest::Report runBootCheck(const BootInfo& boot);

}  // namespace board_checks
