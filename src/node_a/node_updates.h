// node_updates.h - Node A as the update hub for Node B (dash) and Node E
// (knock): keeps the uploaded firmware file and tells the node to fetch it
// (docs/wifi_service.md "Updating Node B and Node E", build step 5).
//
// The web page uploads the file into a PSRAM buffer. Node A checks that it is
// a firmware for that node, then offers it over CAN (0x601, command 4). The
// node joins the hotspot, downloads it from /fw, and checks the signature,
// node and version itself: Node A is only the messenger. The rules for the
// offer are ota::UpdateHub (native tests).
//
// The buffer lives until the next upload or the end of the garage session
// (the Wi-Fi heap exception in CLAUDE.md). Never Node C.
//
// Threads: the upload functions and image() run in the web server task,
// release() in the garage task after the server has stopped, the rest anywhere.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <ota_image.h>
#include <p914_can.h>

namespace node_updates {

using FrameSink = bool (*)(const p914::CanFrame& frame);
void begin(FrameSink sink);

// --- Upload (web server task) ------------------------------------------------
// `why` is one plain phrase when the result is false.
bool startUpload(uint8_t node, size_t total_bytes, const char** why);
bool writeUpload(const uint8_t* data, size_t len);
// Check the file and start offering it to the node.
bool finishUpload(uint16_t ssid_suffix, uint32_t now_ms, const char** why);
void abortUpload();

// The file for `node` while it may fetch it, nullptr otherwise.
const uint8_t* image(uint8_t node, size_t& len);

// --- Any task ------------------------------------------------------------------
void onFrame(const p914::CanFrame& frame, uint32_t now_ms);  // can_rx
void service(uint32_t now_ms);                               // garage task, every cycle
bool active();          // a node may join the hotspot and fetch its file
bool inProgress();      // active, or waiting to hear that it was kept
void describe(char* out, size_t cap);  // "" when there was no update

// Garage task, once the web server has stopped: ends an offer, frees the file.
void release();

}  // namespace node_updates
