/**
 * lv_conf.h - LVGL 9.6.0 settings for the Node B dash.
 *
 * Found by LVGL through -DLV_CONF_INCLUDE_SIMPLE and -I lib/p914_dash_ui/conf
 * (see env:node_b_render in platformio.ini). Anything not set here keeps the
 * LVGL default. P914_DASH_RENDER is set only by the PC screen renderer, which
 * uses the C library heap and the PNG encoder; the board build (env:node_b)
 * uses a fixed memory pool allocated once at boot, in PSRAM (lv_pool.h,
 * docs/node_b_ui.md "Memory and drawing").
 */
#ifndef LV_CONF_H
#define LV_CONF_H

/* 480x480 RGB565 panel. */
#define LV_COLOR_FORMAT_DEFAULT LV_COLOR_FORMAT_RGB565

#ifdef P914_DASH_RENDER
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB
#define LV_USE_LODEPNG 1
#else
#define LV_USE_STDLIB_MALLOC LV_STDLIB_BUILTIN
#define LV_MEM_SIZE (1792U * 1024U) /* the Home dial's three pictures are 450 KiB each */
#define LV_MEM_POOL_INCLUDE "lv_pool.h"
#define LV_MEM_POOL_ALLOC p914LvPoolAlloc
#endif

/* The UI task is the only task that touches LVGL. */
#define LV_USE_OS LV_OS_NONE

/* 30 fps target. */
#define LV_DEF_REFR_PERIOD 20

#define LV_USE_LOG 0
#define LV_USE_ASSERT_NULL 1
#define LV_USE_ASSERT_MALLOC 1

/* Dark screens are styled by lib/p914_dash_ui/src/theme.cpp. */
#define LV_USE_THEME_DEFAULT 1
#define LV_THEME_DEFAULT_DARK 1

/* The dash fonts (lib/p914_dash_ui/src/fonts) are compressed to save flash. */
#define LV_USE_FONT_COMPRESSED 1

/* Built-in fallback font; the dash uses its own (theme.h). */
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_DEFAULT &lv_font_montserrat_14

#define LV_BUILD_EXAMPLES 0
#define LV_BUILD_DEMOS 0

#endif /* LV_CONF_H */
