// i2c_bus.h - The only way firmware code touches an I2C bus (CLAUDE.md).
//
// One I2cBus owns one TwoWire controller and a mutex. Every transaction takes
// the mutex (with a timeout, never forever), runs, and releases the bus, so
// later users of the bus (a barometer or IMU, see docs/architecture.md) can
// share it safely with the ADS1115.
//
// Node A uses one bus on GPIO 17 (SDA) / 18 (SCL): the ADS1115 for the slow
// resistive senders (oil temperature, fuel level), and the GPIO expander that
// holds the latched telemetry supply (power_hold).
#pragma once

#include <Arduino.h>
#include <Wire.h>

class I2cBus {
 public:
  I2cBus(TwoWire& wire, const char* name);

  // Start the controller on these pins at `hz`. `timeout_ms` caps one
  // transaction (a stuck slave cannot hold the task). Call from setup().
  bool begin(uint8_t sda, uint8_t scl, uint32_t hz, uint16_t timeout_ms);

  // Write a 16-bit register (MSB first, the order the ADS1115 and most
  // sensors use). False if the bus was busy for `lock_timeout_ms`, not
  // started, or the device did not acknowledge.
  bool writeReg16(uint8_t addr, uint8_t reg, uint16_t value, uint32_t lock_timeout_ms);

  // Read a 16-bit register (MSB first). Same failure cases as writeReg16.
  bool readReg16(uint8_t addr, uint8_t reg, uint16_t& value, uint32_t lock_timeout_ms);

  // 8-bit register write and read (GPIO expanders). Same failure cases.
  bool writeReg8(uint8_t addr, uint8_t reg, uint8_t value, uint32_t lock_timeout_ms);
  bool readReg8(uint8_t addr, uint8_t reg, uint8_t& value, uint32_t lock_timeout_ms);

  bool ready() const { return ready_; }
  const char* name() const { return name_; }
  // Transactions the device did not acknowledge or that timed out (never reset).
  uint32_t errors() const { return errors_; }
  // Transactions given up because the bus stayed busy (never reset).
  uint32_t lockTimeouts() const { return lock_timeouts_; }

 private:
  bool lock(uint32_t lock_timeout_ms);
  void unlock();

  TwoWire& wire_;
  const char* name_;
  StaticSemaphore_t mutex_buf_;
  SemaphoreHandle_t mutex_ = nullptr;
  bool ready_ = false;
  volatile uint32_t errors_ = 0;
  volatile uint32_t lock_timeouts_ = 0;
};
