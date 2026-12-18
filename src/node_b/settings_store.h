// settings_store.h - Node B settings kept in NVS (the shift light switch and
// brightness from the Settings screen).
#pragma once

#include <p914_dash.h>

namespace settings_store {

// Saved shift light settings, or the defaults (on, full brightness) when
// nothing is saved or NVS is unavailable. A corrupt brightness is clamped.
dash::LightSettings loadLights();

// Save only what changed (flash wear). False if NVS failed.
bool saveLights(const dash::LightSettings& lights);

}  // namespace settings_store
