#include "motion_sensor.h"

void MotionSensor::next(Step step, uint32_t wait_ms) {
  step_ = step;
  wait_polls_ = wait_ms / cfg::kMotionPeriodMs;
}

// Find the chip and restart it, so it starts the same after a dash reset.
bool MotionSensor::reset() {
  for (const uint8_t addr : {cfg::kI2cAddrImu, cfg::kI2cAddrImuAlt}) {
    uint8_t id = 0;
    if (!bus_.readReg8(addr, qmi8658::kRegWhoAmI, id, cfg::kMotionLockMs)) continue;
    if (id != qmi8658::kWhoAmI) continue;
    addr_ = addr;
    return bus_.writeReg8(addr, qmi8658::kRegReset, qmi8658::kResetValue, cfg::kMotionLockMs);
  }
  return false;
}

bool MotionSensor::setup() {
  for (const qmi8658::RegValue& r : qmi8658::kSetup) {
    if (!bus_.writeReg8(addr_, r.reg, r.value, cfg::kMotionLockMs)) return false;
  }
  // The ranges scale every value: make sure they arrived.
  for (const qmi8658::RegValue& r : qmi8658::kSetup) {
    uint8_t value = 0;
    if (!bus_.readReg8(addr_, r.reg, value, cfg::kMotionLockMs) || value != r.value) return false;
  }
  return true;
}

bool MotionSensor::read() {
  uint8_t status = 0;
  if (!bus_.readReg8(addr_, qmi8658::kRegStatus0, status, cfg::kMotionLockMs)) return false;
  if (!qmi8658::hasNewData(status)) return false;
  uint8_t data[qmi8658::kDataLen] = {};
  if (!bus_.writeRead(addr_, &qmi8658::kRegData, 1, data, sizeof(data), cfg::kMotionLockMs)) {
    return false;
  }
  tracker_.onReading(data);
  return true;
}

void MotionSensor::poll() {
  if (wait_polls_ > 0) {
    --wait_polls_;
    return;
  }
  switch (step_) {
    case Step::kReset:
      if (reset()) {
        next(Step::kSetup, cfg::kMotionResetWaitMs);
      } else {
        tracker_.onMissedReading();
        next(Step::kReset, cfg::kMotionRetryMs);
      }
      break;
    case Step::kSetup:
      if (setup()) {
        next(Step::kRead, cfg::kMotionSettleMs);
      } else {
        tracker_.onMissedReading();
        next(Step::kReset, cfg::kMotionRetryMs);
      }
      break;
    case Step::kRead:
      if (!read()) {
        tracker_.onMissedReading();
        if (tracker_.lost()) next(Step::kReset, cfg::kMotionRetryMs);
      }
      break;
  }
}
