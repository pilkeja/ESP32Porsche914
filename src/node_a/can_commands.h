// can_commands.h - Commands other nodes send to Node A over CAN, and Node A's
// replies on 0x681 (docs/can_map.md "Commands and replies").
//
// Two: the dash's "set installed" (0x602, command 1), which switches sensor
// channels installed or not from the dash Sensors screen, and "set fuel"
// (command 2), which sets the fuel blend written into the logs. The rules (only
// the dash, valid values, never while the engine turns) are
// p914::checkSetInstalled and p914::checkSetFuel in lib/p914_can.
//
// Threads: onFrame() runs in the can_rx task and only queues (never waits);
// service() runs in the console task, the only writer of the NVS settings,
// so a CAN change and a console change can never collide. Nothing here can
// touch ignition or fuel.
#pragma once

#include <stdint.h>

#include <p914_can.h>

namespace can_commands {

// Sends one frame (to the bus and the SD log). Returns false if not queued.
using FrameSink = bool (*)(const p914::CanFrame& frame);
// True while the engine turns (set-installed is refused then).
using EngineTurning = bool (*)();

// Create the command queue. Call once in setup(), before the can_rx task.
void begin(FrameSink sink, EngineTurning engine_turning);

// can_rx task: queue a command addressed to Node A; ignore everything else.
void onFrame(const p914::CanFrame& frame);

// Console task, once per cycle: carry out at most one queued command.
void service(int64_t now_us);

// Bench test (self-test loopback only): send a set-installed command as if
// from the dash, so the whole path can be tried in Wokwi without Node B.
// Returns false in live mode (Node B owns 0x602) or if it was not sent.
bool sendBenchSetInstalled(uint16_t change_mask, uint16_t installed_bits);

// Same for the dash's "set fuel" command (0x602, command 2).
bool sendBenchSetFuel(uint8_t fuel1_pct, uint8_t fuel1_octane, uint8_t fuel2_octane);

// Same for the dash's "garage Wi-Fi" command (0x602, command 3).
bool sendBenchGarageWifi(p914::WifiAction action);

struct Stats {
  uint32_t received;  // commands addressed to Node A
  uint32_t dropped;   // lost because the queue was full
  uint32_t accepted;  // carried out (result ok)
  uint32_t refused;   // answered with any other result
};
Stats stats();

}  // namespace can_commands
