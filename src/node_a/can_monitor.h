// can_monitor.h - Decodes received frames with lib/p914_can and prints a
// rate-limited console summary: at most one line per CAN ID per
// cfg::kRxPrintIntervalMs, with the number of frames seen since the last line.
//
// Used only from the can_rx task; not thread-safe.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <p914_can.h>

#include "config.h"

class CanMonitor {
 public:
  void onFrame(const p914::CanFrame& frame, int64_t now_us);

 private:
  struct Entry {
    uint32_t id = 0;
    bool extended = false;
    bool used = false;
    int64_t next_print_us = 0;
    uint32_t count = 0;  // frames since the last printed line
  };

  Entry* find(const p914::CanFrame& frame);
  static void print(const p914::CanFrame& frame, uint32_t count);

  Entry entries_[cfg::kRxPrintMaxIds];
  Entry overflow_;  // shared by IDs once the table is full
};
