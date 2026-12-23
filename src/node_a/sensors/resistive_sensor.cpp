#include "resistive_sensor.h"

#include <math.h>

#include "../config.h"
#include "../settings.h"
#include "../signal_store.h"

namespace {

// Inputs in the order they are read: the reference first, so each sender
// is worked out with a fresh reference.
constexpr uint8_t kCycle[cfg::kSlowAdcInputs] = {cfg::kAdsInputReference, cfg::kAdsInputOilTemp,
                                                 cfg::kAdsInputFuelLevel,
                                                 cfg::kAdsInputTransTemp};

bool refInRange(float mv) { return mv >= cfg::kSenderRefMinMv && mv <= cfg::kSenderRefMaxMv; }

// Fixed table presets used until applySender() loads the chosen preset at the
// first poll (and if a saved choice could not be built).
const resistive::ChannelConfig& fallbackConfig(size_t i) {
  return i == 0 ? cfg::kOilBoschSender
         : i == 1 ? cfg::kFuel240Sender
                  : cfg::kTransGmSender;
}

}  // namespace

ResistiveSensor::ResistiveSensor(I2cBus& bus)
    : bus_(bus), processors_{resistive::Processor(fallbackConfig(0)),
                             resistive::Processor(fallbackConfig(1)),
                             resistive::Processor(fallbackConfig(2))} {
  static_assert(kResistiveChannelCount == 3, "One processor per resistive channel");
}

void ResistiveSensor::applySender(size_t i) {
  const ResistiveChannel ch = static_cast<ResistiveChannel>(i);
  const SenderChoice want = settings::resistiveSender(ch);
  const SenderChoice& have = senders_[i];
  if (sender_loaded_[i] && have.preset == want.preset && have.r25 == want.r25 &&
      have.beta == want.beta) {
    return;
  }
  resistive::ChannelConfig conf{};
  // settings only stores valid choices; fall back to the default regardless.
  if (!senderConfig(ch, want, beta_tables_[i], conf) &&
      !senderConfig(ch, defaultSender(ch), beta_tables_[i], conf)) {
    conf = fallbackConfig(i);
  }
  processors_[i].configure(conf);
  senders_[i] = want;
  sender_loaded_[i] = true;
}

bool ResistiveSensor::init() {
  // The bus is started once in setup(). The chip is not probed here: a
  // missing ADS1115 reads as a comm-error fault on the installed channels,
  // and it is picked up if it starts answering.
  if (!bus_.ready()) return false;
  for (size_t i = 0; i < kResistiveChannelCount; ++i) channel_faults_[i] = SensorFault::kNone;
  return true;
}

uint32_t ResistiveSensor::pollIntervalMs() const { return cfg::kSlowAdcIntervalMs; }

uint8_t ResistiveSensor::faults() const {
  uint8_t f = 0;
  for (size_t i = 0; i < kResistiveChannelCount; ++i) f |= channel_faults_[i];
  return f;
}

float ResistiveSensor::finishConversion() {
  uint16_t config = 0;
  uint16_t counts = 0;
  if (!bus_.readReg16(cfg::kAds1115Address, ads1115::kRegConfig, config, cfg::kI2cLockTimeoutMs) ||
      !ads1115::conversionDone(config, start_word_) ||
      !bus_.readReg16(cfg::kAds1115Address, ads1115::kRegConversion, counts,
                      cfg::kI2cLockTimeoutMs)) {
    return NAN;
  }
  return ads1115::countsToMv(static_cast<int16_t>(counts), cfg::kAdsPga);
}

void ResistiveSensor::startConversion(uint8_t input) {
  start_word_ = ads1115::startWord(input, cfg::kAdsPga, cfg::kAdsRate);
  input_ = input;
  // A failed start shows up on the next poll: the read-back will not match.
  bus_.writeReg16(cfg::kAds1115Address, ads1115::kRegConfig, start_word_, cfg::kI2cLockTimeoutMs);
  started_ = true;
}

void ResistiveSensor::processChannel(size_t i, float mv, int64_t now_us, SignalStore& store) {
  using p914::SignalState;
  const ResistiveChannelDef& def = kResistiveChannels[i];
  resistive::Processor& p = processors_[i];

  Snapshot snap;
  snap.installed = true;
  snap.read_ok = isfinite(mv) && ref_read_ok_;
  snap.sender_mv = mv;
  snap.ref_mv = ref_mv_;

  applySender(i);
  resistive::Result r;
  if (!snap.read_ok) {
    r = p.updateBad(SensorFault::kCommError);
  } else if (!refInRange(ref_mv_)) {
    r = p.updateBad(SensorFault::kOutOfRange);
  } else {
    r = p.update(mv, ref_mv_, settings::resistiveCalibration(static_cast<ResistiveChannel>(i)));
  }

  if (r.publish) {
    channel_faults_[i] = r.faults;
    store.set(def.signal, r.value, r.state, now_us);
  } else if (!p.hasValue()) {
    // Nothing good read yet: fitted, but not ready.
    store.set(def.signal, NAN, SignalState::kStale, now_us);
  }
  // Otherwise keep the last good value; the store ages it out if this lasts.

  snap.ohms = r.ohms;
  snap.value = r.value;
  snap.state = r.publish ? r.state : store.get(def.signal, now_us).state;
  snap.faults = r.faults;
  publish(i, snap);
}

SensorStatus ResistiveSensor::sample(int64_t now_us, SignalStore& store) {
  using p914::SignalState;

  bool any_installed = false;
  for (size_t i = 0; i < kResistiveChannelCount; ++i) {
    const ResistiveChannelDef& def = kResistiveChannels[i];
    if (settings::installed(def.can_channel)) {
      any_installed = true;
      continue;
    }
    processors_[i].reset();
    channel_faults_[i] = SensorFault::kNone;
    store.set(def.signal, NAN, SignalState::kNotFitted, now_us);
    publish(i, Snapshot{});
  }
  if (!any_installed) {
    // Leave the chip alone; start the cycle afresh when a channel comes on.
    started_ = false;
    next_slot_ = 0;
    ref_mv_ = NAN;
    ref_read_ok_ = false;
    return SensorStatus::kNotReady;
  }

  if (started_) {
    const float mv = finishConversion();
    if (input_ == cfg::kAdsInputReference) {
      ref_mv_ = mv;
      ref_read_ok_ = isfinite(mv);
    } else {
      for (size_t i = 0; i < kResistiveChannelCount; ++i) {
        if (kResistiveChannels[i].ads_input != input_) continue;
        if (settings::installed(kResistiveChannels[i].can_channel)) {
          processChannel(i, mv, now_us, store);
        }
      }
    }
  }
  startConversion(kCycle[next_slot_]);
  next_slot_ = static_cast<uint8_t>((next_slot_ + 1u) % cfg::kSlowAdcInputs);

  const uint8_t f = faults();
  if (f != SensorFault::kNone) return SensorStatus::kError;
  return SensorStatus::kOk;
}

void ResistiveSensor::publish(size_t i, const Snapshot& s) {
  portENTER_CRITICAL(&mux_);
  snapshots_[i] = s;
  portEXIT_CRITICAL(&mux_);
}

ResistiveSensor::Snapshot ResistiveSensor::snapshot(ResistiveChannel ch) const {
  const size_t i = static_cast<size_t>(ch);
  portENTER_CRITICAL(&mux_);
  const Snapshot s = snapshots_[i < kResistiveChannelCount ? i : 0];
  portEXIT_CRITICAL(&mux_);
  return s;
}
