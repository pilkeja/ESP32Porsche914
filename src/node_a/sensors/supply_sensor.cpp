#include "supply_sensor.h"

#include <esp_timer.h>

#include "../config.h"
#include "../signal_store.h"

static_assert(cfg::kInaPollMs > ina226::kUpdateMs,
              "Polled faster than the INA226 finishes a measurement");

SupplySensor::SupplySensor(I2cBus& bus)
    : bus_(bus), tracker_(cfg::kInaShuntMilliohm, cfg::kInaBadReadsToFault) {}

bool SupplySensor::init() {
  // Always "ready": a missing chip is not a failure, it is looked for again.
  detect();
  publish();
  next_detect_us_ = esp_timer_get_time() + static_cast<int64_t>(cfg::kInaDetectRetryMs) * 1000;
  return true;
}

uint32_t SupplySensor::pollIntervalMs() const { return cfg::kInaPollMs; }

bool SupplySensor::detect() {
  if (!bus_.ready()) return false;
  uint16_t manufacturer = 0;
  uint16_t die = 0;
  if (!bus_.readReg16(cfg::kIna226Address, ina226::kRegManufacturerId, manufacturer,
                      cfg::kI2cLockTimeoutMs) ||
      !bus_.readReg16(cfg::kIna226Address, ina226::kRegDieId, die, cfg::kI2cLockTimeoutMs)) {
    return false;
  }
  local_.manufacturer_id = manufacturer;
  local_.die_id = die;
  if (!ina226::isIna226(manufacturer, die)) return false;  // something else is at this address
  // Writing the configuration also starts a fresh measurement.
  if (!bus_.writeReg16(cfg::kIna226Address, ina226::kRegConfig, ina226::kConfigValue,
                       cfg::kI2cLockTimeoutMs)) {
    return false;
  }
  local_.found = true;
  need_setup_ = false;
  return true;
}

SensorStatus SupplySensor::read(uint16_t& bus_raw, int16_t& shunt_raw) {
  uint16_t config = 0;
  uint16_t mask = 0;
  uint16_t shunt = 0;
  if (!bus_.readReg16(cfg::kIna226Address, ina226::kRegConfig, config, cfg::kI2cLockTimeoutMs)) {
    return SensorStatus::kError;
  }
  if (config != ina226::kConfigValue) {
    need_setup_ = true;  // the chip lost power and started again with its defaults
    return SensorStatus::kError;
  }
  if (!bus_.readReg16(cfg::kIna226Address, ina226::kRegMask, mask, cfg::kI2cLockTimeoutMs)) {
    return SensorStatus::kError;
  }
  // The data registers hold 0 until the first measurement is finished, which
  // must not be mistaken for 0 V.
  if ((mask & ina226::kConversionReady) == 0) return SensorStatus::kNotReady;
  if (!bus_.readReg16(cfg::kIna226Address, ina226::kRegBus, bus_raw, cfg::kI2cLockTimeoutMs) ||
      !bus_.readReg16(cfg::kIna226Address, ina226::kRegShunt, shunt, cfg::kI2cLockTimeoutMs)) {
    return SensorStatus::kError;
  }
  shunt_raw = static_cast<int16_t>(shunt);
  return SensorStatus::kOk;
}

SensorStatus SupplySensor::sample(int64_t now_us, SignalStore& out) {
  if (need_setup_) {
    if (!local_.found) {
      // Never seen: a quiet look now and then.
      if (now_us < next_detect_us_) return SensorStatus::kNotReady;
      next_detect_us_ = now_us + static_cast<int64_t>(cfg::kInaDetectRetryMs) * 1000;
    }
    if (!detect()) {
      if (local_.found) return failedRead(now_us, out);
      publish();
      return SensorStatus::kNotReady;
    }
    return SensorStatus::kNotReady;  // the first measurement is on its way
  }

  uint16_t bus_raw = 0;
  int16_t shunt_raw = 0;
  const SensorStatus status = read(bus_raw, shunt_raw);
  if (status == SensorStatus::kNotReady) return status;
  if (status == SensorStatus::kError) return failedRead(now_us, out);

  tracker_.onReading(bus_raw, shunt_raw);
  ++local_.reads_ok;
  local_.read_ok = true;
  store(now_us, out);
  publish();
  return SensorStatus::kOk;
}

SensorStatus SupplySensor::failedRead(int64_t now_us, SignalStore& out) {
  tracker_.onFailedRead();
  ++local_.reads_failed;
  local_.read_ok = false;
  if (tracker_.lost()) {
    need_setup_ = true;
    // Written at every poll while it is lost, so it stays a fault instead of
    // turning stale.
    store(now_us, out);
  }
  publish();
  return SensorStatus::kError;
}

void SupplySensor::store(int64_t now_us, SignalStore& out) const {
  out.set(SignalId::kFeedMv, tracker_.millivolts(), tracker_.voltsState(), now_us);
  out.set(SignalId::kFeedMa, tracker_.milliamps(), tracker_.ampsState(), now_us);
}

uint8_t SupplySensor::faults() const { return snapshot().faults; }

SupplySensor::Snapshot SupplySensor::snapshot() const {
  portENTER_CRITICAL(&mux_);
  const Snapshot s = snapshot_;
  portEXIT_CRITICAL(&mux_);
  return s;
}

void SupplySensor::publish() {
  local_.reading_valid = tracker_.hasReading();
  local_.millivolts = tracker_.millivolts();
  local_.milliamps = tracker_.milliamps();
  local_.faults = tracker_.faults();
  portENTER_CRITICAL(&mux_);
  snapshot_ = local_;
  portEXIT_CRITICAL(&mux_);
}
