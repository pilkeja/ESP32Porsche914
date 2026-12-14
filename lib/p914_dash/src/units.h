// units.h - Display unit conversion for Node B.
//
// Values arrive in metric (deg C, km/h, kPa, psi); the dash shows Fahrenheit,
// MPH and psi by default, metric when selected in settings.
// Pure C++17, header only.
#pragma once

namespace dash {
namespace units {

constexpr float cToF(float c) { return c * 9.0f / 5.0f + 32.0f; }
constexpr float cDeltaToF(float dc) { return dc * 9.0f / 5.0f; }  // a difference, no offset
constexpr float kphToMph(float kph) { return kph / 1.609344f; }
constexpr float kpaToPsi(float kpa) { return kpa * 0.1450377f; }
constexpr float psiToKpa(float psi) { return psi / 0.1450377f; }

}  // namespace units
}  // namespace dash
