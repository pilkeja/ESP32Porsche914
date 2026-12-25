#include "settings_store.h"

#include <Preferences.h>

#include "config.h"

namespace settings_store {

dash::LightSettings loadLights() {
  dash::LightSettings lights;
  Preferences prefs;
  if (!prefs.begin(cfg::kNvsNamespace, true)) return lights;  // read-only
  lights.enabled = prefs.getBool(cfg::kNvsKeyLedOn, lights.enabled);
  lights.brightness_pct = dash::clampBrightnessPct(
      prefs.getUChar(cfg::kNvsKeyLedPct, lights.brightness_pct));
  lights.screen_pct = dash::clampScreenPct(
      prefs.getUChar(cfg::kNvsKeyScreenPct, lights.screen_pct));
  lights.startup_check_s = dash::clampStartupCheckS(
      prefs.getUChar(cfg::kNvsKeyStartupS, lights.startup_check_s));
  prefs.end();
  return lights;
}

bool saveLights(const dash::LightSettings& lights) {
  Preferences prefs;
  if (!prefs.begin(cfg::kNvsNamespace, false)) return false;
  bool ok = true;
  if (prefs.getBool(cfg::kNvsKeyLedOn, !lights.enabled) != lights.enabled) {
    ok = prefs.putBool(cfg::kNvsKeyLedOn, lights.enabled) == sizeof(uint8_t) && ok;
  }
  if (prefs.getUChar(cfg::kNvsKeyLedPct, 0) != lights.brightness_pct) {
    ok = prefs.putUChar(cfg::kNvsKeyLedPct, lights.brightness_pct) == sizeof(uint8_t) && ok;
  }
  if (prefs.getUChar(cfg::kNvsKeyScreenPct, 0) != lights.screen_pct) {
    ok = prefs.putUChar(cfg::kNvsKeyScreenPct, lights.screen_pct) == sizeof(uint8_t) && ok;
  }
  if (prefs.getUChar(cfg::kNvsKeyStartupS, 0) != lights.startup_check_s) {
    ok = prefs.putUChar(cfg::kNvsKeyStartupS, lights.startup_check_s) == sizeof(uint8_t) && ok;
  }
  prefs.end();
  return ok;
}

uint8_t loadNodes() {
  constexpr uint8_t kAlways = 1u << p914::kNodeEngine;
  Preferences prefs;
  if (!prefs.begin(cfg::kNvsNamespace, true)) return kAlways;  // read-only
  const uint8_t mask = prefs.getUChar(cfg::kNvsKeyNodes, kAlways);
  prefs.end();
  return static_cast<uint8_t>(mask | kAlways);
}

bool saveNodes(uint8_t mask) {
  Preferences prefs;
  if (!prefs.begin(cfg::kNvsNamespace, false)) return false;
  bool ok = true;
  if (prefs.getUChar(cfg::kNvsKeyNodes, 0) != mask) {
    ok = prefs.putUChar(cfg::kNvsKeyNodes, mask) == sizeof(uint8_t);
  }
  prefs.end();
  return ok;
}

}  // namespace settings_store
