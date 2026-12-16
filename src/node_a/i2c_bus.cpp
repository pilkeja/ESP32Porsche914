#include "i2c_bus.h"

I2cBus::I2cBus(TwoWire& wire, const char* name) : wire_(wire), name_(name) {}

bool I2cBus::begin(uint8_t sda, uint8_t scl, uint32_t hz, uint16_t timeout_ms) {
  if (mutex_ == nullptr) mutex_ = xSemaphoreCreateMutexStatic(&mutex_buf_);
  // The caller reports a failure (setup() prints it).
  if (mutex_ == nullptr || !wire_.begin(static_cast<int>(sda), static_cast<int>(scl), hz)) {
    ready_ = false;
    return false;
  }
  wire_.setTimeOut(timeout_ms);
  ready_ = true;
  return true;
}

bool I2cBus::lock(uint32_t lock_timeout_ms) {
  if (!ready_) return false;
  if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(lock_timeout_ms)) != pdTRUE) {
    lock_timeouts_ = lock_timeouts_ + 1;
    return false;
  }
  return true;
}

void I2cBus::unlock() { xSemaphoreGive(mutex_); }

bool I2cBus::writeReg16(uint8_t addr, uint8_t reg, uint16_t value, uint32_t lock_timeout_ms) {
  if (!lock(lock_timeout_ms)) return false;
  wire_.beginTransmission(addr);
  wire_.write(reg);
  wire_.write(static_cast<uint8_t>(value >> 8));
  wire_.write(static_cast<uint8_t>(value & 0xFFu));
  const bool ok = wire_.endTransmission(true) == 0;
  unlock();
  if (!ok) errors_ = errors_ + 1;
  return ok;
}

bool I2cBus::readReg16(uint8_t addr, uint8_t reg, uint16_t& value, uint32_t lock_timeout_ms) {
  if (!lock(lock_timeout_ms)) return false;
  bool ok = false;
  wire_.beginTransmission(addr);
  wire_.write(reg);
  // Repeated start: no STOP between the register pointer and the read.
  if (wire_.endTransmission(false) == 0 && wire_.requestFrom(addr, static_cast<size_t>(2), true) == 2) {
    const int hi = wire_.read();
    const int lo = wire_.read();
    if (hi >= 0 && lo >= 0) {
      value = static_cast<uint16_t>((static_cast<uint16_t>(hi) << 8) | static_cast<uint16_t>(lo));
      ok = true;
    }
  }
  unlock();
  if (!ok) errors_ = errors_ + 1;
  return ok;
}

bool I2cBus::writeReg8(uint8_t addr, uint8_t reg, uint8_t value, uint32_t lock_timeout_ms) {
  if (!lock(lock_timeout_ms)) return false;
  wire_.beginTransmission(addr);
  wire_.write(reg);
  wire_.write(value);
  const bool ok = wire_.endTransmission(true) == 0;
  unlock();
  if (!ok) errors_ = errors_ + 1;
  return ok;
}

bool I2cBus::readReg8(uint8_t addr, uint8_t reg, uint8_t& value, uint32_t lock_timeout_ms) {
  if (!lock(lock_timeout_ms)) return false;
  bool ok = false;
  wire_.beginTransmission(addr);
  wire_.write(reg);
  if (wire_.endTransmission(false) == 0 && wire_.requestFrom(addr, static_cast<size_t>(1), true) == 1) {
    const int b = wire_.read();
    if (b >= 0) {
      value = static_cast<uint8_t>(b);
      ok = true;
    }
  }
  unlock();
  if (!ok) errors_ = errors_ + 1;
  return ok;
}

bool I2cBus::write(uint8_t addr, const uint8_t* tx, size_t tx_len, uint32_t lock_timeout_ms) {
  if (!lock(lock_timeout_ms)) return false;
  wire_.beginTransmission(addr);
  const bool queued = wire_.write(tx, tx_len) == tx_len;
  const bool ok = wire_.endTransmission(true) == 0 && queued;
  unlock();
  if (!ok) errors_ = errors_ + 1;
  return ok;
}

bool I2cBus::writeRead(uint8_t addr, const uint8_t* tx, size_t tx_len, uint8_t* rx, size_t rx_len,
                       uint32_t lock_timeout_ms) {
  if (!lock(lock_timeout_ms)) return false;
  bool ok = false;
  wire_.beginTransmission(addr);
  const bool queued = wire_.write(tx, tx_len) == tx_len;
  if (queued && wire_.endTransmission(false) == 0 && wire_.requestFrom(addr, rx_len, true) == rx_len) {
    ok = true;
    for (size_t i = 0; i < rx_len; ++i) {
      const int b = wire_.read();
      if (b < 0) {
        ok = false;
        break;
      }
      rx[i] = static_cast<uint8_t>(b);
    }
  }
  unlock();
  if (!ok) errors_ = errors_ + 1;
  return ok;
}

bool I2cBus::probe(uint8_t addr, uint32_t lock_timeout_ms) {
  if (!lock(lock_timeout_ms)) return false;
  wire_.beginTransmission(addr);
  const bool ok = wire_.endTransmission(true) == 0;
  unlock();
  return ok;
}
