// board_checks.h - Node C hardware side of the board self-test (hardware
// gate, CLAUDE.md). Same shape as Node A's src/node_a/board_checks.h, for the
// ESP32-S3 on the LILYGO T-SIM7080G. Every pass/fail rule is in lib/p914_selftest.
//
// Each check prints one console line and records its outcome:
//   [PASS] psram_rw        131072 bytes, 2 patterns, 0 bad words
//
// Run from setup() only, before the CAN driver and the tasks start (the CAN
// checks borrow the one TWAI controller). The calling task must be subscribed
// to the task watchdog: long checks feed it.
//
// Users: the bring-up firmware (src/node_c/bringup/) runs every check and
// records a pass in NVS; the Node C main firmware runs runBootCheck() at every
// boot and keeps the node out of live operation (relay held off) on a fail.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <p914_can.h>
#include <selftest.h>

#include "boot_info.h"

namespace board_checks {

void chip(selftest::Report& r);
void efuse(selftest::Report& r);
void flashSize(selftest::Report& r);
// Erases, writes and reads back test sectors of the unused "spiffs" partition.
void flashReadWrite(selftest::Report& r);
void psramSize(selftest::Report& r);
// Pattern test on `bytes` of PSRAM (0 = the largest free block).
void psramPattern(selftest::Report& r, size_t bytes, bool full);
void internalRam(selftest::Report& r);
void nvsReadWrite(selftest::Report& r);
void nvsFromBoot(selftest::Report& r, const BootInfo& boot);
// Bare board: internal pulls and shorts on every pull-capable planned pin,
// plus the relay drive -> relay feedback jumper (GPIO 17-18).
void gpio(selftest::Report& r);
// Bare board: GPIO 10 (12 V monitor, ADC1) follows GPIO 11 through its jumper.
void adc(selftest::Report& r);
void canLoopback(selftest::Report& r);
void canBus(selftest::Report& r);
void resetHistory(selftest::Report& r, const BootInfo& boot);
void bringUpRecord(selftest::Report& r, const BootInfo& boot, bool required);
void skip(selftest::Report& r, uint16_t check, const char* why);

// The AXP2101 power chip answers on I2C and sees VBUS. Not one of the 16 CAN
// board-check bits: the result is returned and printed, and the bring-up
// counts a fail. Starts the I2C bus on the first call.
selftest::Outcome powerChip(bool required);

// The SIM7080G modem answers "AT" after the power chip switches its rails on
// and the power key is pulsed. Same reporting as powerChip().
selftest::Outcome modem(bool required);

// The short check run at every boot of the main firmware.
selftest::Report runBootCheck(const BootInfo& boot);

// "psram_rw can_loopback" (checks in `mask`, else "none").
void listChecks(uint16_t mask, char* buf, size_t len);

}  // namespace board_checks
