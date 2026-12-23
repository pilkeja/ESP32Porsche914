#include "lvgl_port.h"

#include <esp_heap_caps.h>
#include <esp_timer.h>

#include <lv_pool.h>

#include "config.h"
#include "dash_hw.h"

// LVGL's memory pool (LV_MEM_POOL_ALLOC in lv_conf.h): asked for once, by
// lv_init() in begin().
extern "C" void* p914LvPoolAlloc(size_t size) {
  return heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

namespace lvgl_port {

namespace {

I2cBus* g_bus = nullptr;
bool g_pressed = false;
uint16_t g_x = 0;
uint16_t g_y = 0;
int64_t g_render_start_us = 0;  // UI task only
DrawStats g_draw_stats;         // guarded by g_draw_mux
portMUX_TYPE g_draw_mux = portMUX_INITIALIZER_UNLOCKED;

uint32_t tickMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

void flush(lv_display_t* disp, const lv_area_t* area, uint8_t* px_map) {
  dash_hw::drawBitmap(area->x1, area->y1, area->x2, area->y2, px_map);
  lv_display_flush_ready(disp);
}

void onRender(lv_event_t* e) {
  const int64_t now_us = esp_timer_get_time();
  if (lv_event_get_code(e) == LV_EVENT_RENDER_START) {
    g_render_start_us = now_us;
    return;
  }
  const uint32_t took_us = static_cast<uint32_t>(now_us - g_render_start_us);
  portENTER_CRITICAL(&g_draw_mux);
  ++g_draw_stats.frames;
  g_draw_stats.total_us += took_us;
  if (took_us > g_draw_stats.max_us) g_draw_stats.max_us = took_us;
  portEXIT_CRITICAL(&g_draw_mux);
}

void readTouch(lv_indev_t*, lv_indev_data_t* data) {
  bool pressed = false;
  uint16_t x = 0;
  uint16_t y = 0;
  // No new report: the finger is where it was (or still lifted).
  if (dash_hw::touchPoll(*g_bus, pressed, x, y)) {
    g_pressed = pressed;
    if (pressed) {
      g_x = x < cfg::kLcdWidth ? x : cfg::kLcdWidth - 1;
      g_y = y < cfg::kLcdHeight ? y : cfg::kLcdHeight - 1;
    }
  }
  data->point.x = g_x;
  data->point.y = g_y;
  data->state = g_pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

}  // namespace

lv_display_t* begin(I2cBus& bus, bool touch) {
  g_bus = &bus;
  lv_init();
  lv_tick_set_cb(tickMs);

  const uint32_t buf_bytes = cfg::kLcdWidth * cfg::kLvglDrawLines * sizeof(uint16_t);
  void* buf = heap_caps_malloc(buf_bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (buf == nullptr) return nullptr;

  lv_display_t* disp = lv_display_create(cfg::kLcdWidth, cfg::kLcdHeight);
  lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
  lv_display_set_buffers(disp, buf, nullptr, buf_bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(disp, flush);
  lv_display_add_event_cb(disp, onRender, LV_EVENT_RENDER_START, nullptr);
  lv_display_add_event_cb(disp, onRender, LV_EVENT_RENDER_READY, nullptr);

  if (touch) {
    lv_indev_t* indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, readTouch);
    lv_indev_set_display(indev, disp);
    lv_indev_set_long_press_time(indev, cfg::kLongPressMs);
  }
  return disp;
}

DrawStats takeDrawStats() {
  portENTER_CRITICAL(&g_draw_mux);
  const DrawStats s = g_draw_stats;
  g_draw_stats = DrawStats{};
  portEXIT_CRITICAL(&g_draw_mux);
  return s;
}

}  // namespace lvgl_port
