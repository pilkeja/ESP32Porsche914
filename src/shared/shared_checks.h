// shared_checks.h - The board self-test checks that are the same on every
// board: chip, flash, memory, eFuse, NVS, CAN, reset history and the bring-up
// record (hardware gate, CLAUDE.md).
//
// Each check measures one part of the board, lets lib/p914_selftest judge
// it, records the outcome in a selftest::Report and prints one console line:
//   [PASS] psram_rw       262144 bytes, 4 patterns, 0 bad words
//
// They run from setup() only, before the CAN driver and the tasks start (the
// CAN checks borrow the one TWAI controller). The calling task must be
// subscribed to the task watchdog: long checks feed it.
//
// Pins and limits come from the node's own pins.h and config.h (see
// build_src_flags in platformio.ini). What differs per board (GPIO, ADC,
// supply, the list run at every boot) is in the node's own board_checks.*,
// whose header includes this one.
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
// NVS as seen by readBootInfo() at this boot (no extra write).
void nvsFromBoot(selftest::Report& r, const BootInfo& boot);
// Self-test mode echo through the pins (and the transceiver when fitted).
// `sim_tolerant`: in a Wokwi build, a failed echo only warns.
void canLoopback(selftest::Report& r, bool sim_tolerant = false);
// Normal mode: is our frame acknowledged, and which nodes can we hear?
void canBus(selftest::Report& r);
void resetHistory(selftest::Report& r, const BootInfo& boot);
// Did the bring-up firmware pass on this board (NVS "bringup_ver")?
void bringUpRecord(selftest::Report& r, const BootInfo& boot, bool required);
void skip(selftest::Report& r, uint16_t check, const char* why);

// "psram_rw can_loopback" (checks in `mask`, else "none").
void listChecks(uint16_t mask, char* buf, size_t len);

// The 0x1F0 board check record for this report.
p914::BoardCheck toCan(const selftest::Report& r, const BootInfo& boot);

}  // namespace board_checks
