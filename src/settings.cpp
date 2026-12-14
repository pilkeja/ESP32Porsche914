#include "settings.h"

#include <Arduino.h>
#include <Preferences.h>

#include <p914_can.h>

#include "config.h"

namespace settings {
namespace {

// Stored as one NVS blob. `version` and `channels` must match this firmware,
// otherwise the defaults load.
struct Blob {
  uint8_t version = cfg::kSettingsVersion;
  uint8_t channels = static_cast<uint8_t>(kAnalogChannelCount);
  uint16_t installed_mask = cfg::kDefaultInstalledMask;
  analog::Calibration cal[kAnalogChannelCount] = {};
};

portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;
Blob g_blob;  // guarded by g_mux after begin()
bool g_loaded = false;

constexpr uint16_t kValidMask =
    static_cast<uint16_t>((1u << p914::sensor_channel::kCount) - 1u);

Blob snapshot() {
  portENTER_CRITICAL(&g_mux);
  const Blob b = g_blob;
  portEXIT_CRITICAL(&g_mux);
  return b;
}

bool save(const Blob& b) {
  Preferences prefs;
  if (!prefs.begin(cfg::kNvsNamespace, false)) return false;
  const size_t n = prefs.putBytes(cfg::kNvsKeySettings, &b, sizeof(b));
  prefs.end();
  return n == sizeof(b);
}

// Saves `next` and makes it current. Only the console task writes, so no
// other writer can slip in between the snapshot and this store.
bool commit(const Blob& next) {
  if (!save(next)) return false;
  portENTER_CRITICAL(&g_mux);
  g_blob = next;
  portEXIT_CRITICAL(&g_mux);
  return true;
}

}  // namespace

void begin() {
  Blob b;
  Preferences prefs;
  if (prefs.begin(cfg::kNvsNamespace, true)) {
    if (prefs.isKey(cfg::kNvsKeySettings) &&
        prefs.getBytesLength(cfg::kNvsKeySettings) == sizeof(Blob)) {
      Blob stored;
      if (prefs.getBytes(cfg::kNvsKeySettings, &stored, sizeof(stored)) == sizeof(stored) &&
          stored.version == cfg::kSettingsVersion &&
          stored.channels == static_cast<uint8_t>(kAnalogChannelCount)) {
        b.installed_mask = static_cast<uint16_t>(stored.installed_mask & kValidMask);
        for (size_t i = 0; i < kAnalogChannelCount; ++i) {
          // A calibration that is no longer valid falls back to the default.
          if (analog::calibrationValid(stored.cal[i], *kAnalogChannels[i].sender)) {
            b.cal[i] = stored.cal[i];
          }
        }
        g_loaded = true;
      }
    }
    prefs.end();
  }
  portENTER_CRITICAL(&g_mux);
  g_blob = b;
  portEXIT_CRITICAL(&g_mux);
}

bool loadedFromNvs() { return g_loaded; }

uint16_t installedMask() { return snapshot().installed_mask; }

bool installed(uint8_t can_channel) {
  return (installedMask() & p914::sensor_channel::mask(can_channel)) != 0;
}

analog::Calibration calibration(AnalogChannel ch) {
  const size_t i = static_cast<size_t>(ch);
  if (i >= kAnalogChannelCount) return analog::Calibration{};
  portENTER_CRITICAL(&g_mux);
  const analog::Calibration c = g_blob.cal[i];
  portEXIT_CRITICAL(&g_mux);
  return c;
}

bool setInstalled(uint8_t can_channel, bool on) {
  const uint16_t bit = p914::sensor_channel::mask(can_channel);
  if (bit == 0) return false;
  Blob next = snapshot();
  const uint16_t mask =
      on ? static_cast<uint16_t>(next.installed_mask | bit)
         : static_cast<uint16_t>(next.installed_mask & static_cast<uint16_t>(~bit));
  if (mask == next.installed_mask) return true;  // no change, no NVS write
  next.installed_mask = mask;
  return commit(next);
}

bool setCalibration(AnalogChannel ch, const analog::Calibration& cal) {
  const size_t i = static_cast<size_t>(ch);
  if (i >= kAnalogChannelCount || !analog::calibrationValid(cal, *kAnalogChannels[i].sender)) {
    return false;
  }
  Blob next = snapshot();
  if (next.cal[i].offset == cal.offset && next.cal[i].scale == cal.scale) return true;
  next.cal[i] = cal;
  return commit(next);
}

}  // namespace settings
