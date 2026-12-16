// rpm_math.h - Pure RPM math for the Node A RPM sensor: edge capture, glitch
// rejection, period to rpm, engine-stopped timeout, over-rev and filtering.
//
// No Arduino or ESP-IDF headers, so it builds and is unit tested on the
// native platform. The driver (src/node_a/sensors/rpm_sensor.*) owns the ISR, the
// spinlock and the SignalStore writes; everything it decides is here.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace rpm {

// ---------------------------------------------------------------------------
// Edge capture. One EdgeWindow is shared by the ISR and the sensor task, and
// is only touched under the driver's spinlock.
// ---------------------------------------------------------------------------
struct EdgeWindow {
  int64_t last_edge_us = 0;     // time of the last accepted edge
  bool have_edge = false;       // last_edge_us is valid
  uint32_t last_period_us = 0;  // last accepted edge-to-edge period, 0 = none yet
  uint64_t sum_us = 0;          // sum of periods since the last drain()
  uint32_t count = 0;           // periods in sum_us
  uint32_t glitches = 0;        // edges rejected since the last drain()
};

// Record one rising edge at `t_us`. Called from the ISR, so it is forced
// inline (no call into flash) and uses no float, logging or allocation.
//   - An edge closer than `min_gap_us` to the last accepted edge is a glitch:
//     it is counted and otherwise ignored.
//   - An edge more than `max_gap_us` after the last one starts a new run: it
//     becomes the reference edge but gives no period, so the first reading
//     after the engine was stopped is not a meaningless near-zero rpm.
__attribute__((always_inline)) inline void onEdge(EdgeWindow& w, int64_t t_us,
                                                  uint32_t min_gap_us, uint32_t max_gap_us) {
  if (w.have_edge) {
    const int64_t gap_us = t_us - w.last_edge_us;
    if (gap_us < static_cast<int64_t>(min_gap_us)) {
      ++w.glitches;
      return;
    }
    if (gap_us <= static_cast<int64_t>(max_gap_us)) {
      const uint32_t period_us = static_cast<uint32_t>(gap_us);
      w.last_period_us = period_us;
      w.sum_us += period_us;
      ++w.count;
    } else {
      w.last_period_us = 0;
    }
  }
  w.last_edge_us = t_us;
  w.have_edge = true;
}

// Copy the window and reset its per-window counters (sum, count, glitches).
// The edge reference and last period are kept. Call under the spinlock.
inline EdgeWindow drain(EdgeWindow& w) {
  const EdgeWindow snapshot = w;
  w.sum_us = 0;
  w.count = 0;
  w.glitches = 0;
  return snapshot;
}

// Engine speed for an edge-to-edge period. 0 for a zero period or an invalid
// pulses-per-rev setting.
float rpmFromPeriodUs(float period_us, float pulses_per_rev);

// ---------------------------------------------------------------------------
// Per-sample processing (sensor task)
// ---------------------------------------------------------------------------
constexpr size_t kMaxGlitchWindowSamples = 16;

struct Config {
  float pulses_per_rev;           // ignition pulses per crank revolution
  uint32_t zero_timeout_us;       // no edge for this long = engine stopped
  float max_valid_rpm;            // above this the reading is a fault
  float ema_alpha;                // filter weight of the newest reading, 0-1
  size_t glitch_window_samples;   // samples summed into Output::glitches_in_window
};

struct Output {
  bool stopped = true;           // no edge within the timeout (engine off)
  bool over_rev = false;         // rpm_raw > max_valid_rpm
  float rpm = 0.0f;              // filtered
  float rpm_raw = 0.0f;          // unfiltered
  float period_us = 0.0f;        // mean period of this sample; 0 when stopped
  uint32_t glitches_in_window = 0;  // glitches over the last glitch_window_samples samples
};

class Processor {
 public:
  explicit Processor(const Config& cfg);

  // Turn one drained window into a reading at `now_us`.
  //   - Mean period = sum / count, or the last single period when no edge
  //     arrived in this window (normal at low rpm).
  //   - No edge for zero_timeout_us, or no complete period yet: stopped, rpm
  //     0 and the filter is reset. Engine off is not a fault.
  //   - rpm_raw > max_valid_rpm: over_rev (the value is still reported).
  Output update(const EdgeWindow& snapshot, int64_t now_us);

  void reset();

 private:
  Config cfg_;
  float ema_ = 0.0f;
  bool ema_valid_ = false;
  uint32_t glitch_ring_[kMaxGlitchWindowSamples] = {};
  size_t ring_pos_ = 0;
};

}  // namespace rpm
