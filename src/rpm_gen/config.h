// config.h - Tunables of the bench RPM generator (env:rpm_gen).
#pragma once

#include <stdint.h>

#include <rpmgen_math.h>

namespace cfg {

// Pulses per revolution. Must match kRpmPulsesPerRev in src/node_a/config.h.
constexpr uint32_t kDefaultPulsesPerRev = 2;

// Pulse timer tick: 1 MHz, so the half periods are in microseconds.
constexpr uint32_t kPulseTimerHz = 1000000;

// Main loop period, and how often the sweep updates the frequency.
constexpr uint32_t kLoopPeriodMs = 20;
constexpr uint32_t kSweepStepMs = 20;
// Status line while running: at most once a second.
constexpr uint32_t kStatusPeriodMs = 1000;

// Canned sweep: idle up to just over the 7600 over-rev warning, hold, back down.
constexpr rpmgen::SweepProfile kSweep = {800, 7700, 10000, 1500, 10000};

constexpr size_t kLineMax = 32;

}  // namespace cfg
