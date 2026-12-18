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
  prefs.end();
  return ok;
}

}  // namespace settings_store
