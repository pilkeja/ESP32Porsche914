// ota_update.h - Signed firmware updates for Node A over garage Wi-Fi, and
// the automatic rollback of a bad update (docs/wifi_service.md, build
// step 2).
//
// Install: the web page streams the uploaded file into the spare app slot
// (Arduino-ESP32 Update library). While it arrives, lib/p914_ota finds the
// file's image record (node, chip, build number). At the end the record is
// checked, then the Update library checks the ECDSA P-256 signature against
// the public key built into this firmware. Only then is the spare slot made
// bootable; anything else aborts and the running firmware stays in charge.
// The node restarts into the new firmware only when James clicks Restart
// and the garage session rules still hold.
//
// Rollback: Arduino-ESP32 4.0.0 builds with ESP-IDF app rollback. A new
// firmware boots "pending verify"; main.cpp defers the confirmation
// (verifyRollbackLater). A failed boot check rolls back at once. Otherwise
// it is confirmed after 60 s of running with CAN started; a crash, watchdog
// or power loss before that makes the bootloader start the old firmware.
//
// Nothing here touches ignition, fuel or the immobilizer.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <ota_image.h>

namespace ota_update {

// From setup(), right after the board check. `self` is this firmware's own
// image record. A new firmware that failed the board check is rolled back
// here (the node restarts into the previous firmware).
void begin(const ota::Record& self, bool board_ok, bool can_ok);

// From the garage task every cycle: confirms a new firmware after 60 s of
// running, or rolls it back if CAN never started.
void service(uint32_t uptime_ms);

struct Status {
  ota::ImageInfo running;
  char partition[17];        // running app slot ("app0" / "app1")
  bool key_built_in;         // false = every update is refused
  bool pending_verify;       // a new firmware waiting for its 60 s confirmation
  bool rolled_back;          // an earlier update was rolled back (slot marked invalid)
  bool installed;            // an update is installed and waits for Restart
  uint32_t installed_build;  // its build number
  bool downgrade_allowed;    // `ota allow-downgrade`, for the next update only
};
Status status();

// --- Upload (web server task only) ------------------------------------------
enum class Result : uint8_t {
  kOk,
  kNoKey,         // this firmware has no public key: build it with the key
  kBusy,          // an update is already running
  kBadSize,       // empty, too small to hold a signature, or bigger than the slot
  kStartFailed,   // the spare slot could not be prepared
  kWriteFailed,   // flash write failed
  kIncomplete,    // the upload stopped early (browser, session ended)
  kRejected,      // image record check failed (see the verdict)
  kBadSignature,  // not signed with James's key, or the file was changed
  kFinishFailed,  // the image did not verify or could not be made bootable
};

bool startUpload(size_t total_bytes, Result& why);
bool writeUpload(const uint8_t* data, size_t len);
// Checks the image record and the signature and makes the new firmware
// bootable. `candidate` describes the uploaded file when its record was found.
Result finishUpload(ota::Verdict& verdict, ota::ImageInfo& candidate);
void abortUpload();
const char* resultName(Result r);

// Console.
void allowDowngrade();

}  // namespace ota_update
