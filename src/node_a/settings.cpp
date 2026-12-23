#include "settings.h"

#include <Arduino.h>
#include <Preferences.h>

#include <p914_can.h>

#include "config.h"

namespace settings {
namespace {

// Stored as one NVS blob. `version` and the channel counts must match this
// firmware, otherwise the defaults load (versions 1 to 4 are migrated, see
// begin()). The older layouts below keep the channel counts they were saved
// with, so adding a channel never changes their size.
struct Blob {
  uint8_t version = cfg::kSettingsVersion;
  uint8_t channels = static_cast<uint8_t>(kAnalogChannelCount);
  uint16_t installed_mask = cfg::kDefaultInstalledMask;
  analog::Calibration cal[kAnalogChannelCount] = {};
  uint8_t thermo_channels = static_cast<uint8_t>(kThermoChannelCount);
  thermo::Calibration thermo_cal[kThermoChannelCount] = {};
  uint8_t resistive_channels = static_cast<uint8_t>(kResistiveChannelCount);
  resistive::Calibration resistive_cal[kResistiveChannelCount] = {};
  SenderChoice sender[kResistiveChannelCount] = {};  // set to the defaults in begin()
};

// Channel counts of the older layouts (before EGT2 and the transmission temperature).
constexpr size_t kOldThermoChannels = 3;
constexpr size_t kOldResistiveChannels = 2;

// Version 4 (before EGT CYL 3&4 and the transmission temperature): 3
// thermocouples, 2 resistive channels. Migrated: everything is kept, the two
// new channels start with the defaults and "not installed".
struct BlobV4 {
  uint8_t version;
  uint8_t channels;
  uint16_t installed_mask;
  analog::Calibration cal[kAnalogChannelCount];
  uint8_t thermo_channels;
  thermo::Calibration thermo_cal[kOldThermoChannels];
  uint8_t resistive_channels;
  resistive::Calibration resistive_cal[kOldResistiveChannels];
  SenderChoice sender[kOldResistiveChannels];
};
constexpr uint8_t kSettingsVersionV4 = 4;

// Version 3 (oil temperature and fuel level change): no sender presets.
struct BlobV3 {
  uint8_t version;
  uint8_t channels;
  uint16_t installed_mask;
  analog::Calibration cal[kAnalogChannelCount];
  uint8_t thermo_channels;
  thermo::Calibration thermo_cal[kOldThermoChannels];
  uint8_t resistive_channels;
  resistive::Calibration resistive_cal[kOldResistiveChannels];
};
constexpr uint8_t kSettingsVersionV3 = 3;

// Version 2 (thermocouples change): no resistive calibration. Kept only so an
// existing board keeps its installed flags and its other calibration.
struct BlobV2 {
  uint8_t version;
  uint8_t channels;
  uint16_t installed_mask;
  analog::Calibration cal[kAnalogChannelCount];
  uint8_t thermo_channels;
  thermo::Calibration thermo_cal[kOldThermoChannels];
};
constexpr uint8_t kSettingsVersionV2 = 2;

// Version 1 (analog sensors change): no thermocouple calibration. Kept only
// so an existing board keeps its installed flags and analog calibration.
struct BlobV1 {
  uint8_t version;
  uint8_t channels;
  uint16_t installed_mask;
  analog::Calibration cal[kAnalogChannelCount];
};
constexpr uint8_t kSettingsVersionV1 = 1;
// begin() tells the versions apart by size first.
static_assert(sizeof(Blob) != sizeof(BlobV4) && sizeof(Blob) != sizeof(BlobV3) &&
                  sizeof(Blob) != sizeof(BlobV2) && sizeof(Blob) != sizeof(BlobV1) &&
                  sizeof(BlobV4) != sizeof(BlobV3) && sizeof(BlobV4) != sizeof(BlobV2) &&
                  sizeof(BlobV4) != sizeof(BlobV1) && sizeof(BlobV3) != sizeof(BlobV2) &&
                  sizeof(BlobV3) != sizeof(BlobV1) && sizeof(BlobV2) != sizeof(BlobV1),
              "Settings blob versions must differ in size");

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

// Saves `next` and makes it current. Only the console task writes (console
// commands and the CAN set-installed command both run there), so no
// other writer can slip in between the snapshot and this store.
bool commit(const Blob& next) {
  if (!save(next)) return false;
  portENTER_CRITICAL(&g_mux);
  g_blob = next;
  portEXIT_CRITICAL(&g_mux);
  return true;
}

// Copy the parts of a stored blob that are still valid into `b`.
void adopt(Blob& b, uint16_t installed_mask, const analog::Calibration* cal) {
  b.installed_mask = static_cast<uint16_t>(installed_mask & kValidMask);
  for (size_t i = 0; i < kAnalogChannelCount; ++i) {
    // A calibration that is no longer valid falls back to the default.
    if (analog::calibrationValid(cal[i], *kAnalogChannels[i].sender)) b.cal[i] = cal[i];
  }
}

// `count` is how many channels the stored layout has (the first ones, in
// ThermoChannel order).
void adoptThermo(Blob& b, const thermo::Calibration* cal, size_t count) {
  for (size_t i = 0; i < count && i < kThermoChannelCount; ++i) {
    if (thermo::calibrationValid(cal[i])) b.thermo_cal[i] = cal[i];
  }
}

struct FuelRecord {
  uint8_t version = cfg::kFuelSettingsVersion;
  uint8_t set = 0;  // 0 = never set
  fuel::Blend blend;
};
static_assert(sizeof(FuelRecord) == 5, "FuelRecord is stored in NVS as it is");

FuelRecord g_fuel;
uint32_t g_fuel_revision = 0;

}  // namespace

void begin() {
  Blob b;
  for (size_t i = 0; i < kResistiveChannelCount; ++i) {
    b.sender[i] = defaultSender(static_cast<ResistiveChannel>(i));
  }
  bool migrated = false;
  Preferences prefs;
  if (prefs.begin(cfg::kNvsNamespace, true)) {
    const size_t len =
        prefs.isKey(cfg::kNvsKeySettings) ? prefs.getBytesLength(cfg::kNvsKeySettings) : 0;
    if (len == sizeof(Blob)) {
      Blob stored;
      if (prefs.getBytes(cfg::kNvsKeySettings, &stored, sizeof(stored)) == sizeof(stored) &&
          stored.version == cfg::kSettingsVersion &&
          stored.channels == static_cast<uint8_t>(kAnalogChannelCount) &&
          stored.thermo_channels == static_cast<uint8_t>(kThermoChannelCount) &&
          stored.resistive_channels == static_cast<uint8_t>(kResistiveChannelCount)) {
        adopt(b, stored.installed_mask, stored.cal);
        adoptThermo(b, stored.thermo_cal, kThermoChannelCount);
        for (size_t i = 0; i < kResistiveChannelCount; ++i) {
          const ResistiveChannel ch = static_cast<ResistiveChannel>(i);
          // A sender that is no longer valid falls back to the default, and
          // so does its calibration (it was made for the other sender).
          if (!senderValid(ch, stored.sender[i])) continue;
          b.sender[i] = stored.sender[i];
          if (calibrationValid(ch, b.sender[i], stored.resistive_cal[i])) {
            b.resistive_cal[i] = stored.resistive_cal[i];
          }
        }
        g_loaded = true;
      }
    } else if (len == sizeof(BlobV4)) {
      BlobV4 stored;
      if (prefs.getBytes(cfg::kNvsKeySettings, &stored, sizeof(stored)) == sizeof(stored) &&
          stored.version == kSettingsVersionV4 &&
          stored.channels == static_cast<uint8_t>(kAnalogChannelCount) &&
          stored.thermo_channels == static_cast<uint8_t>(kOldThermoChannels) &&
          stored.resistive_channels == static_cast<uint8_t>(kOldResistiveChannels)) {
        adopt(b, stored.installed_mask, stored.cal);
        adoptThermo(b, stored.thermo_cal, kOldThermoChannels);
        for (size_t i = 0; i < kOldResistiveChannels; ++i) {
          const ResistiveChannel ch = static_cast<ResistiveChannel>(i);
          if (!senderValid(ch, stored.sender[i])) continue;
          b.sender[i] = stored.sender[i];
          if (calibrationValid(ch, b.sender[i], stored.resistive_cal[i])) {
            b.resistive_cal[i] = stored.resistive_cal[i];
          }
        }
        g_loaded = true;
        migrated = true;
      }
    } else if (len == sizeof(BlobV3)) {
      BlobV3 stored;
      if (prefs.getBytes(cfg::kNvsKeySettings, &stored, sizeof(stored)) == sizeof(stored) &&
          stored.version == kSettingsVersionV3 &&
          stored.channels == static_cast<uint8_t>(kAnalogChannelCount) &&
          stored.thermo_channels == static_cast<uint8_t>(kOldThermoChannels)) {
        // Sender presets: defaults. The old oil and fuel calibration was made
        // for the VDO curves, so it is dropped as well.
        adopt(b, stored.installed_mask, stored.cal);
        adoptThermo(b, stored.thermo_cal, kOldThermoChannels);
        g_loaded = true;
        migrated = true;
      }
    } else if (len == sizeof(BlobV2)) {
      BlobV2 stored;
      if (prefs.getBytes(cfg::kNvsKeySettings, &stored, sizeof(stored)) == sizeof(stored) &&
          stored.version == kSettingsVersionV2 &&
          stored.channels == static_cast<uint8_t>(kAnalogChannelCount) &&
          stored.thermo_channels == static_cast<uint8_t>(kOldThermoChannels)) {
        adopt(b, stored.installed_mask, stored.cal);  // resistive senders: defaults
        adoptThermo(b, stored.thermo_cal, kOldThermoChannels);
        g_loaded = true;
        migrated = true;
      }
    } else if (len == sizeof(BlobV1)) {
      BlobV1 stored;
      if (prefs.getBytes(cfg::kNvsKeySettings, &stored, sizeof(stored)) == sizeof(stored) &&
          stored.version == kSettingsVersionV1 &&
          stored.channels == static_cast<uint8_t>(kAnalogChannelCount)) {
        adopt(b, stored.installed_mask, stored.cal);  // thermocouples, resistive: defaults
        g_loaded = true;
        migrated = true;
      }
    }
    prefs.end();
  }
  portENTER_CRITICAL(&g_mux);
  g_blob = b;
  portEXIT_CRITICAL(&g_mux);
  // Rewrite in the current layout so the migration runs once.
  if (migrated) save(b);

  // The fuel blend has its own key, so it never depends on the settings version.
  FuelRecord fr;
  Preferences fuel_prefs;
  if (fuel_prefs.begin(cfg::kNvsNamespace, true)) {
    FuelRecord stored;
    if (fuel_prefs.isKey(cfg::kNvsKeyFuel) &&
        fuel_prefs.getBytes(cfg::kNvsKeyFuel, &stored, sizeof(stored)) == sizeof(stored) &&
        stored.version == cfg::kFuelSettingsVersion && stored.set == 1 && fuel::valid(stored.blend)) {
      fr = stored;
    }
    fuel_prefs.end();
  }
  portENTER_CRITICAL(&g_mux);
  g_fuel = fr;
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

thermo::Calibration thermoCalibration(ThermoChannel ch) {
  const size_t i = static_cast<size_t>(ch);
  if (i >= kThermoChannelCount) return thermo::Calibration{};
  portENTER_CRITICAL(&g_mux);
  const thermo::Calibration c = g_blob.thermo_cal[i];
  portEXIT_CRITICAL(&g_mux);
  return c;
}

SenderChoice resistiveSender(ResistiveChannel ch) {
  const size_t i = static_cast<size_t>(ch);
  if (i >= kResistiveChannelCount) return SenderChoice{};
  portENTER_CRITICAL(&g_mux);
  const SenderChoice c = g_blob.sender[i];
  portEXIT_CRITICAL(&g_mux);
  return c;
}

resistive::Calibration resistiveCalibration(ResistiveChannel ch) {
  const size_t i = static_cast<size_t>(ch);
  if (i >= kResistiveChannelCount) return resistive::Calibration{};
  portENTER_CRITICAL(&g_mux);
  const resistive::Calibration c = g_blob.resistive_cal[i];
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

bool setInstalledBits(uint16_t change_mask, uint16_t installed_bits) {
  if (change_mask == 0 || (change_mask & ~kValidMask) != 0) return false;
  Blob next = snapshot();
  p914::SetInstalled req;
  req.change_mask = change_mask;
  req.installed_bits = installed_bits;
  const uint16_t mask = p914::applySetInstalled(next.installed_mask, req);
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

bool setThermoCalibration(ThermoChannel ch, const thermo::Calibration& cal) {
  const size_t i = static_cast<size_t>(ch);
  if (i >= kThermoChannelCount || !thermo::calibrationValid(cal)) return false;
  Blob next = snapshot();
  if (next.thermo_cal[i].offset == cal.offset && next.thermo_cal[i].scale == cal.scale) return true;
  next.thermo_cal[i] = cal;
  return commit(next);
}

bool setResistiveCalibration(ResistiveChannel ch, const resistive::Calibration& cal) {
  const size_t i = static_cast<size_t>(ch);
  if (i >= kResistiveChannelCount) return false;
  Blob next = snapshot();
  if (!calibrationValid(ch, next.sender[i], cal)) return false;
  if (next.resistive_cal[i].offset == cal.offset && next.resistive_cal[i].scale == cal.scale) {
    return true;
  }
  next.resistive_cal[i] = cal;
  return commit(next);
}

bool setResistiveSender(ResistiveChannel ch, const SenderChoice& choice) {
  const size_t i = static_cast<size_t>(ch);
  if (i >= kResistiveChannelCount || !senderValid(ch, choice)) return false;
  Blob next = snapshot();
  const SenderChoice& old = next.sender[i];
  if (old.preset == choice.preset && old.r25 == choice.r25 && old.beta == choice.beta) return true;
  next.sender[i] = choice;
  // The calibration was made for the old sender: start again from none.
  next.resistive_cal[i] = resistive::Calibration{};
  return commit(next);
}

bool fuelSet() {
  portENTER_CRITICAL(&g_mux);
  const bool set = g_fuel.set == 1;
  portEXIT_CRITICAL(&g_mux);
  return set;
}

fuel::Blend fuelBlend() {
  portENTER_CRITICAL(&g_mux);
  const fuel::Blend b = g_fuel.blend;
  portEXIT_CRITICAL(&g_mux);
  return b;
}

uint32_t fuelRevision() {
  portENTER_CRITICAL(&g_mux);
  const uint32_t r = g_fuel_revision;
  portEXIT_CRITICAL(&g_mux);
  return r;
}

// Only the console task writes (console command and CAN set-fuel command both
// run there), like the other settings.
bool setFuel(const fuel::Blend& blend) {
  if (!fuel::valid(blend)) return false;
  portENTER_CRITICAL(&g_mux);
  const FuelRecord old = g_fuel;
  portEXIT_CRITICAL(&g_mux);
  if (old.set == 1 && old.blend == blend) return true;  // no change, no NVS write
  FuelRecord next;
  next.set = 1;
  next.blend = blend;
  Preferences prefs;
  if (!prefs.begin(cfg::kNvsNamespace, false)) return false;
  const size_t n = prefs.putBytes(cfg::kNvsKeyFuel, &next, sizeof(next));
  prefs.end();
  if (n != sizeof(next)) return false;
  portENTER_CRITICAL(&g_mux);
  g_fuel = next;
  ++g_fuel_revision;
  portEXIT_CRITICAL(&g_mux);
  return true;
}

}  // namespace settings
