// frame_table.h - Which frames Node A sends, how often, and how each is
// packed from the SignalStore.
//
// The table is constant. FrameScheduler runs in the sensor task right after
// the sensor registry: it packs every due frame, sets its sequence byte and
// hands it to a sink (CAN and the SD logger queue). Signals without a
// sensor pack as not-available with state "not fitted".
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <p914_can.h>

#include "signal_store.h"

namespace frame_table {

// Pack one frame from the store as seen at `now_us`. `seq` is the frame's
// rolling sequence number; frames without a sequence byte ignore it.
using PackFn = void (*)(const SignalStore& store, int64_t now_us, uint8_t seq,
                        p914::CanFrame& out);

struct FrameDef {
  uint16_t id;
  uint32_t period_ms;
  PackFn pack;
  const char* name;
  bool diagnostic;  // still sent while live operation is blocked
};

// Number of frames in the table.
size_t frameCount();
const FrameDef& frame(size_t index);

}  // namespace frame_table

class FrameScheduler {
 public:
  // Called for every packed frame. Return true if accepted.
  using FrameSink = bool (*)(const p914::CanFrame& frame);

  struct Stats {
    uint32_t frames_sent = 0;
    uint32_t frames_dropped = 0;  // sink refused (queue full, bus-off, ...)
  };

  // Schedule the first frames from `now_us`, staggered by one sensor-task
  // tick each so they do not all go out in the same cycle.
  void begin(int64_t now_us);

  // Pack and emit every frame that is due.
  void run(int64_t now_us, const SignalStore& store, FrameSink sink);

  // Board check failed: send only the diagnostic frames (heartbeat, 0x1F0).
  void setDiagnosticsOnly(bool on) { diagnostics_only_ = on; }

  // Send the frame with this ID at the next run() (used when the fuel blend
  // changes). Ignored if the ID is not in the table.
  void requestNow(uint16_t id);

  const Stats& stats() const { return stats_; }

  static constexpr size_t kMaxFrames = 12;

 private:
  int64_t next_due_us_[kMaxFrames] = {};
  uint8_t seq_[kMaxFrames] = {};
  Stats stats_;
  bool diagnostics_only_ = false;
  uint32_t fuel_revision_seen_ = 0;
};
