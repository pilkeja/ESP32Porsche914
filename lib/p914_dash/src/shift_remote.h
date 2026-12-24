// shift_remote.h - the shift light as seen from a node that is not the dash
// (Node C): RPM from 0x100, settings and the alert flash from the dash's
// 0x400. Decides what the strip shows right now.
//
// Pure C++17, no heap, no hardware. Not thread safe: the caller guards it.
#pragma once

#include <stdint.h>

#include <p914_can.h>

#include "shift_light.h"

namespace dash {

class ShiftRemote {
 public:
  // RPM older than this turns the bar off (0x100 is sent at 50 Hz).
  static constexpr int64_t kRpmMaxAgeUs = 100000;
  // A dash frame older than this no longer flashes the strip (sent at 20 Hz).
  static constexpr int64_t kDashMaxAgeUs = 500000;
  // Dash frames resuming after this long a silence play the start-up sweep:
  // the dash and the strip are powered together, Node C is always powered.
  static constexpr int64_t kSweepAfterSilenceUs = 2000000;

  // Feed a received frame. False if it is not one the shift light uses.
  bool onFrame(const p914::CanFrame& frame, int64_t now_us);

  // Play the start-up sweep now (bench test from the console).
  void startSweep(int64_t now_us);

  // What the strip shows now, brightness and current limit already applied.
  // Priority: critical alert flash, then the sweep, then the RPM bar.
  void render(int64_t now_us, LedFrame& out) const;

  // True while the dash's frames are arriving.
  bool dashHeard(int64_t now_us) const;

 private:
  ShiftConfig cfg_;
  p914::EngineFast engine_;
  p914::ShiftLightState dash_;  // last received; defaults until the first one
  int64_t engine_us_ = 0;
  int64_t dash_us_ = 0;
  int64_t sweep_us_ = 0;
  bool engine_seen_ = false;
  bool dash_seen_ = false;
  bool sweeping_ = false;
};

}  // namespace dash
