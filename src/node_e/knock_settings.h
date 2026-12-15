// knock_settings.h - Node E settings: which knock sensors are fitted and the
// knock monitor's tuning, defaults from config.h, saved in NVS.
//
// The console task changes them; the knock task picks up each change. Values
// are checked with knock::validSettings() before they are saved.
#pragma once

#include <knock_logic.h>

namespace knock_settings {

// Load from NVS (key cfg::kNvsKeyKnock), or the defaults. Call once from setup().
void begin();
bool loadedFromNvs();

knock::Settings defaults();
knock::Settings current();

// Increments every time the settings change (the knock task compares it).
uint32_t generation();

// Check, save to NVS and make current. False (and `why`) if out of range or
// NVS could not be written; the current settings then stay as they were.
bool apply(const knock::Settings& s, const char** why);

}  // namespace knock_settings
