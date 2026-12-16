#include "knock_settings.h"

#include <Arduino.h>
#include <Preferences.h>

#include "../node_a/config.h"

namespace knock_settings {
namespace {

// Stored as one NVS blob; a different version or size loads the defaults.
struct Blob {
  uint8_t version = cfg::kKnockSettingsVersion;
  uint8_t installed_bits = 0;  // bit 0 bank 1, bit 1 bank 2
  uint8_t rsv[2] = {};
  float window_start_deg = 0.0f;
  float window_end_deg = 0.0f;
  float band_hz = 0.0f;
  float gain = 0.0f;
  float threshold_ratio = 0.0f;
  float min_rpm = 0.0f;
  float max_rpm = 0.0f;
};

portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;
knock::Settings g_current;  // guarded by g_mux after begin()
uint32_t g_generation = 0;  // guarded by g_mux
bool g_loaded = false;

Blob toBlob(const knock::Settings& s) {
  Blob b;
  b.installed_bits = static_cast<uint8_t>((s.installed[0] ? 1u : 0u) | (s.installed[1] ? 2u : 0u));
  b.window_start_deg = s.window_start_deg;
  b.window_end_deg = s.window_end_deg;
  b.band_hz = s.band_hz;
  b.gain = s.gain;
  b.threshold_ratio = s.threshold_ratio;
  b.min_rpm = s.min_rpm;
  b.max_rpm = s.max_rpm;
  return b;
}

knock::Settings fromBlob(const Blob& b) {
  knock::Settings s;
  s.installed[0] = (b.installed_bits & 1u) != 0;
  s.installed[1] = (b.installed_bits & 2u) != 0;
  s.window_start_deg = b.window_start_deg;
  s.window_end_deg = b.window_end_deg;
  s.band_hz = b.band_hz;
  s.gain = b.gain;
  s.threshold_ratio = b.threshold_ratio;
  s.min_rpm = b.min_rpm;
  s.max_rpm = b.max_rpm;
  return s;
}

}  // namespace

knock::Settings defaults() {
  knock::Settings s;
  s.installed[0] = true;
  s.installed[1] = true;
  s.window_start_deg = cfg::kKnockDefaultWindowStartDeg;
  s.window_end_deg = cfg::kKnockDefaultWindowEndDeg;
  s.band_hz = cfg::kKnockDefaultBandHz;
  s.gain = cfg::kKnockDefaultGain;
  s.threshold_ratio = cfg::kKnockDefaultThreshold;
  s.min_rpm = cfg::kKnockDefaultMinRpm;
  s.max_rpm = cfg::kKnockDefaultMaxRpm;
  return s;
}

void begin() {
  knock::Settings s = defaults();
  Preferences prefs;
  if (prefs.begin(cfg::kNvsNamespace, true)) {
    Blob b;
    if (prefs.getBytesLength(cfg::kNvsKeyKnock) == sizeof(Blob) &&
        prefs.getBytes(cfg::kNvsKeyKnock, &b, sizeof(b)) == sizeof(b) &&
        b.version == cfg::kKnockSettingsVersion &&
        knock::validSettings(fromBlob(b), cfg::kKnockDegBetweenSparks, nullptr)) {
      s = fromBlob(b);
      g_loaded = true;
    }
    prefs.end();
  }
  portENTER_CRITICAL(&g_mux);
  g_current = s;
  ++g_generation;
  portEXIT_CRITICAL(&g_mux);
}

bool loadedFromNvs() { return g_loaded; }

knock::Settings current() {
  portENTER_CRITICAL(&g_mux);
  const knock::Settings s = g_current;
  portEXIT_CRITICAL(&g_mux);
  return s;
}

uint32_t generation() {
  portENTER_CRITICAL(&g_mux);
  const uint32_t g = g_generation;
  portEXIT_CRITICAL(&g_mux);
  return g;
}

bool apply(const knock::Settings& s, const char** why) {
  if (!knock::validSettings(s, cfg::kKnockDegBetweenSparks, why)) return false;
  const Blob b = toBlob(s);
  Preferences prefs;
  bool ok = prefs.begin(cfg::kNvsNamespace, false);
  if (ok) {
    ok = prefs.putBytes(cfg::kNvsKeyKnock, &b, sizeof(b)) == sizeof(b);
    prefs.end();
  }
  if (!ok) {
    if (why != nullptr) *why = "could not save to NVS";
    return false;
  }
  portENTER_CRITICAL(&g_mux);
  g_current = s;
  ++g_generation;
  portEXIT_CRITICAL(&g_mux);
  return true;
}

}  // namespace knock_settings
