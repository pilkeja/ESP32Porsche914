/**
 * lv_pool.h - Where the board build gets LVGL's memory pool.
 *
 * lv_conf.h names this file in LV_MEM_POOL_INCLUDE and the function in
 * LV_MEM_POOL_ALLOC, so lv_init() asks for its LV_MEM_SIZE pool once, at
 * boot. The board firmware defines it (src/node_b/lvgl_port.cpp) and puts the
 * pool in PSRAM. The PC renderer uses the C library heap and never needs it.
 */
#ifndef P914_LV_POOL_H
#define P914_LV_POOL_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

void* p914LvPoolAlloc(size_t size);

#ifdef __cplusplus
}
#endif

#endif /* P914_LV_POOL_H */
