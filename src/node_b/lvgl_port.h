// lvgl_port.h - Node B: LVGL 9 on the Waveshare 2.8C's round panel and its
// GT911 touch.
//
// LVGL draws into a partial buffer in internal RAM; the flush copies each
// finished block into the RGB panel's PSRAM frame buffer (dash_hw). LVGL's
// own memory pool is allocated once, in PSRAM, by lv_init() (lv_pool.h).
// Everything is allocated in begin(), from setup(); nothing is allocated
// afterwards. Only the UI task may call LVGL after begin().
#pragma once

#include <lvgl.h>

#include "../node_a/i2c_bus.h"

namespace lvgl_port {

// Start LVGL on the running display (dash_hw::displayBegin first) and, if
// `touch` is true, the touch input with the spec's 2 s long-press. Returns
// nullptr if the draw buffer could not be allocated.
lv_display_t* begin(I2cBus& bus, bool touch);

// Screen drawing since the last call: frames drawn, and the time each took from
// the first draw call to the last copied block. Safe from any task.
struct DrawStats {
  uint32_t frames = 0;
  uint32_t total_us = 0;
  uint32_t max_us = 0;
};
DrawStats takeDrawStats();

}  // namespace lvgl_port
