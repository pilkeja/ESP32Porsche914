#include "knock_logic.h"

#include <math.h>

namespace knock {

using p914::KnockLevel;
using p914::SignalState;

bool validSettings(const Settings& s, float deg_between_sparks, const char** why) {
  const char* reason = nullptr;
  if (!(s.window_start_deg >= 0.0f) || !(s.window_end_deg <= deg_between_sparks - 10.0f)) {
    reason = "window must be inside 0 to 170 degrees after the spark";
  } else if (!(s.window_end_deg - s.window_start_deg >= 10.0f)) {
    reason = "window must be at least 10 degrees long";
  } else if (!(s.threshold_ratio >= 1.2f && s.threshold_ratio <= 10.0f)) {
    reason = "threshold must be 1.2 to 10";
  } else if (!(s.min_rpm >= 1000.0f && s.max_rpm <= 9000.0f && s.min_rpm < s.max_rpm)) {
    reason = "rpm range must be inside 1000-9000 with min below max";
  } else if (!(s.gain >= 0.111f && s.gain <= 2.0f)) {
    reason = "gain must be 0.111 to 2.0";
  } else if (!(s.band_hz >= 1200.0f && s.band_hz <= 20000.0f)) {
    reason = "filter must be 1.2 to 20 kHz";
  }
  if (why != nullptr) *why = reason;
  return reason == nullptr;
}

Window windowFor(uint32_t spark_period_us, float start_deg, float end_deg,
                 float deg_between_sparks) {
  Window w;
  if (spark_period_us == 0 || !(deg_between_sparks > 0.0f) || !(end_deg > start_deg) ||
      start_deg < 0.0f) {
    return w;
  }
  const float us_per_deg = static_cast<float>(spark_period_us) / deg_between_sparks;
  w.open_after_spark_us = static_cast<uint32_t>(lroundf(start_deg * us_per_deg));
  w.length_us = static_cast<uint32_t>(lroundf((end_deg - start_deg) * us_per_deg));
  return w;
}

float rpmFromSparkPeriod(uint32_t spark_period_us, float sparks_per_rev) {
  if (spark_period_us == 0 || !(sparks_per_rev > 0.0f)) return 0.0f;
  return 60.0e6f / (static_cast<float>(spark_period_us) * sparks_per_rev);
}

// ---------------------------------------------------------------------------
// BankDetector
// ---------------------------------------------------------------------------
size_t BankDetector::binFor(float rpm) const {
  if (!(rpm > 0.0f) || cfg_.bin_rpm == 0) return 0;
  const size_t b = static_cast<size_t>(rpm / static_cast<float>(cfg_.bin_rpm));
  return b < kBins ? b : kBins - 1;
}

Detection BankDetector::update(uint16_t raw, float rpm, float threshold_ratio) {
  const float r = static_cast<float>(raw);

  if (r < cfg_.min_background) {
    if (quiet_run_ < cfg_.no_signal_samples) ++quiet_run_;
    if (quiet_run_ >= cfg_.no_signal_samples) no_signal_ = true;
  } else {
    quiet_run_ = 0;
    no_signal_ = false;
  }

  last_bin_ = binFor(rpm);
  Bin& bin = bin_[last_bin_];
  Detection d;
  if (bin.samples < cfg_.learn_samples) {
    // Plain running average while learning.
    ++bin.samples;
    bin.background += (r - bin.background) / static_cast<float>(bin.samples);
    return d;
  }

  const float floor = bin.background > cfg_.min_background ? bin.background : cfg_.min_background;
  d.ratio = r / floor;
  d.knock = !no_signal_ && d.ratio >= threshold_ratio;
  if (!d.knock) bin.background += cfg_.background_alpha * (r - bin.background);
  return d;
}

void BankDetector::reset() {
  for (Bin& b : bin_) b = Bin{};
  last_bin_ = 0;
  quiet_run_ = 0;
  no_signal_ = false;
}

bool BankDetector::learning() const { return bin_[last_bin_].samples < cfg_.learn_samples; }

float BankDetector::background() const {
  return learning() ? 0.0f : bin_[last_bin_].background;
}

// ---------------------------------------------------------------------------
// LevelTracker
// ---------------------------------------------------------------------------
namespace {
constexpr int64_t kBucketUs = 100000;
}

void LevelTracker::advance(int64_t now_us) {
  if (bucket_start_us_ < 0 || now_us - bucket_start_us_ >= kBucketUs * static_cast<int64_t>(kBuckets)) {
    // First use, or nothing recorded for a second or more: start clean.
    for (uint16_t& b : bucket_) b = 0;
    bucket_start_us_ = now_us;
    return;
  }
  while (now_us - bucket_start_us_ >= kBucketUs) {
    head_ = (head_ + 1) % kBuckets;
    bucket_[head_] = 0;
    bucket_start_us_ += kBucketUs;
  }
}

void LevelTracker::onEvent(int64_t now_us) {
  advance(now_us);
  if (bucket_[head_] < 0xFFFF) ++bucket_[head_];
}

uint32_t LevelTracker::eventsLastSecond() const {
  uint32_t n = 0;
  for (uint16_t b : bucket_) n += b;
  return n;
}

KnockLevel LevelTracker::update(int64_t now_us) {
  advance(now_us);
  const uint32_t n = eventsLastSecond();
  if (n >= cfg_.heavy_events_per_s) {
    low_since_us_ = -1;
    if (high_since_us_ < 0) high_since_us_ = now_us;
    if (now_us - high_since_us_ >= static_cast<int64_t>(cfg_.heavy_hold_ms) * 1000) heavy_ = true;
  } else {
    high_since_us_ = -1;
    if (heavy_) {
      if (low_since_us_ < 0) low_since_us_ = now_us;
      if (now_us - low_since_us_ >= static_cast<int64_t>(cfg_.heavy_clear_ms) * 1000) {
        heavy_ = false;
        low_since_us_ = -1;
      }
    }
  }
  if (heavy_) return KnockLevel::kHeavy;
  return n > 0 ? KnockLevel::kKnock : KnockLevel::kNone;
}

void LevelTracker::reset() {
  for (uint16_t& b : bucket_) b = 0;
  bucket_start_us_ = -1;
  head_ = 0;
  high_since_us_ = -1;
  low_since_us_ = -1;
  heavy_ = false;
}

// ---------------------------------------------------------------------------
// Monitor
// ---------------------------------------------------------------------------
Monitor::Monitor(const MonitorConfig& cfg)
    : cfg_(cfg), det_{BankDetector(cfg.detector), BankDetector(cfg.detector)}, level_(cfg.level) {}

void Monitor::setSettings(const Settings& s) {
  settings_ = s;
  for (BankDetector& d : det_) d.reset();
  level_.reset();
  level_now_ = KnockLevel::kNone;
  next_bank_ = 0;
}

bool Monitor::inRange(float rpm) const {
  return rpm >= settings_.min_rpm && rpm <= settings_.max_rpm;
}

SparkPlan Monitor::planSpark(uint32_t spark_period_us, int64_t now_us) {
  last_spark_us_ = now_us;
  SparkPlan p;
  rpm_ = rpmFromSparkPeriod(spark_period_us, cfg_.sparks_per_rev);
  p.rpm = rpm_;
  monitoring_ = spark_period_us != 0 && inRange(rpm_) && chip_ok_ && anyInstalled();
  if (!monitoring_) return p;

  uint8_t b = next_bank_;
  if (!settings_.installed[b]) b ^= 1;
  next_bank_ = static_cast<uint8_t>(b ^ 1);

  p.open = true;
  p.bank = b;
  p.window = windowFor(spark_period_us, settings_.window_start_deg, settings_.window_end_deg,
                       cfg_.deg_between_sparks);
  return p;
}

Detection Monitor::onReading(uint8_t bank, int raw, int64_t now_us) {
  if (raw < 0) {
    if (bad_reads_run_ < cfg_.chip_fault_after) ++bad_reads_run_;
    if (bad_reads_run_ >= cfg_.chip_fault_after) chip_ok_ = false;
    return Detection{};
  }
  bad_reads_run_ = 0;
  if (bank >= kBanks || !settings_.installed[bank]) return Detection{};
  const uint16_t value = static_cast<uint16_t>(raw > 1023 ? 1023 : raw);
  const Detection d = det_[bank].update(value, rpm_, settings_.threshold_ratio);
  if (d.knock) {
    ++events_[bank];
    level_.onEvent(now_us);
  }
  return d;
}

void Monitor::setChipOk(bool ok) {
  chip_ok_ = ok;
  if (ok) bad_reads_run_ = 0;
}

void Monitor::tick(int64_t now_us) {
  if (last_spark_us_ < 0 ||
      now_us - last_spark_us_ > static_cast<int64_t>(cfg_.stopped_after_us)) {
    rpm_ = 0.0f;
    monitoring_ = false;
  }
  level_now_ = level_.update(now_us);
}

BankStatus Monitor::bank(uint8_t b) const {
  BankStatus s;
  if (b >= kBanks || !settings_.installed[b]) return s;  // not fitted
  const BankDetector& d = det_[b];
  s.learning = d.learning();
  s.no_signal = d.noSignal();
  s.background = d.background();
  if (!chip_ok_ || s.no_signal) {
    s.state = SignalState::kFault;
  } else if (!monitoring_ || s.learning) {
    s.state = SignalState::kStale;
  } else {
    s.state = SignalState::kOk;
  }
  return s;
}

uint8_t Monitor::diagBits(bool missed_since_last) const {
  namespace kd = p914::knock_diag;
  uint8_t bits = 0;
  if (!chip_ok_) bits |= kd::kChipNoAnswer;
  if (settings_.installed[0] && det_[0].noSignal()) bits |= kd::kBank1NoSignal;
  if (settings_.installed[1] && det_[1].noSignal()) bits |= kd::kBank2NoSignal;
  if (missed_since_last) bits |= kd::kWindowMissed;
  if (!monitoring_) bits |= kd::kOutsideRpm;
  if ((settings_.installed[0] && det_[0].learning()) ||
      (settings_.installed[1] && det_[1].learning())) {
    bits |= kd::kLearning;
  }
  return bits;
}

}  // namespace knock
