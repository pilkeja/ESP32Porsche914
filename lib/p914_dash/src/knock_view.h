// knock_view.h - Node B knock display logic: the two knock bars on the
// Engine tuning screen and the knock part of the Peaks screen.
//
// Implements "Knock display" in docs/node_b_ui.md. Monitor only: this code
// shows what Node E reports and never sends anything back.
//
// Pure C++17, no heap, no hardware; unit tested on native.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "dash_store.h"

namespace dash {

enum class KnockBarColour : uint8_t {
  kGreen,  // under half the threshold
  kAmber,  // half the threshold up to the threshold
  kRed,    // above the threshold: knock
};

// What one bar should draw right now. The bar spans 0 to 2x the threshold,
// so the threshold sits in the middle. Drawn in the segmented style of the
// Engine tuning design (James's EngineTuningidea1): lit segments up to
// `fill`, each segment coloured by where it sits (knockSegmentColour), and a
// marker line at `peak`, which holds the highest reading for 1 s.
struct KnockBar {
  bool visible = false;    // false: bank not fitted, hide the bar
  bool dashes = true;      // true: grey dashes (not listening, stale or fault)
  float fill = 0.0f;       // live reading, 0..1 of the bar
  float peak = 0.0f;       // held peak, 0..1 of the bar (never below fill)
  float ratio = 0.0f;      // live reading, x background (0 = no spark this 50 ms)
  float peak_ratio = 0.0f; // held peak, x background: the number to show
  KnockBarColour colour = KnockBarColour::kGreen;  // colour of the held peak
};

struct KnockBarConfig {
  uint32_t peak_hold_ms = 1000;  // the bar holds its peak this long
  float full_scale = 2.0f;       // bar end, in multiples of the threshold
  // Amber from this fraction of the threshold. 0.75 = 1.5x background at
  // the default 2.0x threshold (James, 2026-12-15), so a healthy engine at
  // about 1.0x reads green.
  float amber_from = 0.75f;
};

// Colour of segment `i` of `segments` (0 = left end): green under
// amber_from of the threshold, amber up to the threshold, red above it.
KnockBarColour knockSegmentColour(size_t i, size_t segments,
                                  const KnockBarConfig& cfg = KnockBarConfig{});
// Number of lit segments for a fill of 0..1 (rounded, so a reading just
// over a segment boundary lights it).
size_t knockSegmentsLit(float fill, size_t segments);

// Engine tuning screen bars. Call update() each time the UI refreshes.
class KnockBars {
 public:
  explicit KnockBars(const KnockBarConfig& cfg = KnockBarConfig{}) : cfg_(cfg) {}

  void update(const DashStore& store, int64_t now_us);
  const KnockBar& bar(size_t bank) const { return bar_[bank < kKnockBanks ? bank : 0]; }

 private:
  KnockBarConfig cfg_;
  KnockBar bar_[kKnockBanks];
  float held_[kKnockBanks] = {0.0f, 0.0f};
  int64_t held_us_[kKnockBanks] = {-1, -1};
};

// Knock on the Peaks screen: highest ratio and knock events per bank since
// the last peak reset (long-press 2 s on the Peaks screen).
class KnockPeaks {
 public:
  // Track the store's latest knock readings. Call with the UI refresh.
  void update(const DashStore& store, int64_t now_us);
  // Zero the peaks; the event counts restart from the store's totals now.
  void reset(const DashStore& store);

  // True once the bank has given an OK reading since the reset.
  bool hasMax(size_t bank) const { return bank < kKnockBanks && has_max_[bank]; }
  float maxRatio(size_t bank) const { return bank < kKnockBanks ? max_[bank] : 0.0f; }
  uint32_t events(size_t bank) const { return bank < kKnockBanks ? events_[bank] : 0; }

 private:
  bool has_max_[kKnockBanks] = {false, false};
  float max_[kKnockBanks] = {0.0f, 0.0f};
  uint32_t base_[kKnockBanks] = {0, 0};
  uint32_t events_[kKnockBanks] = {0, 0};
};

}  // namespace dash
