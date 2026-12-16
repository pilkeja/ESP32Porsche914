// board_checks.h - Node B hardware side of the board self-test (hardware
// gate, CLAUDE.md). Same shape as Node A's src/node_a/board_checks.h, for the
// Waveshare ESP32-S3-Touch-LCD-2.8C. Every pass/fail rule is in
// lib/p914_selftest.
//
// Each check prints one console line and records its outcome:
//   [PASS] psram_rw        8128 KiB, 4 patterns, 0 bad words (2210 ms)
//
// Run from setup() only, before the CAN driver and the tasks start (the CAN
// checks borrow the one TWAI controller). The calling task must be subscribed
// to the task watchdog: long checks feed it.
//
// The display, touch, backlight, buzzer and I2C chips are checked by
// src/node_b/dash_hw.* (they are not among the 16 CAN board-check bits).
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
// Bare board: GPIO 19 and 20 follow each other through their jumper, both
// ways, and GPIO 0 (LED data, BOOT button pull-up) reads high.
void gpio(selftest::Report& r);
// Battery ADC (GPIO 4) gives a sane reading.
void adc(selftest::Report& r);
// Self-test mode echo through the GPIO19-GPIO20 jumper (or the transceiver).
void canLoopback(selftest::Report& r);
// Normal mode: is our frame acknowledged, and which nodes can we hear?
void canBus(selftest::Report& r);
void resetHistory(selftest::Report& r, const BootInfo& boot);
// NVS as seen by readBootInfo() at this boot (no extra write).
void nvsFromBoot(selftest::Report& r, const BootInfo& boot);
// Did the bring-up firmware pass on this board (NVS "bringup_ver")?
void bringUpRecord(selftest::Report& r, const BootInfo& boot, bool required);
void skip(selftest::Report& r, uint16_t check, const char* why);

// The short check the dash firmware runs at every boot (hardware gate):
// chip, flash and PSRAM size, a PSRAM pattern on part of it, internal RAM,
// NVS, CAN loopback, reset history and the bring-up record. The display,
// touch and I2C chips are checked by the dash firmware with dash_hw.
selftest::Report runBootCheck(const BootInfo& boot);

// "psram_rw can_loopback" (checks in `mask`, else "none").
void listChecks(uint16_t mask, char* buf, size_t len);

}  // namespace board_checks
