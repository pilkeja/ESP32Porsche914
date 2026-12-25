// touch_test.h - scripted taps, holds, swipes and drags on the real dash
// screens (node_b_render --touch). PC only, never flashed.
#pragma once

#include <lvgl.h>

#include <p914_dash.h>
#include <p914_dash_ui.h>

// Drives `ui` (already created on `disp`) with a pretend finger. `tick_ms` is
// the LVGL clock of the caller. `normal` is a healthy car, `alert` one with a
// critical alert showing. Returns the number of failed checks.
int runTouchTests(dash_ui::DashUi& ui, lv_display_t* disp, uint32_t& tick_ms,
                  const dash::DashView& normal, const dash::DashView& alert);
