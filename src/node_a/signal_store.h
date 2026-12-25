// signal_store.h - Latest value of every signal on Node A.
//
// Sensors write signals here; the frame table reads them to pack frames. One
// slot per SignalId. (The SD logger records the frames, not this store.)
//
// Not thread-safe by design: the sensor registry, the store and the frame
// scheduler all run in the one sensor task.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <p914_can.h>

// Every signal in docs/can_map.md that Node A sends, plus node health.
enum class SignalId : uint8_t {
  // 0x100 engine fast
  kRpm,         // rpm, filtered
  kTps,         // % open
  kMap,         // kPa
  // 0x101 RPM detail
  kRpmRaw,      // rpm, unfiltered
  kRpmPeriodUs, // microseconds between ignition pulses
  kRpmBits,     // p914::rpm_bits flags
  kRpmGlitches, // glitches in the current window
  // 0x102 fluids
  kOilPressure,   // psi
  kFuelPressure,  // psi
  kAfr,           // air-fuel ratio
  // 0x103 temperatures
  kCht1,  // deg C
  kCht2,  // deg C
  kEgt1,  // deg C
  // 0x104 slow
  kBatteryMv,  // millivolts
  kFuelLevel,  // % full
  kOilTemp,    // deg C
  // 0x105 more temperatures
  kEgt2,       // deg C, exhaust gas cylinders 3&4
  kTransTemp,  // deg C, transmission
  // 0x106 air (BME280)
  kBaroHpa,       // station pressure, hPa
  kAirTempC,      // deg C
  kHumidityPct,   // % relative humidity
  // 0x108 telemetry 12 V feed (INA226)
  kFeedMv,  // millivolts
  kFeedMa,  // milliamps, positive towards the nodes
  // Internal (not on CAN): ratiometric correction for the analog senders
  kSensorSupplyMv,  // millivolts
  // Thermocouple diagnostics (0x1F0 thermocouple records), per channel
  kCht1ColdJunction,  // deg C, the MAX31855's own temperature
  kCht2ColdJunction,
  kEgt1ColdJunction,
  kEgt2ColdJunction,
  kCht1ChipFaults,  // p914::thermo_fault bits
  kCht2ChipFaults,
  kEgt1ChipFaults,
  kEgt2ChipFaults,
  kCht1BadReads,  // bad reads since boot, debounced ones included
  kCht2BadReads,
  kEgt1BadReads,
  kEgt2BadReads,
  // Node health (heartbeat and 0x1F0 index 0xFF)
  kUptimeS,       // seconds since boot
  kNodeState,     // p914::NodeState
  kNodeFaults,    // OR of all sensor fault bits
  kResetReason,   // esp_reset_reason_t
  kBootCount,     // boots since NVS was erased
  kFreeHeapKib,   // free internal RAM
  kFreePsramKib,  // free PSRAM
  kLoggerState,   // p914::LoggerState of the SD card logger
  kGarageWifi,    // p914::wifiByte() of the garage Wi-Fi
  // Board check (0x1F0 index 0xFE)
  kBoardVerdict,   // p914::BoardVerdict
  kBoardFailMask,  // p914::board_check bits that failed
  kBoardWarnMask,  // p914::board_check bits that warned
  kResetStreak,    // abnormal resets in a row
  kBringUpVersion, // bring-up firmware version that passed, 0 = never
  kCount
};

constexpr size_t kSignalCount = static_cast<size_t>(SignalId::kCount);

struct SignalReading {
  float value = 0.0f;
  p914::SignalState state = p914::SignalState::kNotFitted;
  int64_t t_us = 0;  // esp_timer time of the last write; 0 if never written
};

class SignalStore {
 public:
  // Record a new value. `state` is what the sensor reports (normally kOk;
  // kFault keeps the value for diagnostics; kStale means fitted but not
  // ready yet).
  void set(SignalId id, float value, p914::SignalState state, int64_t now_us);

  // Latest reading as seen at `now_us`: kNotFitted if never written, kStale
  // if older than the signal's max age, otherwise the state that was set.
  SignalReading get(SignalId id, int64_t now_us) const;

  // Age limit for a signal, in microseconds.
  static int64_t maxAgeUs(SignalId id);
  static const char* name(SignalId id);

 private:
  struct Slot {
    float value = 0.0f;
    p914::SignalState state = p914::SignalState::kNotFitted;
    int64_t t_us = 0;
    bool written = false;
  };
  Slot slots_[kSignalCount];
};
