// immobilizer_task.h - Node C immobilizer driver (step 3, docs/node_c.md).
//
// One task, every 10 ms: reads the ignition sense (GPIO 33), the relay
// feedback (GPIO 34), the hidden button (GPIO 18) and the GPS speed, runs
// lib/p914_immob, and drives the kill relay (GPIO 23) from its answer. It
// keeps the mode in NVS and reports events on the console (they become SMS
// alerts in step 4). Nothing received over CAN is an input.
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
  uint8_t can_mode = 0xFF;  // 0x301 mode bits (fault overrides), 0xFF not running
  bool key_on = false;
  bool relay_on = false;
  bool feedback_live = false;
  bool gps_trusted = false;
  bool stationary = false;  // trusted, under 3 km/h for 10 s
  bool button_code_set = false;
  bool button_locked = false;
  uint32_t button_lock_s = 0;
  uint32_t restarts_blocked = 0;
};

// Load the mode and button code from NVS, set up the pins and start the
// task. `use_gps`: the GPS receiver is running. `power_on_reset`: for the
// "booted after a power loss" alert (choice C15).
bool begin(bool use_gps, bool power_on_reset);

Snapshot snapshot();

// Console requests, carried out by the task in order.
enum class RequestKind : uint8_t { kCommand, kSetButtonCode, kClearButtonCode, kStatus };
struct Request {
  RequestKind kind = RequestKind::kStatus;
  immob::Command command = immob::Command::kArm;
  auth::SecretRecord record;  // kSetButtonCode only: salt + hash, never the code
};
bool request(const Request& r);

}  // namespace immobilizer_task
