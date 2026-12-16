// rpm_sensor.h - Engine speed from the conditioned ignition pulse on
// pins::kRpmIn (one rising edge per ignition event).
//
// A GPIO interrupt timestamps each rising edge (glitch rejection in the ISR);
// sample() drains the edges under the spinlock, and lib/p914_rpm turns them
// into rpm. Writes kRpm, kRpmRaw, kRpmPeriodUs, kRpmBits and kRpmGlitches;
// the frame table packs them into 0x100 and 0x101. While RPM is switched off
// in the installed-sensor settings they all read "not fitted".
#pragma once

#include <Arduino.h>

#include <atomic>

#include <rpm_math.h>

#include "../sensor_types.h"

class RpmSensor final : public ISensor {
 public:
  RpmSensor();

  const char* name() const override { return "rpm"; }
  bool init() override;
  uint32_t pollIntervalMs() const override;
  SensorStatus sample(int64_t now_us, SignalStore& store) override;
  uint8_t faults() const override { return faults_; }

  // True while RPM is installed and the engine turns (any task may ask;
  // the CAN set-installed command is refused then). False while RPM is not
  // installed or not started, since there is no way to know.
  bool engineTurning() const { return turning_.load(std::memory_order_relaxed); }

 private:
  static void onEdgeIsr(void* arg);

  // Shared with the ISR; only touched inside mux_.
  portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
  rpm::EdgeWindow window_;

  // Sensor task only.
  rpm::Processor processor_;
  uint8_t faults_ = SensorFault::kNotInitialized;

  // Written by the sensor task, read by the console task (32-bit, so atomic is fine).
  std::atomic<bool> turning_{false};
};
