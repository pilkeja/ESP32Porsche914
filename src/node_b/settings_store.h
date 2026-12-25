// settings_store.h - Node B settings kept in NVS (the shift light on/off and
// and screen brightness from the Settings screen, the fitted nodes from the Sensors screen).
#pragma once

#include <p914_dash.h>

namespace settings_store {

// Saved shift light settings, or the defaults (on, full brightness) when
// nothing is saved or NVS is unavailable. A corrupt brightness is clamped.
dash::LightSettings loadLights();

// Save only what changed (flash wear). False if NVS failed.
bool saveLights(const dash::LightSettings& lights);

// Fitted nodes, bit (1 << node). The engine node is always in.
uint8_t loadNodes();
bool saveNodes(uint8_t mask);

}  // namespace settings_store
