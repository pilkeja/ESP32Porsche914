// remote_task.h - Node C's remote side (docs/node_c.md "Modem and texting"):
// runs the SIM7080G, answers text messages, sends the alerts, remembers where
// the car is parked and switches the modem off on a low battery. It also sends
// the tracking positions and decides when Node C sleeps or switches off on its
// own cell (lib/p914_standby).
//
// It reaches the immobilizer only through immobilizer_task (the same commands
// the console sends) and never drives the relay. Without a SIM, `sms` on the
// USB console plays an incoming message through the same checks; its replies
// are printed, not sent.
//
// The allowed numbers, the passphrase hash and the parked position live in
// NVS on this board only.
#pragma once

#include <stdint.h>

#include <auth.h>
#include <sms_gate.h>

namespace remote_task {

bool begin(bool power_on_reset_alert);

enum class Alert : uint8_t {
  kRestartBlocked,
  kKeyOnWhileArmed,
  kFault,
  kButtonLockout,
  kPowerLoss,
  kCount,
};
// Registered on the cellular network (bit 7 of 0x310's state byte).
bool linkUp();
// Cellular signal strength 0-31 (AT+CSQ), -1 unknown. Any task.
int signalQuality();
// Car power is gone: Node C runs on its own cell.
bool onCell();

// Text every allowed number. Never blocks; safe from any task.
void alert(Alert a);

enum class RequestKind : uint8_t {
  kSimSms,
  kSetPassphrase,
  kClearPassphrase,
  kAddNumber,
  kClearNumbers,
  kListNumbers,
  kGpsFix,
  kGpsLast,
  kStatus,
  kPower,
  kPowerTestOn,
  kPowerTestOff,
};
struct Request {
  RequestKind kind = RequestKind::kStatus;
  char number[sms::kNumberCap] = {};  // kSimSms, kAddNumber
  char text[sms::kTextCap] = {};      // kSimSms
  auth::SecretRecord record;          // kSetPassphrase: salt + hash, never the words
};
bool request(const Request& r);

}  // namespace remote_task
