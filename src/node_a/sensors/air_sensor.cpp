#include "air_sensor.h"

#include <esp_timer.h>
#include <math.h>

#include "../config.h"
#include "../signal_store.h"

namespace {

using p914::SignalState;

constexpr uint8_t kAddresses[] = {cfg::kBme280Address, cfg::kBme280AltAddress};

}  // namespace

AirSensor::AirSensor(I2cBus& bus) : bus_(bus) {}

bool AirSensor::init() {
  // Always "ready": a missing chip is not a failure, it is looked for again.
  detect();
  next_detect_us_ = esp_timer_get_time() + static_cast<int64_t>(cfg::kAirDetectRetryMs) * 1000;
  return true;
}

uint32_t AirSensor::pollIntervalMs() const { return cfg::kAirPollMs; }

bool AirSensor::configure(uint8_t address, bme280::Chip chip) {
  uint8_t b1[bme280::kCalib1Len];
  const uint8_t reg1 = bme280::kRegCalib1;
  if (!bus_.writeRead(address, &reg1, 1, b1, sizeof(b1), cfg::kI2cLockTimeoutMs)) return false;
  uint8_t h1 = 0;
  uint8_t b2[bme280::kCalib2Len] = {};
  if (chip == bme280::Chip::kBme280) {
    if (!bus_.readReg8(address, bme280::kRegCalibH1, h1, cfg::kI2cLockTimeoutMs)) return false;
    const uint8_t reg2 = bme280::kRegCalib2;
    if (!bus_.writeRead(address, &reg2, 1, b2, sizeof(b2), cfg::kI2cLockTimeoutMs)) return false;
  }
  cal_ = bme280::parseCalibration(b1, h1, chip == bme280::Chip::kBme280 ? b2 : nullptr);
  // Humidity setting first (it only takes effect with the next ctrl_meas write).
  if (chip == bme280::Chip::kBme280 &&
      !bus_.writeReg8(address, bme280::kRegCtrlHum, bme280::kCtrlHumValue, cfg::kI2cLockTimeoutMs)) {
    return false;
  }
  return bus_.writeReg8(address, bme280::kRegConfig, bme280::kConfigValue, cfg::kI2cLockTimeoutMs) &&
         bus_.writeReg8(address, bme280::kRegCtrlMeas, bme280::kCtrlMeasValue,
                        cfg::kI2cLockTimeoutMs);
}

bool AirSensor::detect() {
  if (!bus_.ready()) return false;
  for (const uint8_t address : kAddresses) {
    uint8_t id = 0;
    if (!bus_.readReg8(address, bme280::kRegChipId, id, cfg::kI2cLockTimeoutMs)) continue;
    local_.chip_id = id;
    const bme280::Chip chip = bme280::chipFromId(id);
    if (chip == bme280::Chip::kNone) continue;  // something else answers at this address
    if (!configure(address, chip)) continue;
    chip_ = chip;
    address_ = address;
    need_setup_ = false;
    bad_reads_ = 0;
    ever_found_ = true;
    local_.chip = chip;
    local_.address = address;
    return true;
  }
  return false;
}

SensorStatus AirSensor::sample(int64_t now_us, SignalStore& store) {
  if (need_setup_) {
    // A chip never found is looked for every 10 s, a lost one at every poll.
    if (!ever_found_) {
      if (now_us < next_detect_us_) return SensorStatus::kNotReady;
      next_detect_us_ = now_us + static_cast<int64_t>(cfg::kAirDetectRetryMs) * 1000;
    }
    if (!detect()) {
      keepFault(now_us, store);
      publish(local_);
      return ever_found_ ? SensorStatus::kError : SensorStatus::kNotReady;
    }
  }

  uint8_t d[bme280::kDataLen];
  const uint8_t reg = bme280::kRegData;
  if (!bus_.writeRead(address_, &reg, 1, d, sizeof(d), cfg::kI2cLockTimeoutMs)) {
    ++local_.reads_failed;
    local_.read_ok = false;
    if (bad_reads_ < 255) ++bad_reads_;
    if (bad_reads_ >= cfg::kAirBadReadsToFault) {
      local_.faults = SensorFault::kCommError;
      need_setup_ = true;  // set the chip up again when it answers
    }
    keepFault(now_us, store);
    publish(local_);
    return SensorStatus::kError;
  }

  const bme280::Reading r =
      bme280::compensate(cal_, bme280::parseData(d), chip_ == bme280::Chip::kBme280);
  if (!r.valid) {
    // Skipped channels (the chip has not finished its first measurement) or a
    // bad calibration: not an I2C failure, so no bad-read count.
    local_.read_ok = false;
    publish(local_);
    return SensorStatus::kNotReady;
  }
  bad_reads_ = 0;
  ++local_.reads_ok;
  local_.read_ok = true;
  local_.reading_valid = true;
  local_.press_hpa = r.press_hpa;
  local_.temp_c = r.temp_c;
  local_.has_humidity = r.has_humidity;
  local_.humidity_pct = r.humidity_pct;

  const bool press_ok = r.press_hpa >= cfg::kAirPressMinHpa && r.press_hpa <= cfg::kAirPressMaxHpa;
  const bool temp_ok = r.temp_c >= cfg::kAirTempMinC && r.temp_c <= cfg::kAirTempMaxC;
  local_.faults = (press_ok && temp_ok) ? SensorFault::kNone : SensorFault::kOutOfRange;
  store.set(SignalId::kBaroHpa, r.press_hpa, press_ok ? SignalState::kOk : SignalState::kFault,
            now_us);
  store.set(SignalId::kAirTempC, r.temp_c, temp_ok ? SignalState::kOk : SignalState::kFault,
            now_us);
  if (r.has_humidity) store.set(SignalId::kHumidityPct, r.humidity_pct, SignalState::kOk, now_us);
  publish(local_);
  return SensorStatus::kOk;
}

void AirSensor::keepFault(int64_t now_us, SignalStore& store) const {
  if ((local_.faults & SensorFault::kCommError) == 0 || !local_.reading_valid) return;
  store.set(SignalId::kBaroHpa, local_.press_hpa, SignalState::kFault, now_us);
  store.set(SignalId::kAirTempC, local_.temp_c, SignalState::kFault, now_us);
  if (local_.has_humidity) {
    store.set(SignalId::kHumidityPct, local_.humidity_pct, SignalState::kFault, now_us);
  }
}

uint8_t AirSensor::faults() const { return snapshot().faults; }

AirSensor::Snapshot AirSensor::snapshot() const {
  portENTER_CRITICAL(&mux_);
  const Snapshot s = snapshot_;
  portEXIT_CRITICAL(&mux_);
  return s;
}

void AirSensor::publish(const Snapshot& s) {
  portENTER_CRITICAL(&mux_);
  snapshot_ = s;
  portEXIT_CRITICAL(&mux_);
}
