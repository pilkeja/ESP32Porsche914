// pins.h - GPIO of the bench RPM generator (env:rpm_gen). The spare board
// has one job: put a pulse train on one pin. Reserved-pin list: src/node_a/pins.h.
#pragma once

#include <stdint.h>

#include "../node_a/pins.h"

namespace rpm_gen_pins {

// Pulse output. Jumper it to Node A's RPM input (GPIO 21) and join the two
// boards' GND. Node E's spark input can take the same wire.
constexpr uint8_t kPulseOut = 4;

static_assert(!pins::isReserved(kPulseOut), "Pulse output uses a reserved GPIO");
static_assert(kPulseOut != 38 && kPulseOut != 48, "Pulse output on the on-board RGB LED pin");

}  // namespace rpm_gen_pins
