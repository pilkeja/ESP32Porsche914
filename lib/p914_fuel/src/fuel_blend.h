// fuel_blend.h - The fuel blend James logs for tuning: a percentage of fuel 1 and
// the rest fuel 2, each with an octane number. Pure C++17 (native tests in
// test/test_shared_fuel); shared by Node A (saves and logs it) and Node B (the
// dash Fuel screen).
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <p914_can.h>

namespace fuel {

// Defaults the dash starts from when nothing was ever set: fuel 1 is the race
// fuel, fuel 2 the pump fuel (James, 2026-12-20). Node A itself has no default
// blend: until one is set, the log says "not set".
constexpr uint8_t kDefaultFuel1Octane = 110;
constexpr uint8_t kDefaultFuel2Octane = 93;
constexpr uint8_t kDefaultFuel1Pct = 100;

struct Blend {
  uint8_t fuel1_pct = kDefaultFuel1Pct;  // 0-100; fuel 2 is the rest
  uint8_t fuel1_octane = kDefaultFuel1Octane;
  uint8_t fuel2_octane = kDefaultFuel2Octane;
};

constexpr bool operator==(const Blend& a, const Blend& b) {
  return a.fuel1_pct == b.fuel1_pct && a.fuel1_octane == b.fuel1_octane &&
         a.fuel2_octane == b.fuel2_octane;
}
constexpr bool operator!=(const Blend& a, const Blend& b) { return !(a == b); }

// Percentage and both octane numbers inside the allowed range.
constexpr bool valid(const Blend& b) {
  return b.fuel1_pct <= 100 && b.fuel1_octane >= p914::kFuelOctaneMin &&
         b.fuel1_octane <= p914::kFuelOctaneMax && b.fuel2_octane >= p914::kFuelOctaneMin &&
         b.fuel2_octane <= p914::kFuelOctaneMax;
}

constexpr uint8_t fuel2Pct(const Blend& b) { return static_cast<uint8_t>(100u - b.fuel1_pct); }

// Straight-line mix of the two octane numbers, in tenths, rounded to nearest.
// Only an estimate: real blends are not exactly linear. 0xFFFF if not valid.
constexpr uint16_t estimateOctaneX10(const Blend& b) {
  return !valid(b) ? p914::kNaU16
                   : static_cast<uint16_t>(
                         (static_cast<uint32_t>(b.fuel1_pct) * b.fuel1_octane * 10u +
                          static_cast<uint32_t>(fuel2Pct(b)) * b.fuel2_octane * 10u + 50u) /
                         100u);
}

// Short text, e.g. "75% 93 + 25% 110" (a 0 or 100 % blend gives "100% 110").
// Returns the length; always NUL-terminated when cap > 0.
size_t formatBlend(const Blend& b, char* out, size_t cap);

// Frame 0x107 for a blend; `set` false packs "never set" (not-available values).
p914::Fuel toFrame(const Blend& b, bool set, uint8_t seq);

}  // namespace fuel
