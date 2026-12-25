// p914_dash.h - Node B (dash) pure logic: receive-side store, alert rules,
// shift light, security indicator, knock bars and peaks, the Sensors
// screen's "set installed", the Fuel screen's "set fuel" and the Wi-Fi screen's
// switch commands, and unit conversion. No Arduino or IDF headers; unit tested
// on native.
// See docs/node_b_ui.md.
#pragma once

#include "alerts.h"
#include "dash_store.h"
#include "dash_view.h"
#include "fuel_setter.h"
#include "installed_setter.h"
#include "knock_view.h"
#include "needle_glide.h"
#include "peaks.h"
#include "periodic.h"
#include "security.h"
#include "shift_light.h"
#include "shift_remote.h"
#include "units.h"
#include "wifi_link.h"
