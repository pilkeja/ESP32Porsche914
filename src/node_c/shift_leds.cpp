#include "shift_leds.h"

#include <Arduino.h>

#include "config.h"
#include "pins.h"

namespace shift_leds {
namespace {

// One RMT symbol per data bit, plus one closing symbol for the latch gap.
constexpr size_t kSymbols = dash::kLedBytes * 8 + 1;
rmt_data_t g_symbols[kSymbols];
bool g_ready = false;

void bitSymbol(rmt_data_t& s, bool one) {
  s.level0 = 1;
  s.duration0 = one ? cfg::kLedT1hTicks : cfg::kLedT0hTicks;
  s.level1 = 0;
  s.duration1 = one ? cfg::kLedT1lTicks : cfg::kLedT0lTicks;
}

}  // namespace

bool begin() {
  g_ready = rmtInit(pins::kShiftLedData, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_2, cfg::kLedRmtTickHz);
  return g_ready;
}

bool show(const dash::LedFrame& frame) {
  if (!g_ready) return false;
  uint8_t bytes[dash::kLedBytes];
  if (dash::packGrb(frame, bytes, sizeof(bytes)) != dash::kLedBytes) return false;

  size_t n = 0;
  for (uint8_t byte : bytes) {
    for (int bit = 7; bit >= 0; --bit) bitSymbol(g_symbols[n++], ((byte >> bit) & 1u) != 0);
  }
  // Line low for longer than the 50 us latch time. A symbol's two halves are
  // each limited to 15 bits of ticks, so it is one symbol with both halves low.
  g_symbols[n].level0 = 0;
  g_symbols[n].duration0 = cfg::kLedLatchTicks;
  g_symbols[n].level1 = 0;
  g_symbols[n].duration1 = 0;
  ++n;
  return rmtWrite(pins::kShiftLedData, g_symbols, n, cfg::kLedWriteTimeoutMs);
}

}  // namespace shift_leds
