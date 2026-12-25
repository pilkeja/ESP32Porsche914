// dash_store.h - Node B receive-side signal store.
//
// Holds the latest decoded value of every signal the dash shows, with its
// state, and works out staleness and node loss from receive times. Values are
// kept in the wire's metric units (rpm, %, kPa, psi, AFR, deg C, V); the UI
// converts for display (units.h).
//
// Pure C++17 (no Arduino or ESP-IDF headers): it builds and is unit tested on
// the native platform. Not thread-safe: on the board the CAN task owns it
// behind a spinlock and the other tasks work on a copy.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <p914_can.h>

namespace dash {

// Every signal the dash reads, in can_map.md frame order.
enum class Sig : uint8_t {
  kRpm,        // 0x100, rpm
  kTps,        // 0x100, % open
  kMap,        // 0x100, kPa
  kOil,        // 0x102, psi
  kFuelPress,  // 0x102, psi
  kAfr,        // 0x102, air-fuel ratio
  kCht1,       // 0x103, deg C
  kCht2,       // 0x103, deg C
  kEgt1,       // 0x103, deg C
  kBatt,       // 0x104, volts
  kFuelLevel,  // 0x104, % full
  kOilTemp,    // 0x104, deg C
  kTransTemp,  // 0x105, deg C, transmission
  kEgt2,       // 0x105, deg C, exhaust gas cylinders 3-4
  kKnock1,     // 0x110, Node E: bank 1 (cyl 1-2) knock ratio, x background
  kKnock2,     // 0x110, Node E: bank 2 (cyl 3-4) knock ratio, x background
  kCount
};

constexpr size_t kSigCount = static_cast<size_t>(Sig::kCount);

// Short display name, e.g. "OIL PRESSURE".
const char* sigName(Sig s);
// Node that sends the signal (Node A, or Node E for the knock banks).
uint8_t sigNode(Sig s);
// True for signals whose sender reports "not ready" (stale) as a normal
// condition, not a sensor problem: the knock banks are stale whenever the
// engine is stopped or outside Node E's rpm range.
bool sigStaleIsNormal(Sig s);

// Knock bank, 0 = cylinders 1-2, 1 = cylinders 3-4.
constexpr size_t kKnockBanks = 2;
constexpr Sig knockSig(size_t bank) { return bank == 0 ? Sig::kKnock1 : Sig::kKnock2; }

struct Reading {
  // Valid when state is OK or fault; NaN otherwise. A knock bank can read OK
  // with NaN: it is listening but had no spark in the last 50 ms.
  float value = 0.0f;
  p914::SignalState state = p914::SignalState::kNotFitted;
};

struct StoreConfig {
  // Bit (1 << node) for every node the car has fitted. A fitted node that
  // goes silent raises "node lost"; one that is not fitted is ignored.
  // Default: engine node only. The dash firmware adds every node it hears.
  uint8_t fitted_nodes = 1u << p914::kNodeEngine;
  uint32_t node_timeout_ms = 3000;  // no heartbeat for this long = node lost
  uint8_t stale_periods = 3;        // missed frame periods before a value is stale
};

class DashStore {
 public:
  explicit DashStore(const StoreConfig& cfg = StoreConfig{});

  // Start of the node-lost grace period (a fitted node never heard from is
  // lost once node_timeout_ms has passed since begin()).
  void begin(int64_t now_us);

  // Decode a received frame. Returns true if the frame was one the dash uses.
  bool onFrame(const p914::CanFrame& frame, int64_t now_us);

  // Effective reading: stale when no frame arrived for stale_periods periods
  // or the sender node is lost; not fitted until the sender reports it.
  Reading read(Sig s, int64_t now_us) const;

  // True once the sender reported the signal as fitted (any state but
  // not fitted) in its latest frame. Not-fitted sensors are hidden and never
  // raise warnings.
  bool fitted(Sig s) const;

  bool nodeFitted(uint8_t node) const;
  bool nodeOnline(uint8_t node, int64_t now_us) const;
  // Fitted and silent for node_timeout_ms (or never heard since begin()).
  bool nodeLost(uint8_t node, int64_t now_us) const;
  // Heard at least once, with a different protocol version.
  bool protocolMismatch(uint8_t node) const;
  // Latest heartbeat (valid only if the node was heard).
  const p914::Heartbeat& heartbeat(uint8_t node) const;
  bool heartbeatSeen(uint8_t node) const;

  // Engine running: RPM OK and above 0, and 0x101 does not say stopped.
  bool engineRunning(int64_t now_us) const;

  // The signal is fresh and its sender itself says stale (not ready), as
  // opposed to frames that stopped arriving.
  bool senderNotReady(Sig s, int64_t now_us) const;

  // Knock (0x110, Node E). Level from the latest frame; kUnknown when the
  // frame is not fresh or Node E is lost.
  p914::KnockLevel knockLevel(int64_t now_us) const;
  // Knock threshold as a ratio (2.0 = twice the background), NaN when unknown.
  float knockThreshold(int64_t now_us) const;
  // Knock events counted on a bank since this store started, from the
  // wrapping 0x110 counters. A gap in the frames (Node E restarting) starts
  // counting again from the new counter value instead of guessing.
  uint32_t knockEvents(size_t bank) const;
  // Time of the newest knock event on a bank (frame that raised the
  // counter), or -1 if none yet.
  int64_t knockLastEventUs(size_t bank) const;

  // Volts and amps of the telemetry 12 V feed (0x108, the optional INA226 on
  // Node A). Kept out of Sig on purpose: every Sig raises SENSOR FAULT alerts
  // and joins the fault log and the startup check, and this one only shows on
  // Diagnostics. Same rules as read(): NaN unless OK or fault.
  Reading supplyVolts(int64_t now_us) const;
  Reading supplyAmps(int64_t now_us) const;

  // Latest 0x301 from Node F, and whether it is fresh.
  const p914::GpsStatus& gpsStatus() const { return gps_; }
  bool gpsStatusFresh(int64_t now_us) const;
  // Latest 0x310 from Node C, and whether it is fresh.
  const p914::SecurityFrame& securityFrame() const { return security_; }
  bool securityFresh(int64_t now_us) const;

  const StoreConfig& config() const { return cfg_; }
  void setFittedNodes(uint8_t mask) { cfg_.fitted_nodes = mask; }

 private:
  struct Slot {
    float value = 0.0f;
    p914::SignalState state = p914::SignalState::kNotFitted;
    int64_t rx_us = 0;
    bool seen = false;
  };
  struct NodeSlot {
    p914::Heartbeat hb;
    int64_t rx_us = 0;
    bool seen = false;
  };

  Reading supplyReading(float value, bool available, p914::SignalState state,
                        int64_t now_us) const;
  void put(Sig s, float value, bool available, p914::SignalState state, int64_t now_us);
  bool fresh(int64_t rx_us, uint32_t period_ms, int64_t now_us) const;

  StoreConfig cfg_;
  int64_t begin_us_ = 0;
  Slot sig_[kSigCount];
  NodeSlot node_[p914::kNodeMax + 1];
  p914::RpmDetail rpm_detail_;
  int64_t rpm_detail_rx_us_ = 0;
  bool rpm_detail_seen_ = false;
  p914::GpsStatus gps_;
  int64_t gps_rx_us_ = 0;
  bool gps_seen_ = false;
  p914::SecurityFrame security_;
  int64_t security_rx_us_ = 0;
  bool security_seen_ = false;
  p914::Supply supply_;
  int64_t supply_rx_us_ = 0;
  bool supply_seen_ = false;
  p914::Knock knock_;
  int64_t knock_rx_us_ = 0;
  bool knock_seen_ = false;
  uint32_t knock_events_[kKnockBanks] = {0, 0};
  int64_t knock_last_event_us_[kKnockBanks] = {-1, -1};
};

}  // namespace dash
