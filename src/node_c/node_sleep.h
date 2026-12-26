// node_sleep.h - Node C's deep sleep and switch-off (docs/node_c.md "Power
// while parked"): how it woke, a clock that goes on through a sleep, data kept
// in RTC memory, and a short log of what happened while nobody was watching.
//
// When to sleep is decided by lib/p914_standby in the remote task; this file
// only carries it out.
#pragma once

#include <stdint.h>
#include <string.h>

#include <type_traits>

#include <esp_attr.h>
#include <esp_rom_crc.h>

namespace node_sleep {

struct Wake {
  bool from_sleep = false;
  bool by_timer = false;
  bool by_key = false;
  bool by_power = false;    // car power came back
  uint32_t slept_s = 0;
  uint32_t latency_ms = 0;  // timer wakes: from the planned time to begin()
};

// First thing in setup(), after the relay pin: reads the wake reason and gives
// the wake pins back to the normal GPIO functions.
void begin();
const Wake& wake();

// Milliseconds, going on through a sleep. Wraps like any uint32_t clock.
uint32_t nowMs();

// Sleep for `sleep_s`, or until the key goes on or car power returns. Returns
// only if the sleep could not start (the key just went on, for example).
void sleep(uint32_t sleep_s);

// The planned switch-off is noted, so the next start is not reported as a loss
// of power. takePlannedOff() reads and clears the note.
void notePlannedOff(bool planned);
bool takePlannedOff();

// --- data kept in RTC memory ---------------------------------------------

// Declare as RTC_DATA_ATTR (kept through a sleep only) or RTC_NOINIT_ATTR
// (also through a restart without a loss of power).
template <class T>
struct Slot {
  uint32_t crc;
  uint8_t bytes[sizeof(T)];
};

template <class T>
void keep(Slot<T>& slot, const T& value) {
  static_assert(std::is_trivially_copyable<T>::value, "kept as plain bytes");
  memcpy(slot.bytes, &value, sizeof(T));
  slot.crc = esp_rom_crc32_le(UINT32_MAX, slot.bytes, sizeof(T));
}

template <class T>
bool recall(const Slot<T>& slot, T& value) {
  static_assert(std::is_trivially_copyable<T>::value, "kept as plain bytes");
  if (esp_rom_crc32_le(UINT32_MAX, slot.bytes, sizeof(T)) != slot.crc) return false;
  memcpy(static_cast<void*>(&value), slot.bytes, sizeof(T));
  return true;
}

// --- log -----------------------------------------------------------------

enum class Event : uint8_t {
  kStart,         // value: reset reason
  kWokeByTimer,   // value: latency in ms
  kWokeByKey,
  kWokeByPower,
  kSleep,         // value: planned seconds
  kOff,
  kCancelled,     // a sleep or switch-off did not go ahead
  kPowerLost,
  kPowerBack,
  kPositionSent,
  kTrackingOn,
  kTrackingOff,
  kStopped,
  kMoving,
  kCount,
};
void log(Event e, uint32_t value = 0);  // remote task and setup() only
void printLog();

}  // namespace node_sleep
