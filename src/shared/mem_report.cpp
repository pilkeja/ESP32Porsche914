#include "mem_report.h"

#include <stddef.h>
#include <stdint.h>

#include <Arduino.h>
#include <esp_heap_caps.h>

namespace mem_report {

// "lowest" is the allocator's low-water mark since boot. The largest free
// block has no such mark, so the smallest one seen at these prints is kept: on
// a long run it shows whether memory is being fragmented (on Node A by log
// rotation, the SD library's allocations, see CLAUDE.md).
void print() {
  static size_t smallest_block = SIZE_MAX;
  const size_t block = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
  if (block < smallest_block) smallest_block = block;
  const auto kib = [](size_t bytes) { return static_cast<unsigned long>(bytes / 1024u); };
  Serial.printf("[MEM] internal free=%luKiB lowest=%luKiB largest_block=%luKiB "
                "smallest_largest_block=%luKiB | psram free=%luKiB lowest=%luKiB\r\n",
                kib(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                kib(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)), kib(block),
                kib(smallest_block), kib(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
                kib(heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM)));
}

}  // namespace mem_report
