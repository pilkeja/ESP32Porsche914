// config.h - Tunables of the bench RPM generator (env:rpm_gen).
#pragma once

#include <stdint.h>

#include <rpmgen_math.h>

namespace cfg {

// Pulses per revolution. Must match kRpmPulsesPerRev in src/node_a/config.h.
constexpr uint32_t kDefaultPulsesPerRev = 2;

// LEDC output: 8-bit duty, 50 % = a square pulse train.
constexpr uint8_t kPwmResolutionBits = 8;
constexpr uint32_t kPwmDutyHalf = 1u << (kPwmResolutionBits - 1);
// First LEDC frequency, only used to claim the pin before any rpm is set.
constexpr uint32_t kPwmInitHz = 1000;

// Main loop period, and how often the sweep updates the frequency.
constexpr uint32_t kLoopPeriodMs = 20;
constexpr uint32_t kSweepStepMs = 50;
// Status line while running: at most once a second.
constexpr uint32_t kStatusPeriodMs = 1000;

// Canned sweep: idle up to just over the 7600 over-rev warning, hold, back down.
constexpr rpmgen::SweepProfile kSweep = {800, 7700, 10000, 1500, 10000};

constexpr size_t kLineMax = 32;

}  // namespace cfg
