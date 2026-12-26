// i2c_bus.h - The only way firmware code touches an I2C bus (CLAUDE.md).
//
// One I2cBus owns one TwoWire controller and a mutex. Every transaction takes
// the mutex (with a timeout, never forever), runs, and releases the bus, so
// later users of the bus (a barometer or IMU, see docs/architecture.md) can
// share it safely with the ADS1115.
//
// Node A uses one bus on GPIO 17 (SDA) / 18 (SCL): the ADS1115 for the slow
// resistive senders (oil temperature, fuel level, transmission temperature),
// the BME280 air sensor and the INA226 supply monitor.
//
// Node B (dash) uses one bus on GPIO 15 (SDA) / 7 (SCL), fixed by the board:
// GT911 touch, TCA9554 I/O expander, PCF85063 RTC and QMI8658 IMU.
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

  // 8-bit register write and read (BME280, Node B's I/O expander). Same failure cases.
  bool writeReg8(uint8_t addr, uint8_t reg, uint8_t value, uint32_t lock_timeout_ms);
  bool readReg8(uint8_t addr, uint8_t reg, uint8_t& value, uint32_t lock_timeout_ms);

  // Raw transfers for devices with 16-bit register addresses (Node B's GT911
  // touch controller): write `tx`, then (writeRead) read `rx_len` bytes after
  // a repeated start. Same failure cases as writeReg16.
  bool write(uint8_t addr, const uint8_t* tx, size_t tx_len, uint32_t lock_timeout_ms);
  bool writeRead(uint8_t addr, const uint8_t* tx, size_t tx_len, uint8_t* rx, size_t rx_len,
                 uint32_t lock_timeout_ms);

  // Does a device acknowledge its address? (Bring-up bus scan.)
  bool probe(uint8_t addr, uint32_t lock_timeout_ms);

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
