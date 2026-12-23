// rpmgen_math.h - Pure math for the bench RPM generator (src/rpm_gen):
// rpm to pulse frequency, the canned sweep profile and the typed commands.
//
// No Arduino or ESP-IDF headers, so it builds and is unit tested on the
// native platform.
#pragma once

#include <stdint.h>

namespace rpmgen {

// Highest rpm the generator accepts. Above Node A's glitch cut-off (20000 rpm
// at 2 pulses/rev) the edges are rejected as glitches, which is how the glitch
// counter is tested.
constexpr uint32_t kMaxRpm = 30000;

// Pulse frequency in Hz (rounded to the nearest whole Hz) for `rpm` at
// `pulses_per_rev` pulses per revolution. 0 rpm gives 0 Hz (no pulses).
uint32_t rpmToHz(uint32_t rpm, uint32_t pulses_per_rev);

// Half of one pulse period in microseconds (rounded): the time between two
// flips of the output pin. 0 when there are no pulses.
uint32_t halfPeriodUs(uint32_t rpm, uint32_t pulses_per_rev);

// The canned sweep: ramp up, hold at the top, ramp down, then stop.
struct SweepProfile {
  uint32_t start_rpm;
  uint32_t peak_rpm;
  uint32_t up_ms;
  uint32_t hold_ms;
  uint32_t down_ms;
};

// Total length of the sweep in ms.
uint32_t sweepDurationMs(const SweepProfile& p);

// rpm at `t_ms` after the sweep started. Returns false once the sweep is over
// (rpm is then 0).
bool sweepRpm(const SweepProfile& p, uint32_t t_ms, uint32_t& rpm);

// Typed commands (one line, no trailing newline needed).
enum class CommandKind : uint8_t {
  kNone,    // empty line
  kRpm,     // "rpm 6000"
  kSweep,   // "sweep"
  kStop,    // "stop"
  kPulses,  // "pulses 2"
  kHelp,    // "help" or "?"
  kStatus,  // "status"
  kBad,     // not understood or value out of range
};

struct Command {
  CommandKind kind = CommandKind::kNone;
  uint32_t value = 0;
};

Command parseCommand(const char* line);

}  // namespace rpmgen
