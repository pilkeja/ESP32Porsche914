#include "ina226_math.h"

namespace ina226 {

using p914::SignalState;

void Tracker::onReading(uint16_t bus_raw, int16_t shunt_raw) {
  bad_reads_ = 0;
  has_reading_ = true;
  mv_ = busMv(bus_raw);
  ma_ = currentMa(shunt_raw, shunt_mohm_);
  const bool volts_ok = mv_ <= kBusMaxMv;
  const bool amps_ok = !shuntClipped(shunt_raw);
  volts_state_ = volts_ok ? SignalState::kOk : SignalState::kFault;
  amps_state_ = amps_ok ? SignalState::kOk : SignalState::kFault;
  faults_ = volts_ok && amps_ok ? p914::fault::kNone : p914::fault::kOutOfRange;
}

void Tracker::onFailedRead() {
  if (!has_reading_) return;  // never measured anything: still not fitted
  if (bad_reads_ < bad_to_fault_) ++bad_reads_;
  if (bad_reads_ < bad_to_fault_) return;
  volts_state_ = SignalState::kFault;
  amps_state_ = SignalState::kFault;
  faults_ = p914::fault::kCommError;
}

}  // namespace ina226
