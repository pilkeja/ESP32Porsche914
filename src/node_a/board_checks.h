// board_checks.h - Hardware side of the board self-test (hardware gate).
//
// Each check measures one part of the board, lets lib/p914_selftest judge
// it, records the outcome in a selftest::Report and prints one console line:
//   [PASS] psram_rw       262144 bytes, 4 patterns, 0 bad words
//
// They run from setup() only, before the CAN driver and the tasks start (the
// CAN checks borrow the one TWAI controller). The calling task must be
// subscribed to the task watchdog: long checks feed it.
//
// Two users:
//   - the bring-up firmware (src/node_a/bringup/), flashed first on every new board,
//     runs every check and records a pass in NVS;
//   - the main firmware runs runBootCheck() at every boot and blocks live
//     operation if it fails.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <p914_can.h>
#include <selftest.h>

#include "boot_info.h"

namespace board_checks {

void chip(selftest::Report& r);
void flashSize(selftest::Report& r);
// Erases, writes and reads back test sectors of the unused "spiffs" partition.
void flashReadWrite(selftest::Report& r);
void psramSize(selftest::Report& r);
// Pattern test on a PSRAM block of `bytes` (0 = the largest free block).
// `full` runs all four patterns, otherwise the two address patterns.
void psramPattern(selftest::Report& r, size_t bytes, bool full);
void internalRam(selftest::Report& r);
void efuse(selftest::Report& r);
void nvsReadWrite(selftest::Report& r);
void nvsFromBoot(selftest::Report& r, const BootInfo& boot);
// Bare board only: internal pulls and pin-to-pin shorts on every planned GPIO.
void gpio(selftest::Report& r);
// Bare board only: every ADC1 input reads its own pull-down and pull-up.
void adc(selftest::Report& r);
// Self-test mode echo through the pins (and the transceiver when fitted).
void canLoopback(selftest::Report& r);
// Bring-up only, after a failed CAN loopback on a real board: drives the CAN
// TX pin as a plain GPIO and reads the RX pin, both ways, and prints whether
// the jumper (or transceiver) is seen. Tells a broken connection from a CAN
// controller problem. Never called in the main firmware.
void canPinsDiagnosis();
// Normal mode: is our frame acknowledged, and which nodes can we hear?
void canBus(selftest::Report& r);
// Battery and 5 V sensor supply, each only while its sensor channel is
// installed (NVS settings). A battery out of range warns; a 5 V supply out of
// range, or either divider open, fails.
void supply(selftest::Report& r, bool battery_installed, bool supply_installed);
void resetHistory(selftest::Report& r, const BootInfo& boot);
void bringUpRecord(selftest::Report& r, const BootInfo& boot, bool required);
void skip(selftest::Report& r, uint16_t check, const char* why);

// The short check run at every boot of the main firmware. The supply checks
// run only for the monitors that are installed (Node A's NVS settings; Node
// E has none).
selftest::Report runBootCheck(const BootInfo& boot, bool battery_installed,
                              bool supply_installed);

// "psram_rw can_loopback" (failed checks, else warned checks, else "none").
void listChecks(uint16_t mask, char* buf, size_t len);

// The 0x1F0 board check record for this report.
p914::BoardCheck toCan(const selftest::Report& r, const BootInfo& boot);

}  // namespace board_checks
