// knock_logic.h - Knock monitor logic for Node E: listening window timing,
// per-bank background learning and knock detection, and the knock level
// (none / knock / heavy) the dash shows.
//
// One knock sensor per cylinder bank (bank 1 = cylinders 1-2, bank 2 = 3-4).
// The TPIC8101 listens to one sensor per window, so the monitor alternates
// the banks spark by spark. Without a cylinder 1 reference it cannot tell
// which cylinder knocked, only which side.
//
// Monitor only: nothing here changes ignition timing or cuts anything.
//
// No Arduino or ESP-IDF headers: built and unit tested on the native platform.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <p914_can.h>

namespace knock {

constexpr uint8_t kBanks = 2;

// ---------------------------------------------------------------------------
// Settings (defaults in src/node_e/knock_config.h, overridden from NVS)
// ---------------------------------------------------------------------------
struct Settings {
  bool installed[kBanks];      // sensor fitted on bank 1 / bank 2
  float window_start_deg;      // window opens this many crank degrees after the spark
  float window_end_deg;        // ... and closes here
  float band_hz;               // TPIC8101 band-pass centre
  float gain;                  // TPIC8101 gain (0.111-2.0)
  float threshold_ratio;       // reading / background at which it counts as knock
  float min_rpm;               // monitor only inside this speed range
  float max_rpm;
};

// Settings a user may store: false and a reason if something is outside its
// allowed range (window inside 0..`deg_between_sparks` - 10, start < end,
// ratio 1.2-10, rpm 500-9000 with min < max, gain 0.111-2, band 1.2-20 kHz).
bool validSettings(const Settings& s, float deg_between_sparks, const char** why);

// ---------------------------------------------------------------------------
// Listening window
// ---------------------------------------------------------------------------
struct Window {
  uint32_t open_after_spark_us = 0;  // from the spark edge to INT/HOLD high
  uint32_t length_us = 0;            // INT/HOLD high time
};

// Window for one spark-to-spark period (the crank turns `deg_between_sparks`
// between sparks: 180 on a four-cylinder four-stroke).
Window windowFor(uint32_t spark_period_us, float start_deg, float end_deg,
                 float deg_between_sparks);

// Engine speed from the spark-to-spark period. 0 for a zero period.
float rpmFromSparkPeriod(uint32_t spark_period_us, float sparks_per_rev);

// ---------------------------------------------------------------------------
// One bank: learns its background noise and flags knock
// ---------------------------------------------------------------------------
// Engine noise grows with speed, so the background is learned separately in
// rpm bins (500 rpm wide). A bin seen for the first time learns for a few
// readings before it can flag knock; after one drive through the rev range
// every bin is ready. Backgrounds live in RAM and are relearned each boot.
struct DetectorConfig {
  uint32_t bin_rpm = 500;             // width of one background bin
  uint32_t learn_samples = 8;         // readings averaged before a bin can flag knock
  float background_alpha = 1.0f / 32; // background filter weight once learned
  float min_background = 4.0f;        // counts; readings below this are "quiet"
  uint32_t no_signal_samples = 100;   // quiet readings in a row = no signal (fault)
};

struct Detection {
  bool knock = false;  // this reading is knock
  float ratio = 0.0f;  // reading / background (0 while learning)
};

class BankDetector {
 public:
  static constexpr size_t kBins = 20;  // 0-10000 rpm

  explicit BankDetector(const DetectorConfig& cfg = DetectorConfig{}) : cfg_(cfg) {}

  // One integrator reading (0-1023) from a window on this bank at `rpm`.
  // Knock readings never raise the background, so steady knock stays visible.
  Detection update(uint16_t raw, float rpm, float threshold_ratio);

  void reset();  // forget every background (settings changed)

  // About the bin of the last reading.
  bool learning() const;
  float background() const;
  bool noSignal() const { return no_signal_; }

 private:
  struct Bin {
    uint32_t samples = 0;
    float background = 0.0f;
  };
  size_t binFor(float rpm) const;

  DetectorConfig cfg_;
  Bin bin_[kBins];
  size_t last_bin_ = 0;
  uint32_t quiet_run_ = 0;
  bool no_signal_ = false;
};

// ---------------------------------------------------------------------------
// Knock level: none, knock (any event in the last second), heavy (the rate
// stayed at or above `heavy_events_per_s` for `heavy_hold_ms`)
// ---------------------------------------------------------------------------
struct LevelConfig {
  uint32_t heavy_events_per_s = 3;
  uint32_t heavy_hold_ms = 2000;
  uint32_t heavy_clear_ms = 1000;  // rate below the limit this long clears heavy
};

class LevelTracker {
 public:
  explicit LevelTracker(const LevelConfig& cfg = LevelConfig{}) : cfg_(cfg) {}

  void onEvent(int64_t now_us);
  p914::KnockLevel update(int64_t now_us);
  uint32_t eventsLastSecond() const;
  void reset();

 private:
  static constexpr size_t kBuckets = 10;  // 100 ms each
  void advance(int64_t now_us);

  LevelConfig cfg_;
  uint16_t bucket_[kBuckets] = {};
  int64_t bucket_start_us_ = -1;  // start time of bucket_[head_]
  size_t head_ = 0;
  int64_t high_since_us_ = -1;  // rate at or above the heavy limit since
  int64_t low_since_us_ = -1;   // rate below the heavy limit since (while heavy)
  bool heavy_ = false;
};

// ---------------------------------------------------------------------------
// Monitor: ties it together. The driver calls planSpark() on every spark,
// gives the reading of the previous window to onReading(), and calls
// tick() at least every 50 ms.
// ---------------------------------------------------------------------------
struct MonitorConfig {
  float deg_between_sparks = 180.0f;  // four cylinders, four stroke
  float sparks_per_rev = 2.0f;
  uint32_t stopped_after_us = 250000;  // no spark this long = engine stopped
  uint32_t chip_fault_after = 3;       // bad SPI reads in a row = chip fault
  DetectorConfig detector{};
  LevelConfig level{};
};

struct SparkPlan {
  bool open = false;        // arm a listening window for this spark
  uint8_t bank = 0;         // 0 = bank 1, 1 = bank 2
  Window window{};
  float rpm = 0.0f;
};

struct BankStatus {
  p914::SignalState state = p914::SignalState::kNotFitted;
  float background = 0.0f;  // counts, 0 while learning
  bool learning = true;
  bool no_signal = false;
};

class Monitor {
 public:
  explicit Monitor(const MonitorConfig& cfg = MonitorConfig{});

  void setSettings(const Settings& s);  // also forgets the learned backgrounds
  const Settings& settings() const { return settings_; }

  // A spark came `spark_period_us` after the previous one (0 = first spark
  // after a stop). Returns the window to arm for this spark, if any.
  SparkPlan planSpark(uint32_t spark_period_us, int64_t now_us);

  // Reading of the window armed on `bank` (-1 = the SPI read failed).
  // Returns the detection, so the driver can track the frame's peak ratio.
  Detection onReading(uint8_t bank, int raw, int64_t now_us);

  // A planned window could not be armed in time.
  void onWindowMissed() { ++missed_windows_; }

  // Chip init result (advanced mode echo seen) at boot or on a retry.
  void setChipOk(bool ok);
  bool chipOk() const { return chip_ok_; }

  // Call at least every 50 ms, sparks or not: notices a stopped engine and
  // updates the knock level.
  void tick(int64_t now_us);

  BankStatus bank(uint8_t b) const;
  p914::KnockLevel level() const { return level_now_; }
  uint8_t events(uint8_t b) const { return b < kBanks ? events_[b] : 0; }
  float rpm() const { return rpm_; }
  bool monitoring() const { return monitoring_; }
  uint32_t missedWindows() const { return missed_windows_; }
  // knock_diag bits for 0x111.
  uint8_t diagBits(bool missed_since_last) const;

 private:
  bool inRange(float rpm) const;
  bool anyInstalled() const { return settings_.installed[0] || settings_.installed[1]; }

  MonitorConfig cfg_;
  Settings settings_{};
  BankDetector det_[kBanks];
  LevelTracker level_;
  p914::KnockLevel level_now_ = p914::KnockLevel::kNone;
  uint8_t events_[kBanks] = {};
  uint8_t next_bank_ = 0;
  float rpm_ = 0.0f;
  int64_t last_spark_us_ = -1;
  bool monitoring_ = false;
  bool chip_ok_ = false;
  uint32_t bad_reads_run_ = 0;
  uint32_t missed_windows_ = 0;
};

}  // namespace knock
