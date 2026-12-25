// supply_sensor.h - Volts and amps of the telemetry 12 V feed, from an INA226
// module (10 mOhm shunt) on Node A's I2C bus, through the I2cBus wrapper.
// Sent on CAN as 0x108 and shown on the dash Diagnostics screen. It measures
// what Nodes A, B, E and F draw, not the battery's charging current, and it
// does not replace the battery divider on GPIO 9 (docs/supply_board.md).
//
// Optional, like the BME280: there is no "installed" switch. At boot and then
// every cfg::kInaDetectRetryMs until it answers, the driver looks for the chip
// at 0x40 and checks its IDs. Never found = "not fitted", never a fault. Once
// it has given a reading, 3 failed reads in a row are a comm error: the last
// values stay, flagged, and the driver sets the chip up again when it answers.
//
// Register maths and the fault rules are pure code in lib/p914_supply (native
// tests).
#pragma once

#include <Arduino.h>

#include <ina226_math.h>

#include "../i2c_bus.h"
#include "../sensor_types.h"

class SupplySensor final : public ISensor {
 public:
  struct Snapshot {
    bool found = false;           // an INA226 has answered since boot
    uint16_t manufacturer_id = 0; // last IDs read, 0 if nothing answered
    uint16_t die_id = 0;
    bool read_ok = false;         // the last read worked
    bool reading_valid = false;   // values below come from a real read
    float millivolts = 0.0f;
    float milliamps = 0.0f;
    uint8_t faults = 0;
    uint32_t reads_ok = 0;
    uint32_t reads_failed = 0;
  };

  explicit SupplySensor(I2cBus& bus);

  const char* name() const override { return "ina226"; }
  bool init() override;
  uint32_t pollIntervalMs() const override;
  SensorStatus sample(int64_t now_us, SignalStore& store) override;
  uint8_t faults() const override;

  Snapshot snapshot() const;

 private:
  bool detect();  // check the IDs and start measuring
  // Registers of one finished measurement; kNotReady while there is none yet.
  SensorStatus read(uint16_t& bus_raw, int16_t& shunt_raw);
  SensorStatus failedRead(int64_t now_us, SignalStore& store);
  void store(int64_t now_us, SignalStore& store) const;
  void publish();

  I2cBus& bus_;
  // Sensor task only:
  ina226::Tracker tracker_;
  bool need_setup_ = true;  // not set up (never found, or lost and not yet back)
  int64_t next_detect_us_ = 0;
  Snapshot local_;

  mutable portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
  Snapshot snapshot_;  // guarded by mux_
};
