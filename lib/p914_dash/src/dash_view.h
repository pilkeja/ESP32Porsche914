// dash_view.h - Node B display model: everything the screens draw, already
// converted to display units, formatted as text and coloured by state.
//
// buildView() reads the store, the alert engine, the knock bars and the
// peaks, and fills a DashView. The LVGL screens (lib/p914_dash_ui) only copy
// text and colours from it, so every rule about what a value looks like
// ("---" when stale, amber "!" on fault, red with its critical alert, hidden
// when not fitted) lives here and is unit tested on native.
// See docs/node_b_ui.md "Sensor states and startup".
//
// Pure C++17, no heap, no hardware.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "alerts.h"
#include "dash_store.h"
#include "knock_view.h"
#include "peaks.h"
#include "security.h"
#include "wifi_link.h"

namespace dash {

// How a value is drawn.
enum class Tone : uint8_t {
  kNormal,    // OK reading: white
  kWarning,   // OK reading with its warning active: amber
  kCritical,  // OK reading with its critical alert active: red
  kFault,     // the sender says fault: last value in amber with "!"
  kStale,     // nothing to show: grey dashes
};

struct ValueView {
  bool visible = false;    // false: sensor not fitted, hide its tile
  bool has_value = false;  // a number is shown (state OK or fault)
  Tone tone = Tone::kStale;
  char text[12] = "---";   // in display units, without the unit
  float fraction = 0.0f;   // 0..1 along its gauge scale (0 without a value)
};

enum class Units : uint8_t { kImperial, kMetric };

// Which number is big on the Home screen (tap swaps them).
enum class HomeBig : uint8_t { kRpm, kSpeed };

enum class Charge : uint8_t {
  kUnknown,      // no battery reading
  kEngineOff,    // engine stopped: charging not expected
  kCharging,     // engine running, at or above the not-charging clear level
  kNotCharging,  // engine running, below it
};

// Display settings (Node B NVS).
struct ViewSettings {
  Units units = Units::kImperial;
  HomeBig home_big = HomeBig::kRpm;
  float gauge_max_rpm = 7500.0f;  // end of the Home RPM arc and the strip (distributor limiter)
  float shift_rpm = 6500.0f;      // red zone on the arc starts here (the strip goes red here too)
};

// Node B's own CAN counters for the Diagnostics screen.
struct CanCounters {
  uint32_t rx_frames = 0;
  uint32_t tx_frames = 0;
  uint32_t errors = 0;
};

struct NodeView {
  bool fitted = false;
  bool online = false;
  bool lost = false;
  bool mismatch = false;  // protocol version differs
  char state[10] = "--";  // "RUNNING", "BOOTING", "DEGRADED", "FAULT", "LOST", "--"
  char reset[10] = "--";  // reset reason of the last start
  uint8_t protocol = 0;   // 0 when never heard
};

constexpr size_t kPeakCount = static_cast<size_t>(Peak::kCount);
constexpr size_t kMaxFaultList = kSigCount;

struct DashView {
  // Unit labels for the current settings.
  const char* speed_unit = "MPH";
  const char* temp_unit = "\xC2\xB0" "F";
  const char* press_unit = "PSI";
  const char* map_unit = "PSI";

  // Home
  HomeBig home_big = HomeBig::kRpm;
  ValueView rpm, speed, fuel_level, battery;
  Charge charge = Charge::kUnknown;
  float shift_fraction = 0.0f;  // where the red zone starts on the RPM arc
  float gauge_max_rpm = 7500.0f;
  bool gps_fix = false;         // speed has a GPS fix

  // Critical
  ValueView oil, oil_temp, fuel_press, cht, egt;
  ValueView cht1, cht2;  // both heads: cht1 = cylinders 1-2, cht2 = cylinders 3-4
  // Transmission temp, and the second EGT (egt = bank 1, cylinders 1-2; egt2 =
  // bank 2, cylinders 3-4), both from Node A's 0x105. Hidden while the sensor
  // is not fitted.
  ValueView trans_temp, egt2;
  uint8_t cht_head = 0;  // 1 (cylinders 1-2) or 2 (3-4): the head in `cht`; 0 when neither is fitted

  // Engine tuning
  ValueView afr, map, tps;
  KnockBar knock[kKnockBanks];
  char knock_text[kKnockBanks][8] = {"---", "---"};  // held peak, e.g. "1.4x"

  // Peaks
  ValueView peak[kPeakCount];
  bool knock_peak_has[kKnockBanks] = {false, false};
  char knock_peak_text[kKnockBanks][8] = {"---", "---"};
  uint32_t knock_events[kKnockBanks] = {0, 0};

  // Diagnostics
  NodeView node[p914::kNodeMax + 1];
  SecurityStatus security;
  const char* security_label = "NOT FITTED";
  uint8_t cell_bars = kCellUnknown;  // cellBars()
  bool gps_fitted = false;
  uint8_t sats = 0xFF;          // 0xFF: unknown
  const char* fix_text = "--";  // "NO FIX", "2D", "3D", "--"
  p914::SignalState sig_state[kSigCount] = {};  // per signal, for the Sensors screen
  size_t fault_count = 0;       // fitted signals in fault or stale
  Sig faults[kMaxFaultList] = {};
  // Telemetry 12 V feed (INA226 on Node A), in V and A. Hidden while not fitted.
  ValueView supply_v, supply_a;
  CanCounters can;

  // Overlays on every screen
  WifiIcon wifi = WifiIcon::kHidden;
  AlertView alert;
  char ring_title[28] = "";  // critical alert name, e.g. "LOW OIL PRESSURE"
  char ring_value[16] = "";  // its live value with unit, e.g. "4 PSI"
  char banner[28] = "";      // newest warning; empty when none
  char banner_value[16] = "";
  bool waiting_engine = true;  // "Waiting for engine node" until Node A is heard
};

struct ViewSources {
  const DashStore* store = nullptr;
  const AlertEngine* alerts = nullptr;
  const KnockBars* knock = nullptr;
  const KnockPeaks* knock_peaks = nullptr;
  const Peaks* peaks = nullptr;
  ViewSettings settings;
  CanCounters can;
  WifiIcon wifi = WifiIcon::kHidden;  // WifiLink::icon()
};

// Fill `out` from the sources at time now_us. Every source must be set.
void buildView(const ViewSources& src, int64_t now_us, DashView& out);

// A counter in at most four or five characters, so the three CAN counters
// never run into each other: "99999", then "100k", "1.2M", "12M", "1.2G".
// Rounds down, so a count is never shown larger than it is.
void formatCount(uint32_t count, char* out, size_t size);

// Text for a reset reason code from a heartbeat (ESP-IDF esp_reset_reason_t).
const char* resetReasonText(uint8_t code);

}  // namespace dash
