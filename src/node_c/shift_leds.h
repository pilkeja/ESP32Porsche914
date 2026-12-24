// shift_leds.h - Node C: the 28-LED WS2812B shift light strip on GPIO 9.
//
// Output only: the colours come from dash::ShiftRemote in lib/p914_dash. The
// data line goes through the 74AHCT125 level shifter (3.3 V -> 5 V), see
// docs/node_c.md "Shift light". One RMT TX channel, blocking write.
#pragma once

#include <p914_dash.h>

namespace shift_leds {

// Claim the RMT channel on pins::kLedData. False if it did not start.
bool begin();

// Send one frame (about 0.5 ms). False if the write failed or timed out.
bool show(const dash::LedFrame& frame);

}  // namespace shift_leds
