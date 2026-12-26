// immobilizer_task.h - Node C immobilizer driver (step 3, docs/node_c.md).
//
// One task, every 10 ms: reads the ignition sense, the relay feedback and
// the hidden button (pins in pins.h), runs lib/p914_immob, and drives the
// kill relay from its answer. There is no GPS input on Node C any more. It
// keeps the mode in NVS and reports events on the console and, as SMS alerts, through
// remote_task. Nothing received over CAN is an input.
//
// Other tasks talk to it only through request() (a queue) and snapshot().
#pragma once

#include <stdint.h>

#include <auth.h>
#include <immobilizer.h>

namespace immobilizer_task {

struct Snapshot {
  bool running = false;
  immob::Mode mode = immob::Mode::kDisarmed;
  immob::Fault fault = immob::Fault::kNone;
  uint8_t can_mode = 0xFF;  // 0x310 mode bits (fault overrides), 0xFF not running
  bool key_on = false;
  bool relay_on = false;
  bool feedback_live = false;
  uint32_t key_off_s = 0;  // how long the key has been off, 0 with it on
  bool key_rested = false;  // off for at least 2 minutes, or all through a sleep
  uint32_t releases = 0;    // RELEASE commands since boot, from anywhere
  bool button_code_set = false;
  bool button_locked = false;
  uint32_t button_lock_s = 0;
  uint32_t restarts_blocked = 0;
};

// Load the mode and button code from NVS, set up the pins and start the
// task. After a sleep, a key that is on counts as just turned on. `power_on_reset`: for the "booted after a power loss" alert (choice
// C15).
bool begin(bool power_on_reset);

Snapshot snapshot();

// The ignition input right now, not debounced.
bool keyOnRaw();

// The mode as read from NVS in begin().
bool savedMode(immob::Mode& out);

// Console requests, carried out by the task in order.
enum class RequestKind : uint8_t { kCommand, kSetButtonCode, kClearButtonCode, kStatus };
struct Request {
  RequestKind kind = RequestKind::kStatus;
  immob::Command command = immob::Command::kArm;
  auth::SecretRecord record;  // kSetButtonCode only: salt + hash, never the code
  bool reply = false;         // send the result back to execute()
};
bool request(const Request& r);

// Carry out a command and wait for the result (remote task only). False if
// the immobilizer did not answer in time.
bool execute(immob::Command command, immob::Result& result);

}  // namespace immobilizer_task
