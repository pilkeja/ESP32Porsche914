// garage_wifi.h - Garage Wi-Fi on Node A: download the SD card logs over
// Wi-Fi while the car is parked (docs/wifi_service.md, build step 1).
//
// The radio is off unless a garage session is open. The rules (requested,
// key off, engine stopped, not moving, board OK, time limits) are pure code
// in lib/p914_garage; this module feeds them Node A's own inputs every
// 100 ms and starts or stops the radio and the web page to match.
//
// Network: Node A's own hotspot ("P914-xxxx", WPA2/WPA3, one device). In
// bench mode only, `wifi on wokwi` joins Wokwi's simulated open network
// instead, because Wokwi cannot simulate a hotspot.
//
// Web page (ESP-IDF esp_http_server, its own task at our lowest priority):
// login with the web password (salted hash in NVS, lockout after 5 wrong
// tries), list the logs, download one, delete a closed one. The SD card is
// reached only through the logger's card-access functions, which take the
// SD bus lock per piece, so the logger keeps recording.
//
// Heap: the Wi-Fi driver, network stack and web server allocate during a
// session only (CLAUDE.md exception, approved with the spec), never per frame
// and never while the car can be driven.
//
// Nothing here touches ignition, fuel or the immobilizer.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <garage.h>
#include <p914_can.h>

namespace garage_wifi {

enum class Network : uint8_t {
  kHotspot = 0,  // Node A's own access point (the car)
  kWokwi = 1,    // bench mode only: join Wokwi-GUEST (simulator)
};

struct Status {
  garage::State state;
  garage::Reason reason;
  Network network;
  bool wifi_password_set;
  bool web_password_set;
  uint8_t channel;
  uint8_t devices;
  bool connected;         // Wokwi: joined the network; hotspot: started
  uint32_t remaining_s;   // before the session ends by itself
  uint32_t sessions;      // since boot
  uint32_t downloads;     // files sent since boot
  uint32_t logins_failed; // wrong web passwords since boot
  char ssid[garage::kSsidLen + 1];
  char ip[16];
};

// Call once in setup(), after settings::begin(). `board_ok` is the boot
// check result; `engine_turning` reads Node A's own RPM input.
void begin(bool board_ok, bool (*engine_turning)());

// FreeRTOS task body (priority cfg::kGarageTaskPrio, period
// cfg::kGarageTaskPeriodMs). Subscribes to the task watchdog.
void task(void*);

// From can_rx: reads Node C's speed (0x301), which can only refuse or end a
// session. Never blocks.
void onFrame(const p914::CanFrame& frame, int64_t now_us);

// Console (any task). request() returns false with a reason when the network
// cannot be used at all (Wokwi network outside bench mode).
bool request(Network network, const char** why);
void cancel();
Status status();

// Console task only. Passwords are checked (garage::validWifiPassword /
// validWebPassword), saved in NVS and never printed. The web password is
// kept only as a salted SHA-256 hash.
bool setWifiPassword(const char* pass);
bool setWebPassword(const char* pass);
bool setChannel(uint8_t channel);

const char* networkName(Network n);

// The session as the dash sees it (p914::wifiByte), and the four hex digits
// of the hotspot's name. Any task.
uint8_t wifiStatusByte();
uint16_t ssidSuffix();

}  // namespace garage_wifi
