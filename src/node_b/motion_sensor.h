// motion_sensor.h - driver for the QMI8658 motion sensor on the dash board.
//
// poll() never waits: each call does one step of reset, set-up or reading, so
// the motion task keeps its 50 Hz beat. Register values, conversions and fault
// rules are in lib/p914_motion.
#pragma once

#include <stdint.h>

#include <qmi8658.h>

#include "../node_a/i2c_bus.h"
#include "config.h"

class MotionSensor {
 public:
  explicit MotionSensor(I2cBus& bus) : bus_(bus) {}

  // Call every cfg::kMotionPeriodMs from one task.
  void poll();
  const qmi8658::Tracker& tracker() const { return tracker_; }

 private:
  enum class Step : uint8_t { kReset, kSetup, kRead };

  void next(Step step, uint32_t wait_ms);
  bool reset();
  bool setup();
  bool read();

  I2cBus& bus_;
  qmi8658::Tracker tracker_{cfg::kMotionBadToFault};
  Step step_ = Step::kReset;
  uint32_t wait_polls_ = 0;
  uint8_t addr_ = 0;
};
