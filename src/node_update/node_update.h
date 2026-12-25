// node_update.h - Signed firmware updates for Node B (dash) and Node E
// (knock), fetched from Node A's garage Wi-Fi (docs/wifi_service.md "Updating
// Node B and Node E", build step 5). Shared by both nodes.
//
// Node A offers a file over CAN (0x601, command 4). This node joins Node A's
// hotspot only when its own boot check passed and its own evidence says the
// engine is stopped and the car is standing still (`safe`), and gives up the
// moment that changes. It downloads the file into the spare app slot, checks
// node, version and signature itself (src/node_a/ota_update.*), switches the
// radio off and restarts. A new firmware is kept after 60 s of clean running,
// otherwise the bootloader goes back to the old one.
//
// The radio is off at all other times. The hotspot password is typed over USB
// once (`wifi pass set`), kept in NVS and never printed or sent on CAN.
//
// Heap: Wi-Fi and the HTTP client allocate during an update only (CLAUDE.md
// exception for the garage session).
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <ota_image.h>
#include <p914_can.h>

namespace node_update {

struct Config {
  uint8_t node = 0;                                   // p914::kNodeDash or kNodeKnock
  bool board_ok = false;                              // boot check passed
  bool can_ok = false;                                // CAN started
  bool (*send)(const p914::CanFrame& frame) = nullptr;
  bool (*safe)() = nullptr;                           // engine stopped, car standing still
};

// From setup(), after the board check and CAN start. `self` is this
// firmware's image record. A new firmware that failed the board check is
// rolled back here (the node restarts).
void begin(const ota::Record& self, const Config& config);

// FreeRTOS task body: confirms a new firmware, carries out an offer.
constexpr uint32_t kTaskStack = 8192;
constexpr uint32_t kTaskPrio = 1;
void task(void*);

// can_rx task: queues an offer for this node. Never blocks.
void onFrame(const p914::CanFrame& frame);

// USB console lines: `wifi status`, `wifi pass set`, `ota status`,
// `ota allow-downgrade`. True when the line was for this module. After
// `wifi pass set` the next line is the password: expectsSecret() is true and
// the caller must not echo it; consoleLine() wipes it.
bool expectsSecret();
bool consoleLine(char* line, size_t cap);

// A ready-made console task for a node without one of its own.
constexpr uint32_t kConsoleStack = 4096;
void consoleTask(void*);

}  // namespace node_update
