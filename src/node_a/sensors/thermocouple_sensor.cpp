#include "thermocouple_sensor.h"

#include <math.h>

#include "../config.h"
#include "../settings.h"
#include "../signal_store.h"

namespace {
// MAX31855: SPI mode 0, MSB first, 32 bits per read.
const SPISettings kMax31855Spi(cfg::kThermoSpiHz, MSBFIRST, SPI_MODE0);
}  // namespace

ThermocoupleSensor::ThermocoupleSensor(ThermoChannel channel, SpiBus& bus)
    : channel_(channel), def_(thermoChannel(channel)), bus_(bus), processor_(*def_.limits) {}

bool ThermocoupleSensor::init() {
  // The bus is started once in setup(); this sensor only owns its CS pin.
  if (!bus_.ready()) return false;
  bus_.addDevice(def_.cs_pin);
  faults_ = SensorFault::kNone;
  return true;
}

uint32_t ThermocoupleSensor::pollIntervalMs() const { return cfg::kThermoIntervalMs; }

SensorStatus ThermocoupleSensor::sample(int64_t now_us, SignalStore& store) {
  using p914::SignalState;

  Snapshot snap;
  snap.installed = settings::installed(def_.can_channel);
  if (!snap.installed) {
    processor_.reset();
    faults_ = SensorFault::kNone;
    store.set(def_.signal, NAN, SignalState::kNotFitted, now_us);
    store.set(def_.cold_junction, NAN, SignalState::kNotFitted, now_us);
    store.set(def_.chip_faults, 0.0f, SignalState::kNotFitted, now_us);
    store.set(def_.bad_reads, 0.0f, SignalState::kNotFitted, now_us);
    publish(snap);
    return SensorStatus::kNotReady;
  }

  uint8_t buf[4] = {};
  snap.read_ok = bus_.transfer(def_.cs_pin, kMax31855Spi, buf, sizeof(buf), cfg::kSpiLockTimeoutMs);
  snap.raw = (static_cast<uint32_t>(buf[0]) << 24) | (static_cast<uint32_t>(buf[1]) << 16) |
             (static_cast<uint32_t>(buf[2]) << 8) | static_cast<uint32_t>(buf[3]);

  const thermo::Result r = snap.read_ok
                               ? processor_.update(snap.raw, settings::thermoCalibration(channel_))
                               : processor_.updateNoResponse();

  // Diagnostics go out every sample, even while a bad read is debounced.
  store.set(def_.cold_junction, r.cj_c,
            isfinite(r.cj_c) ? SignalState::kOk : SignalState::kStale, now_us);
  store.set(def_.chip_faults, static_cast<float>(r.chip_faults), SignalState::kOk, now_us);
  store.set(def_.bad_reads, static_cast<float>(processor_.badReads()), SignalState::kOk, now_us);

  if (r.publish) {
    faults_ = r.faults;
    store.set(def_.signal, r.value, r.state, now_us);
  } else if (!processor_.hasValue()) {
    // Nothing good read yet: fitted, but not ready.
    store.set(def_.signal, NAN, SignalState::kStale, now_us);
  }
  // Otherwise keep the last good value; the store ages it out if this lasts.

  snap.value = r.value;
  snap.cj_c = r.cj_c;
  snap.state = r.publish ? r.state : store.get(def_.signal, now_us).state;
  snap.faults = r.faults;
  snap.chip_faults = r.chip_faults;
  snap.bad_reads = processor_.badReads();
  publish(snap);

  if (r.state == SignalState::kFault) return SensorStatus::kError;
  return r.publish && r.state == SignalState::kOk ? SensorStatus::kOk : SensorStatus::kNotReady;
}

void ThermocoupleSensor::publish(const Snapshot& s) {
  portENTER_CRITICAL(&mux_);
  snapshot_ = s;
  portEXIT_CRITICAL(&mux_);
}

ThermocoupleSensor::Snapshot ThermocoupleSensor::snapshot() const {
  portENTER_CRITICAL(&mux_);
  const Snapshot s = snapshot_;
  portEXIT_CRITICAL(&mux_);
  return s;
}
