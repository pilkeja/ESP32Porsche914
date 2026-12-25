#include "can_commands.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <atomic>

#include "config.h"
#include "garage_wifi.h"
#include "settings.h"

#include <fuel_blend.h>

namespace can_commands {
namespace {

QueueHandle_t g_queue = nullptr;  // p914::Command, created once in begin()
FrameSink g_sink = nullptr;
EngineTurning g_engine_turning = nullptr;

std::atomic<uint32_t> g_received{0};
std::atomic<uint32_t> g_dropped{0};
std::atomic<uint32_t> g_accepted{0};
std::atomic<uint32_t> g_refused{0};

// Console task only.
int64_t g_last_change_us = 0;
bool g_changed_before = false;
int64_t g_next_print_us = 0;
uint32_t g_unprinted = 0;
uint8_t g_bench_token = 0;

void reply(const p914::Command& c, p914::CmdResult result, uint16_t installed_mask,
           uint8_t token) {
  p914::Reply r;
  if (c.cmd_id == p914::cmd::kSetInstalled) {
    p914::SetInstalledReply sr;
    sr.result = result;
    sr.installed_mask = installed_mask;
    sr.token = token;
    r = p914::makeSetInstalledReply(c.sender, sr);
  } else {
    r.sender = p914::kNodeEngine;
    r.to_node = c.sender;
    r.cmd_id = c.cmd_id;
    r.result = result;
  }
  p914::CanFrame f;
  p914::packReply(r, f);
  if (g_sink != nullptr) g_sink(f);
}

// One console line, at most once per cfg::kCanCmdPrintIntervalMs; lines in
// between are counted and the count is shown on the next one.
void report(int64_t now_us, const p914::Command& c, const p914::SetInstalled* req,
            p914::CmdResult result, uint16_t mask) {
  if (now_us < g_next_print_us) {
    ++g_unprinted;
    return;
  }
  g_next_print_us = now_us + static_cast<int64_t>(cfg::kCanCmdPrintIntervalMs) * 1000;
  if (req != nullptr) {
    Serial.printf("[CMD] from node %u: set installed change=0x%04X on=0x%04X -> %s, installed "
                  "now 0x%04X (+%lu more since the last line)\r\n",
                  c.sender, static_cast<unsigned>(req->change_mask),
                  static_cast<unsigned>(req->installed_bits), p914::cmdResultName(result),
                  static_cast<unsigned>(mask), static_cast<unsigned long>(g_unprinted));
  } else {
    Serial.printf("[CMD] from node %u: command %u -> %s (+%lu more since the last line)\r\n",
                  c.sender, c.cmd_id, p914::cmdResultName(result),
                  static_cast<unsigned long>(g_unprinted));
  }
  g_unprinted = 0;
}

// Reply to a set-fuel command: the result and the blend saved now (not
// available while none was ever set), so a refused command still tells the
// dash what is set.
void replyFuel(const p914::Command& c, p914::CmdResult result, uint8_t token) {
  p914::SetFuelReply sr;
  sr.result = result;
  sr.token = token;
  if (settings::fuelSet()) {
    const fuel::Blend b = settings::fuelBlend();
    sr.fuel1_pct = b.fuel1_pct;
    sr.fuel1_octane = b.fuel1_octane;
    sr.fuel2_octane = b.fuel2_octane;
  }
  p914::CanFrame f;
  p914::packReply(p914::makeSetFuelReply(c.sender, sr), f);
  if (g_sink != nullptr) g_sink(f);
}

void handleSetFuel(const p914::Command& c, const p914::SetFuel& req, int64_t now_us) {
  const bool turning = g_engine_turning != nullptr && g_engine_turning();
  p914::CmdResult result = p914::checkSetFuel(c.sender, req, turning);
  if (result == p914::CmdResult::kOk && g_changed_before &&
      now_us - g_last_change_us < static_cast<int64_t>(cfg::kCanCmdMinIntervalMs) * 1000) {
    result = p914::CmdResult::kBusy;
  }
  if (result == p914::CmdResult::kOk) {
    g_changed_before = true;
    g_last_change_us = now_us;
    fuel::Blend b;
    b.fuel1_pct = req.fuel1_pct;
    b.fuel1_octane = req.fuel1_octane;
    b.fuel2_octane = req.fuel2_octane;
    if (!settings::setFuel(b)) result = p914::CmdResult::kSaveFailed;
  }
  if (result == p914::CmdResult::kOk) {
    ++g_accepted;
  } else {
    ++g_refused;
  }
  replyFuel(c, result, req.token);
  if (now_us < g_next_print_us) {
    ++g_unprinted;
    return;
  }
  g_next_print_us = now_us + static_cast<int64_t>(cfg::kCanCmdPrintIntervalMs) * 1000;
  char text[40];
  fuel::formatBlend(settings::fuelBlend(), text, sizeof(text));
  Serial.printf("[CMD] from node %u: set fuel %u%% of %u / %u -> %s, fuel now %s (+%lu more since "
                "the last line)\r\n",
                c.sender, req.fuel1_pct, req.fuel1_octane, req.fuel2_octane,
                p914::cmdResultName(result), settings::fuelSet() ? text : "not set",
                static_cast<unsigned long>(g_unprinted));
  g_unprinted = 0;
}

// Garage Wi-Fi from the dash switch. The session rules (lib/p914_garage) still
// decide whether the radio starts; this only asks, stops or reports.
void handleGarageWifi(const p914::Command& c, const p914::GarageWifi& req, int64_t now_us) {
  const bool turning = g_engine_turning != nullptr && g_engine_turning();
  p914::GarageWifiReply sr;
  sr.result = p914::checkGarageWifi(c.sender, req, turning);
  sr.token = req.token;
  sr.ssid_suffix = garage_wifi::ssidSuffix();
  sr.wifi = garage_wifi::wifiStatusByte();
  if (sr.result == p914::CmdResult::kOk && req.action != p914::WifiAction::kQuery) {
    const bool on = req.action == p914::WifiAction::kOn;
    const char* why = "";
    if (!on) {
      garage_wifi::cancel();
      sr.wifi = p914::wifiByte(p914::WifiState::kOff, p914::WifiReason::kStoppedByUser);
    } else if (p914::wifiStateOf(sr.wifi) == p914::WifiState::kOff) {
      if (p914::wifiReasonOf(sr.wifi) == p914::WifiReason::kNoPasswords) {
        // Nothing to ask for until they are set over USB.
      } else if (garage_wifi::request(garage_wifi::Network::kHotspot, &why)) {
        sr.wifi = p914::wifiByte(p914::WifiState::kWaiting, p914::WifiReason::kSettling);
      } else {
        sr.result = p914::CmdResult::kNotAllowed;
      }
    }
    ++(sr.result == p914::CmdResult::kOk ? g_accepted : g_refused);
    if (now_us >= g_next_print_us) {
      g_next_print_us = now_us + static_cast<int64_t>(cfg::kCanCmdPrintIntervalMs) * 1000;
      Serial.printf("[CMD] from node %u: garage Wi-Fi %s -> %s\r\n", c.sender, on ? "on" : "off",
                    p914::cmdResultName(sr.result));
    }
  }
  p914::CanFrame f;
  p914::packReply(p914::makeGarageWifiReply(c.sender, sr), f);
  if (g_sink != nullptr) g_sink(f);
}

void handle(const p914::Command& c, int64_t now_us) {
  p914::GarageWifi wifi_req;
  if (p914::decodeGarageWifi(c, wifi_req)) {
    handleGarageWifi(c, wifi_req, now_us);
    return;
  }
  p914::SetFuel fuel_req;
  if (p914::decodeSetFuel(c, fuel_req)) {
    handleSetFuel(c, fuel_req, now_us);
    return;
  }
  p914::SetInstalled req;
  if (!p914::decodeSetInstalled(c, req)) {
    ++g_refused;
    reply(c, p914::CmdResult::kUnknownCommand, 0, 0);
    report(now_us, c, nullptr, p914::CmdResult::kUnknownCommand, 0);
    return;
  }

  const bool turning = g_engine_turning != nullptr && g_engine_turning();
  p914::CmdResult result = p914::checkSetInstalled(c.sender, req, turning);
  if (result == p914::CmdResult::kOk && g_changed_before &&
      now_us - g_last_change_us < static_cast<int64_t>(cfg::kCanCmdMinIntervalMs) * 1000) {
    result = p914::CmdResult::kBusy;
  }
  if (result == p914::CmdResult::kOk) {
    g_changed_before = true;
    g_last_change_us = now_us;
    if (!settings::setInstalledBits(req.change_mask, req.installed_bits)) {
      result = p914::CmdResult::kSaveFailed;
    }
  }
  if (result == p914::CmdResult::kOk) {
    ++g_accepted;
  } else {
    ++g_refused;
  }
  const uint16_t mask = settings::installedMask();
  reply(c, result, mask, req.token);
  report(now_us, c, &req, result, mask);
}

}  // namespace

void begin(FrameSink sink, EngineTurning engine_turning) {
  g_sink = sink;
  g_engine_turning = engine_turning;
  if (g_queue == nullptr) g_queue = xQueueCreate(cfg::kCanCmdQueueLen, sizeof(p914::Command));
  if (g_queue == nullptr) Serial.println("WARNING: CAN command queue not created");
}

void onFrame(const p914::CanFrame& frame) {
  p914::Command c;
  if (!p914::decodeCommand(frame, c) || c.target != p914::kNodeEngine) return;
  ++g_received;
  if (g_queue == nullptr || xQueueSend(g_queue, &c, 0) != pdTRUE) ++g_dropped;
}

void service(int64_t now_us) {
  if (g_queue == nullptr) return;
  p914::Command c;
  if (xQueueReceive(g_queue, &c, 0) == pdTRUE) handle(c, now_us);
}

bool sendBenchSetInstalled(uint16_t change_mask, uint16_t installed_bits) {
  if (!cfg::kCanSelfTestLoopback || g_sink == nullptr) return false;
  p914::SetInstalled req;
  req.change_mask = change_mask;
  req.installed_bits = installed_bits;
  req.token = ++g_bench_token;
  p914::CanFrame f;
  p914::packCommand(p914::makeSetInstalled(p914::kNodeDash, req), f);
  return g_sink(f);
}

bool sendBenchSetFuel(uint8_t fuel1_pct, uint8_t fuel1_octane, uint8_t fuel2_octane) {
  if (!cfg::kCanSelfTestLoopback || g_sink == nullptr) return false;
  p914::SetFuel req;
  req.fuel1_pct = fuel1_pct;
  req.fuel1_octane = fuel1_octane;
  req.fuel2_octane = fuel2_octane;
  req.token = ++g_bench_token;
  p914::CanFrame f;
  p914::packCommand(p914::makeSetFuel(p914::kNodeDash, req), f);
  return g_sink(f);
}

Stats stats() {
  Stats s;
  s.received = g_received;
  s.dropped = g_dropped;
  s.accepted = g_accepted;
  s.refused = g_refused;
  return s;
}

bool sendBenchGarageWifi(p914::WifiAction action) {
  if (!cfg::kCanSelfTestLoopback || g_sink == nullptr) return false;
  p914::GarageWifi req;
  req.action = action;
  req.token = ++g_bench_token;
  p914::CanFrame f;
  p914::packCommand(p914::makeGarageWifi(p914::kNodeDash, req), f);
  return g_sink(f);
}

}  // namespace can_commands
