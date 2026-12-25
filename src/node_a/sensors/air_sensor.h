// air_sensor.h - Air pressure, temperature and humidity from a BME280 (or a
// BMP280, which has no humidity) on Node A's I2C bus, through the I2cBus
// wrapper. The values are logged for tuning (CAN 0x106); the dash does not
// show them.
//
// There is no "installed" switch: the chip is found by itself. At boot and
// then every cfg::kAirDetectRetryMs until it answers, the driver tries
// 0x76 and 0x77 and reads the chip ID (0x60 BME280, 0x56-0x58 BMP280, which
// many cheap "BME280" boards really are). A chip that was never found is
// "not fitted" and never a fault. Once found, 3 failed reads in a row are a
// comm error (the last values stay, flagged), and the driver sets the chip
// up again until it answers.
//
// Register maths and the datasheet compensation are pure code in
// lib/p914_baro (native tests).
#pragma once

#include <Arduino.h>

#include <bme280_math.h>

#include "../i2c_bus.h"
#include "../sensor_types.h"

class AirSensor final : public ISensor {
 public:
  struct Snapshot {
    bme280::Chip chip = bme280::Chip::kNone;  // kNone: not found (yet)
    uint8_t address = 0;
    uint8_t chip_id = 0;          // last ID read, 0 if nothing answered
    bool read_ok = false;         // the last read worked
    bool reading_valid = false;   // values below come from a real read
    float press_hpa = 0.0f;
    float temp_c = 0.0f;
    bool has_humidity = false;
    float humidity_pct = 0.0f;
    uint8_t faults = 0;
    uint32_t reads_ok = 0;
    uint32_t reads_failed = 0;
  };

  explicit AirSensor(I2cBus& bus);

  const char* name() const override { return "bme280"; }
  bool init() override;
  uint32_t pollIntervalMs() const override;
  SensorStatus sample(int64_t now_us, SignalStore& store) override;
  uint8_t faults() const override;

  Snapshot snapshot() const;

 private:
  // Look for the chip at both addresses, read its calibration and start it.
  bool detect();
  bool configure(uint8_t address, bme280::Chip chip);
  // While the chip is lost (comm error), write the last values as faulted
  // again, so they do not turn stale.
  void keepFault(int64_t now_us, SignalStore& store) const;
  void publish(const Snapshot& s);

  I2cBus& bus_;
  // Sensor task only:
  bme280::Calibration cal_;
  bme280::Chip chip_ = bme280::Chip::kNone;
  uint8_t address_ = 0;
  bool need_setup_ = true;   // not set up (never found, or lost and not yet back)
  bool ever_found_ = false;
  uint8_t bad_reads_ = 0;
  int64_t next_detect_us_ = 0;
  Snapshot local_;

  mutable portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
  Snapshot snapshot_;  // guarded by mux_
};
