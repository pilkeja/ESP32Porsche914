#include "console.h"

#include <Arduino.h>
#include <ctype.h>
#include <math.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <auth.h>
#include <fuel_blend.h>
#include <garage.h>
#include <ota_image.h>
#include <p914_can.h>

#include "can_commands.h"
#include "config.h"
#include "garage_wifi.h"
#include "ota_update.h"
#include "power_hold.h"
#include "logger.h"
#include "settings.h"
#include "sensors/air_sensor.h"
#include "sensors/supply_sensor.h"
#include "sensors/analog_sensor.h"
#include "sensors/resistive_sensor.h"
#include "sensors/thermocouple_sensor.h"

namespace console {
namespace {

AnalogSensor* const* g_sensors = nullptr;
size_t g_count = 0;
ThermocoupleSensor* const* g_thermo = nullptr;
size_t g_thermo_count = 0;
ResistiveSensor* g_resistive = nullptr;
AirSensor* g_air = nullptr;
SupplySensor* g_feed = nullptr;

// The next line is a password (not echoed, not lower-cased, wiped after use).
enum class SecretInput : uint8_t { kNone, kWifiPass, kWebPass };
SecretInput g_expect = SecretInput::kNone;

constexpr const char* kNames =
    "rpm supply tps map oil fuel afr batt cht1 cht2 egt1 egt2 oiltemp fuellevel transtemp";

// One write per line (CR LF) so lines from other tasks cannot interleave.
void say(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void say(const char* fmt, ...) {
  char buf[cfg::kConsoleLineMax];
  va_list args;
  va_start(args, fmt);
  int n = vsnprintf(buf, sizeof(buf) - 2, fmt, args);
  va_end(args);
  if (n < 0) return;
  size_t len = static_cast<size_t>(n) < sizeof(buf) - 2 ? static_cast<size_t>(n) : sizeof(buf) - 3;
  buf[len++] = '\r';
  buf[len++] = '\n';
  Serial.write(reinterpret_cast<const uint8_t*>(buf), len);
}

AnalogSensor* findAnalog(const char* name) {
  for (size_t i = 0; i < g_count; ++i) {
    if (strcmp(g_sensors[i]->def().name, name) == 0) return g_sensors[i];
  }
  return nullptr;
}

ThermocoupleSensor* findThermo(const char* name) {
  for (size_t i = 0; i < g_thermo_count; ++i) {
    if (strcmp(g_thermo[i]->def().name, name) == 0) return g_thermo[i];
  }
  return nullptr;
}

// Resistive channel index for a name, or -1.
int findResistive(const char* name) {
  for (size_t i = 0; i < kResistiveChannelCount; ++i) {
    if (strcmp(kResistiveChannels[i].name, name) == 0) return static_cast<int>(i);
  }
  return -1;
}

// p914::sensor_channel bit for a name, or -1.
int channelOf(const char* name) {
  if (strcmp(name, "rpm") == 0) return p914::sensor_channel::kRpm;
  const AnalogSensor* s = findAnalog(name);
  if (s != nullptr) return s->def().can_channel;
  const ThermocoupleSensor* t = findThermo(name);
  if (t != nullptr) return t->def().can_channel;
  const int r = findResistive(name);
  return r >= 0 ? kResistiveChannels[r].can_channel : -1;
}

const char* presetName(ResistiveChannel ch, const SenderChoice& c);

void printResistive(size_t i) {
  const ResistiveChannelDef& def = kResistiveChannels[i];
  const ResistiveChannel ch = static_cast<ResistiveChannel>(i);
  if (!settings::installed(def.can_channel)) {
    say("  %-9s off  ADS1115 AIN%u", def.name, def.ads_input);
    return;
  }
  const ResistiveSensor::Snapshot snap =
      g_resistive != nullptr ? g_resistive->snapshot(ch) : ResistiveSensor::Snapshot{};
  if (!snap.installed) {
    say("  %-9s ON   ADS1115 AIN%u (no reading yet)", def.name, def.ads_input);
    return;
  }
  const resistive::Calibration cal = settings::resistiveCalibration(ch);
  if (!snap.read_ok) {
    say("  %-9s ON   ADS1115 AIN%u no answer from the ADS1115 (I2C errors %lu)  %-5s "
        "faults=0x%02X",
        def.name, def.ads_input,
        static_cast<unsigned long>(g_resistive != nullptr ? g_resistive->busErrors() : 0),
        p914::stateName(snap.state), snap.faults);
    return;
  }
  char ohms[16];
  if (isfinite(snap.ohms)) {
    snprintf(ohms, sizeof(ohms), "%7.1f", static_cast<double>(snap.ohms));
  } else {
    snprintf(ohms, sizeof(ohms), "%7s", "open");
  }
  const SenderChoice sender = settings::resistiveSender(ch);
  say("  %-9s ON   ADS1115 AIN%u [%s] sender %6.1f mV  ref %6.1f mV  %s ohm  value %7.1f %-2s "
      "%-5s faults=0x%02X  cal %+.2f x%.3f",
      def.name, def.ads_input, presetName(ch, sender), static_cast<double>(snap.sender_mv),
      static_cast<double>(snap.ref_mv), ohms, static_cast<double>(snap.value), def.unit,
      p914::stateName(snap.state), snap.faults, static_cast<double>(cal.offset),
      static_cast<double>(cal.scale));
}

// Preset name of a sender choice, e.g. "240-33".
const char* presetName(ResistiveChannel ch, const SenderChoice& c) {
  const ResistiveChannelDef& def = resistiveChannel(ch);
  return c.preset < def.preset_count ? def.presets[c.preset].name : "?";
}

void printSender(size_t i) {
  const ResistiveChannel ch = static_cast<ResistiveChannel>(i);
  const ResistiveChannelDef& def = kResistiveChannels[i];
  const SenderChoice c = settings::resistiveSender(ch);
  if (c.preset < def.preset_count && def.presets[c.preset].config == nullptr) {
    say("%s: sender %s, R25 %.0f ohm, B %.0f", def.name, presetName(ch, c),
        static_cast<double>(c.r25), static_cast<double>(c.beta));
  } else {
    say("%s: sender %s", def.name, presetName(ch, c));
  }
  for (uint8_t p = 0; p < def.preset_count; ++p) {
    say("  %c %-7s %s", p == c.preset ? '*' : ' ', def.presets[p].name, def.presets[p].description);
  }
}

bool parseFloat(const char* s, float& out);
bool parseUint(const char* s, unsigned long& out);

// sender                        list the presets and the current choice
// sender <channel> <preset>     pick a preset (saved; resets that calibration)
// sender oiltemp beta <R25> <B> any NTC by its data-sheet R25 and B
void doSender(const char* name, const char* preset, const char* a, const char* b) {
  if (name == nullptr) {
    for (size_t i = 0; i < kResistiveChannelCount; ++i) printSender(i);
    say("Change with: sender <oiltemp|fuellevel|transtemp> <preset>  (beta: sender oiltemp beta <R25> <B>)");
    return;
  }
  const int r = findResistive(name);
  if (r < 0) {
    say("Usage: sender <oiltemp|fuellevel|transtemp> <preset>. Type 'sender' for the list.");
    return;
  }
  const ResistiveChannel ch = static_cast<ResistiveChannel>(r);
  const ResistiveChannelDef& def = kResistiveChannels[r];
  if (preset == nullptr) {
    printSender(static_cast<size_t>(r));
    return;
  }
  const int p = findPreset(ch, preset);
  if (p < 0) {
    say("%s: unknown sender '%s'. Type 'sender %s' for the list.", def.name, preset, def.name);
    return;
  }
  SenderChoice c = settings::resistiveSender(ch);
  c.preset = static_cast<uint8_t>(p);
  if (def.presets[p].config == nullptr) {
    if (a != nullptr || b != nullptr) {
      if (!parseFloat(a, c.r25) || !parseFloat(b, c.beta)) {
        say("Usage: sender %s %s <R25 ohm> <B>   e.g. sender %s %s 2000 3500", def.name, preset,
            def.name, preset);
        return;
      }
    } else if (!resistive::betaValid(c.r25, c.beta)) {
      c.r25 = def.beta_default_r25;
      c.beta = def.beta_default_b;
    }
    if (!resistive::betaValid(c.r25, c.beta)) {
      say("%s: rejected. R25 must be %.0f-%.0f ohm and B %.0f-%.0f", def.name,
          static_cast<double>(resistive::kBetaR25Min), static_cast<double>(resistive::kBetaR25Max),
          static_cast<double>(resistive::kBetaBMin), static_cast<double>(resistive::kBetaBMax));
      return;
    }
  }
  const bool ok = settings::setResistiveSender(ch, c);
  say("%s: sender %s%s", def.name, def.presets[p].name,
      ok ? " (saved; calibration reset to none)" : " - NVS write FAILED");
  if (ok) printSender(static_cast<size_t>(r));
}

// Chip fault code as words, e.g. "open", "short-gnd".
const char* chipFaultName(uint8_t chip) {
  if (chip & thermo::chip_fault::kOpen) return "open";
  if (chip & thermo::chip_fault::kShortGnd) return "short-gnd";
  if (chip & thermo::chip_fault::kShortVcc) return "short-vcc";
  if (chip & thermo::chip_fault::kNoResponse) return "no-response";
  if (chip & thermo::chip_fault::kColdJunction) return "cj-range";
  return "none";
}

void printThermo(const ThermocoupleSensor& t) {
  const ThermocoupleSensor::Snapshot snap = t.snapshot();
  const thermo::Calibration cal = settings::thermoCalibration(t.channel());
  if (!settings::installed(t.def().can_channel)) {
    say("  %-6s off  CS GPIO%-2u", t.def().name, t.def().cs_pin);
    return;
  }
  if (!snap.installed) {
    say("  %-6s ON   CS GPIO%-2u (no reading yet)", t.def().name, t.def().cs_pin);
    return;
  }
  char value[16];
  if (isfinite(snap.value)) {
    snprintf(value, sizeof(value), "%7.1f C", static_cast<double>(snap.value));
  } else {
    snprintf(value, sizeof(value), "%9s", "--");
  }
  char cj[16];
  if (isfinite(snap.cj_c)) {
    snprintf(cj, sizeof(cj), "%5.1f C", static_cast<double>(snap.cj_c));
  } else {
    snprintf(cj, sizeof(cj), "%7s", "--");
  }
  say("  %-6s ON   CS GPIO%-2u raw 0x%08lX  value %s  chip %s  %-5s faults=0x%02X chip=%s "
      "bad_reads=%u  cal %+.2f x%.3f",
      t.def().name, t.def().cs_pin, static_cast<unsigned long>(snap.raw), value, cj,
      p914::stateName(snap.state), snap.faults, chipFaultName(snap.chip_faults),
      static_cast<unsigned>(snap.bad_reads), static_cast<double>(cal.offset),
      static_cast<double>(cal.scale));
}

void printHelp() {
  say("Commands:");
  say("  sensors                      list every sensor channel");
  say("  install <name|all> on|off    switch a sensor channel on or off (saved)");
  say("  cal <name> <offset> <scale>  value = curve x scale + offset (saved)");
  say("  cal <name> reset             offset 0, scale 1");
  say("  sender [oiltemp|fuellevel|transtemp [preset]]  oil temp / fuel / trans temp sender type (saved)");
  say("  air                          air pressure / temperature sensor (BME280) status");
  say("  ina                          12 V feed monitor (INA226): volts and amps to the nodes");
  say("  fuel                         fuel blend written into the logs");
  say("  fuel <pct1> <oct1> <oct2>    set it: pct1 percent of fuel 1 (octane oct1), rest fuel 2 (oct2)");
  say("  log                          SD card logger status");
  say("  wifi status                  garage Wi-Fi session (log download)");
  say("  wifi on | off                start or end a garage session (key off, engine stopped)");
  if (cfg::kCanSelfTestLoopback) {
    say("  wifi on wokwi                bench/Wokwi: join Wokwi-GUEST instead of the hotspot");
  }
  say("  wifi pass set                hotspot password, 12-63 chars (asked next, not shown)");
  say("  wifi webpass set             web page password, 8-63 chars (asked next, not shown)");
  say("  wifi channel <1-13>          hotspot channel");
  say("  power                        key on/off, supply hold state, last release");
  say("  ota status                   running firmware build, update and rollback state");
  say("  ota allow-downgrade          accept an older (or the same) build at the next update");
  if (cfg::kCanSelfTestLoopback) {
    say("  dash install <name|all> on|off  bench test: send the dash's CAN command (0x602)");
    say("  dash fuel <pct1> <oct1> <oct2>  bench test: send the dash's set-fuel command (0x602)");
    say("  dash wifi on|off             bench test: send the dash's Wi-Fi switch (0x602)");
  }
  say("Names: %s", kNames);
}

void printSensors() {
  say("Sensor channels (installed flags and calibration are kept in NVS):");
  say("  %-6s %-3s  (RPM value: see the [RX] 0x100 ENGINE line)", "rpm",
      settings::installed(p914::sensor_channel::kRpm) ? "ON" : "off");
  for (size_t i = 0; i < g_count; ++i) {
    const AnalogSensor& s = *g_sensors[i];
    const AnalogSensor::Snapshot snap = s.snapshot();
    const analog::Calibration cal = settings::calibration(s.channel());
    if (!settings::installed(s.def().can_channel)) {
      say("  %-6s off  GPIO%-2u", s.def().name, s.def().pin);
      continue;
    }
    if (!snap.installed) {  // just switched on, or sensors blocked by the board check
      say("  %-6s ON   GPIO%-2u (no reading yet)", s.def().name, s.def().pin);
      continue;
    }
    say("  %-6s ON   GPIO%-2u pin %5.0f mV  sender %5.0f mV  value %8.2f %-4s %-5s faults=0x%02X  "
        "cal %+.2f x%.3f",
        s.def().name, s.def().pin, static_cast<double>(snap.pin_mv),
        static_cast<double>(snap.sender_mv), static_cast<double>(snap.value), s.def().unit,
        p914::stateName(snap.state), snap.faults, static_cast<double>(cal.offset),
        static_cast<double>(cal.scale));
  }
  for (size_t i = 0; i < g_thermo_count; ++i) printThermo(*g_thermo[i]);
  for (size_t i = 0; i < kResistiveChannelCount; ++i) printResistive(i);
}

void doInstall(const char* name, const char* onoff) {
  if (name == nullptr || onoff == nullptr ||
      (strcmp(onoff, "on") != 0 && strcmp(onoff, "off") != 0)) {
    say("Usage: install <name|all> on|off");
    return;
  }
  const bool on = strcmp(onoff, "on") == 0;
  if (strcmp(name, "all") == 0) {
    bool ok = settings::setInstalled(p914::sensor_channel::kRpm, on);
    for (size_t i = 0; i < g_count; ++i) {
      ok = settings::setInstalled(g_sensors[i]->def().can_channel, on) && ok;
    }
    for (size_t i = 0; i < g_thermo_count; ++i) {
      ok = settings::setInstalled(g_thermo[i]->def().can_channel, on) && ok;
    }
    for (size_t i = 0; i < kResistiveChannelCount; ++i) {
      ok = settings::setInstalled(kResistiveChannels[i].can_channel, on) && ok;
    }
    say("all: %s%s", on ? "installed" : "not installed", ok ? " (saved)" : " - NVS write FAILED");
    return;
  }
  const int ch = channelOf(name);
  if (ch < 0) {
    say("Unknown sensor '%s'. Names: %s", name, kNames);
    return;
  }
  const bool ok = settings::setInstalled(static_cast<uint8_t>(ch), on);
  say("%s: %s%s", name, on ? "installed" : "not installed", ok ? " (saved)" : " - NVS write FAILED");
  if (ok && (ch == p914::sensor_channel::kBattery || ch == p914::sensor_channel::kSensorSupply)) {
    say("%s: the boot check %s this supply from the next boot", name, on ? "tests" : "skips");
  }
}

// Bench test of the dash's "set installed" CAN command: Node A sends the
// 0x602 frame itself, the loopback brings it back, and Node A answers it on
// 0x681 exactly as it would answer the dash (engine-running rule included).
void doDash(const char* what, const char* name, const char* onoff, const char* a4) {
  if (!cfg::kCanSelfTestLoopback) {
    say("dash: only in the self-test loopback build (Node B owns 0x602 on a real bus)");
    return;
  }
  if (what != nullptr && strcmp(what, "wifi") == 0) {
    if (name == nullptr || (strcmp(name, "on") != 0 && strcmp(name, "off") != 0)) {
      say("Usage: dash wifi on|off");
    } else if (can_commands::sendBenchGarageWifi(strcmp(name, "on") == 0
                                                     ? p914::WifiAction::kOn
                                                     : p914::WifiAction::kOff)) {
      say("dash: sent 0x602 garage Wi-Fi %s; watch for the [CMD] and [RX] 0x681 lines", name);
    } else {
      say("dash: could not send the frame (CAN not running?)");
    }
    return;
  }
  if (what != nullptr && strcmp(what, "fuel") == 0) {
    unsigned long pct = 0, o1 = 0, o2 = 0;
    if (!parseUint(name, pct) || !parseUint(onoff, o1) || !parseUint(a4, o2) || pct > 255 ||
        o1 > 255 || o2 > 255) {
      say("Usage: dash fuel <pct1> <oct1> <oct2>");
      return;
    }
    if (can_commands::sendBenchSetFuel(static_cast<uint8_t>(pct), static_cast<uint8_t>(o1),
                                       static_cast<uint8_t>(o2))) {
      say("dash: sent 0x602 set fuel %lu %% of %lu / %lu; watch for the [CMD] and [RX] 0x681 "
          "lines",
          pct, o1, o2);
    } else {
      say("dash: could not send the frame (CAN not running?)");
    }
    return;
  }
  if (what == nullptr || strcmp(what, "install") != 0 || name == nullptr || onoff == nullptr ||
      (strcmp(onoff, "on") != 0 && strcmp(onoff, "off") != 0)) {
    say("Usage: dash install <name|all> on|off   or   dash fuel <pct1> <oct1> <oct2>");
    return;
  }
  uint16_t change = 0;
  if (strcmp(name, "all") == 0) {
    change = p914::kAllSensorChannels;
  } else {
    const int ch = channelOf(name);
    if (ch < 0) {
      say("Unknown sensor '%s'. Names: %s", name, kNames);
      return;
    }
    change = p914::sensor_channel::mask(static_cast<uint8_t>(ch));
  }
  const uint16_t bits = strcmp(onoff, "on") == 0 ? change : 0;
  if (can_commands::sendBenchSetInstalled(change, bits)) {
    say("dash: sent 0x602 set installed change=0x%04X on=0x%04X; watch for the [CMD] and "
        "[RX] 0x681 lines",
        static_cast<unsigned>(change), static_cast<unsigned>(bits));
  } else {
    say("dash: could not send the frame (CAN not running?)");
  }
}

bool parseUint(const char* s, unsigned long& out) {
  if (s == nullptr || *s == '\0') return false;
  char* end = nullptr;
  out = strtoul(s, &end, 10);
  return end != s && *end == '\0';
}

// Air sensor status (BME280 / BMP280 on I2C 0x76 or 0x77).
void printAir() {
  if (g_air == nullptr) {
    say("air: sensor not started (board check failed?)");
    return;
  }
  const AirSensor::Snapshot s = g_air->snapshot();
  if (s.chip == bme280::Chip::kNone) {
    if (s.chip_id != 0) {
      say("air: not fitted - something at 0x%02X/0x%02X answers with chip ID 0x%02X, not a "
          "BME280 or BMP280",
          cfg::kBme280Address, cfg::kBme280AltAddress, s.chip_id);
    } else {
      say("air: not fitted (no answer at 0x%02X or 0x%02X; looked for again every %lu s)",
          cfg::kBme280Address, cfg::kBme280AltAddress,
          static_cast<unsigned long>(cfg::kAirDetectRetryMs / 1000));
    }
    return;
  }
  say("air: %s at 0x%02X (chip ID 0x%02X)%s", s.chip == bme280::Chip::kBme280 ? "BME280" : "BMP280",
      s.address, s.chip_id,
      s.chip == bme280::Chip::kBmp280 ? " - no humidity (many cheap BME280 boards are BMP280)" : "");
  if (!s.reading_valid) {
    say("air: no reading yet (reads ok=%lu failed=%lu)", static_cast<unsigned long>(s.reads_ok),
        static_cast<unsigned long>(s.reads_failed));
    return;
  }
  char hum[24] = "n/a";
  if (s.has_humidity) snprintf(hum, sizeof(hum), "%.1f %%", static_cast<double>(s.humidity_pct));
  say("air: %.1f hPa  %.1f C  humidity %s  (reads ok=%lu failed=%lu, faults=0x%02X%s)",
      static_cast<double>(s.press_hpa), static_cast<double>(s.temp_c), hum,
      static_cast<unsigned long>(s.reads_ok), static_cast<unsigned long>(s.reads_failed), s.faults,
      s.read_ok ? "" : ", last read FAILED");
}

// 12 V feed monitor status (INA226 on I2C 0x40).
void printIna() {
  if (g_feed == nullptr) {
    say("ina: sensor not started (board check failed?)");
    return;
  }
  const SupplySensor::Snapshot s = g_feed->snapshot();
  if (!s.found) {
    if (s.manufacturer_id != 0 || s.die_id != 0) {
      say("ina: not fitted - something at 0x%02X answers with IDs 0x%04X / 0x%04X, not an INA226",
          cfg::kIna226Address, static_cast<unsigned>(s.manufacturer_id),
          static_cast<unsigned>(s.die_id));
    } else {
      say("ina: not fitted (no answer at 0x%02X; looked for again every %lu s)",
          cfg::kIna226Address, static_cast<unsigned long>(cfg::kInaDetectRetryMs / 1000));
    }
    return;
  }
  say("ina: INA226 at 0x%02X (die ID 0x%04X), shunt %.0f mOhm", cfg::kIna226Address,
      static_cast<unsigned>(s.die_id), static_cast<double>(cfg::kInaShuntMilliohm));
  if (!s.reading_valid) {
    say("ina: no reading yet (reads ok=%lu failed=%lu)", static_cast<unsigned long>(s.reads_ok),
        static_cast<unsigned long>(s.reads_failed));
    return;
  }
  say("ina: %.2f V  %.3f A  %.1f W  (reads ok=%lu failed=%lu, faults=0x%02X%s)",
      static_cast<double>(s.millivolts) / 1000.0, static_cast<double>(s.milliamps) / 1000.0,
      static_cast<double>(s.millivolts) * static_cast<double>(s.milliamps) / 1.0e6,
      static_cast<unsigned long>(s.reads_ok), static_cast<unsigned long>(s.reads_failed), s.faults,
      s.read_ok ? "" : ", last read FAILED");
}

void printFuel() {
  if (!settings::fuelSet()) {
    say("fuel: not set (the logs say so). Set it with: fuel <pct1> <oct1> <oct2>, e.g. fuel 25 110 93");
    return;
  }
  const fuel::Blend b = settings::fuelBlend();
  char text[40];
  fuel::formatBlend(b, text, sizeof(text));
  const uint16_t est = fuel::estimateOctaneX10(b);
  say("fuel: %s (fuel 1 = %u %% of octane %u, fuel 2 = %u %% of octane %u), estimate %u.%u octane",
      text, b.fuel1_pct, b.fuel1_octane, fuel::fuel2Pct(b), b.fuel2_octane,
      static_cast<unsigned>(est / 10u), static_cast<unsigned>(est % 10u));
}

void doFuel(const char* a1, const char* a2, const char* a3) {
  if (a1 == nullptr) {
    printFuel();
    return;
  }
  unsigned long pct = 0, o1 = 0, o2 = 0;
  if (!parseUint(a1, pct) || !parseUint(a2, o1) || !parseUint(a3, o2)) {
    say("Usage: fuel <pct1> <oct1> <oct2>   e.g. fuel 25 110 93 = 25%% of 110 + 75%% of 93");
    return;
  }
  fuel::Blend b;
  b.fuel1_pct = static_cast<uint8_t>(pct > 255 ? 255 : pct);
  b.fuel1_octane = static_cast<uint8_t>(o1 > 255 ? 255 : o1);
  b.fuel2_octane = static_cast<uint8_t>(o2 > 255 ? 255 : o2);
  if (!fuel::valid(b)) {
    say("fuel: pct1 must be 0-100 and both octane numbers %u-%u", p914::kFuelOctaneMin,
        p914::kFuelOctaneMax);
    return;
  }
  if (!settings::setFuel(b)) {
    say("fuel: NVS write FAILED, nothing changed");
    return;
  }
  printFuel();
}

bool parseFloat(const char* s, float& out) {
  if (s == nullptr) return false;
  char* end = nullptr;
  out = strtof(s, &end);
  return end != s && *end == '\0';
}

void doThermoCal(ThermocoupleSensor& t, const char* a, const char* b) {
  const char* name = t.def().name;
  thermo::Calibration cal;
  if (a != nullptr && strcmp(a, "reset") == 0) {
    // defaults: offset 0, scale 1
  } else if (!parseFloat(a, cal.offset) || !parseFloat(b, cal.scale)) {
    say("Usage: cal %s <offset C> <scale>   e.g. cal %s -3 1.0", name, name);
    return;
  }
  if (!thermo::calibrationValid(cal)) {
    say("%s: rejected. Scale must be %.1f-%.1f and |offset| at most %.0f C", name,
        static_cast<double>(thermo::kCalScaleMin), static_cast<double>(thermo::kCalScaleMax),
        static_cast<double>(thermo::kCalOffsetMaxC));
    return;
  }
  const bool ok = settings::setThermoCalibration(t.channel(), cal);
  say("%s: offset %+.2f C, scale %.4f%s", name, static_cast<double>(cal.offset),
      static_cast<double>(cal.scale), ok ? " (saved)" : " - NVS write FAILED");
}

void doResistiveCal(size_t i, const char* a, const char* b) {
  const ResistiveChannelDef& def = kResistiveChannels[i];
  resistive::Calibration cal;
  if (a != nullptr && strcmp(a, "reset") == 0) {
    // defaults: offset 0, scale 1
  } else if (!parseFloat(a, cal.offset) || !parseFloat(b, cal.scale)) {
    say("Usage: cal %s <offset %s> <scale>   e.g. cal %s -2 1.0", def.name, def.unit, def.name);
    return;
  }
  const ResistiveChannel ch = static_cast<ResistiveChannel>(i);
  float offset_max = 0.0f;
  if (!calibrationValid(ch, settings::resistiveSender(ch), cal, &offset_max)) {
    say("%s: rejected. Scale must be %.1f-%.1f and |offset| at most %.1f %s", def.name,
        static_cast<double>(resistive::kCalScaleMin), static_cast<double>(resistive::kCalScaleMax),
        static_cast<double>(offset_max), def.unit);
    return;
  }
  const bool ok = settings::setResistiveCalibration(ch, cal);
  say("%s: offset %+.2f %s, scale %.4f%s", def.name, static_cast<double>(cal.offset), def.unit,
      static_cast<double>(cal.scale), ok ? " (saved)" : " - NVS write FAILED");
}

void doCal(const char* name, const char* a, const char* b) {
  const int r = name != nullptr ? findResistive(name) : -1;
  if (r >= 0) {
    doResistiveCal(static_cast<size_t>(r), a, b);
    return;
  }
  ThermocoupleSensor* t = name != nullptr ? findThermo(name) : nullptr;
  if (t != nullptr) {
    doThermoCal(*t, a, b);
    return;
  }
  AnalogSensor* s = name != nullptr ? findAnalog(name) : nullptr;
  if (s == nullptr) {
    say("Usage: cal <name> <offset> <scale> | reset   names: %s", kNames + 4);
    return;
  }
  analog::Calibration cal;
  if (a != nullptr && strcmp(a, "reset") == 0) {
    // defaults: offset 0, scale 1
  } else if (!parseFloat(a, cal.offset) || !parseFloat(b, cal.scale)) {
    say("Usage: cal %s <offset> <scale>   e.g. cal %s 1.5 1.0", name, name);
    return;
  }
  if (!analog::calibrationValid(cal, *s->def().sender)) {
    say("%s: rejected. Scale must be %.1f-%.1f and |offset| at most %.2f %s", name,
        static_cast<double>(analog::kCalScaleMin), static_cast<double>(analog::kCalScaleMax),
        static_cast<double>(analog::curveSpan(s->def().sender->curve) *
                            analog::kCalOffsetSpanFraction),
        s->def().unit);
    return;
  }
  const bool ok = settings::setCalibration(s->channel(), cal);
  say("%s: offset %+.3f, scale %.4f%s", name, static_cast<double>(cal.offset),
      static_cast<double>(cal.scale), ok ? " (saved)" : " - NVS write FAILED");
}

void printLog() {
  const logger::Stats l = logger::stats();
  say("SD logger: %s (%s)", logger::stateName(l.state), logger::detailName(l.detail));
  if (l.file_number != 0) say("  file      /P914/LOG%05lu.LOG", static_cast<unsigned long>(l.file_number));
  say("  frames    %lu logged, %lu dropped", static_cast<unsigned long>(l.frames_logged),
      static_cast<unsigned long>(l.frames_dropped));
  say("  written   %lu bytes since boot, %lu write errors", static_cast<unsigned long>(l.bytes_written),
      static_cast<unsigned long>(l.write_errors));
  say("  card      %lu KiB free, %lu old logs deleted, %lu mount attempts",
      static_cast<unsigned long>(l.free_kib), static_cast<unsigned long>(l.files_deleted),
      static_cast<unsigned long>(l.mounts));
}

void printWifi() {
  const garage_wifi::Status st = garage_wifi::status();
  say("Garage Wi-Fi: %s%s%s", garage::stateName(st.state),
      st.reason != garage::Reason::kNone ? " - " : "",
      st.reason != garage::Reason::kNone ? garage::reasonName(st.reason) : "");
  say("  network   %s%s%s, channel %u", garage_wifi::networkName(st.network),
      st.ssid[0] != '\0' ? " " : "", st.ssid, st.channel);
  if (st.state == garage::State::kOn) {
    say("  address   %s%s, %u device(s), closes in %lu s at most",
        st.ip[0] != '\0' ? "http://" : "(joining)", st.ip, st.devices,
        static_cast<unsigned long>(st.remaining_s));
  }
  say("  passwords Wi-Fi %s, web page %s", st.wifi_password_set ? "set" : "NOT SET",
      st.web_password_set ? "set" : "NOT SET");
  say("  since boot %lu sessions, %lu downloads, %lu wrong web passwords",
      static_cast<unsigned long>(st.sessions), static_cast<unsigned long>(st.downloads),
      static_cast<unsigned long>(st.logins_failed));
  say("  key       %s (a session needs the key off for 5 s)", power_hold::keyOn() ? "on" : "off");
}

void doPower() {
  const power_hold::Status st = power_hold::status();
  say("Power: key %s, %s for %lu s, supply hold %s", st.key_on ? "on" : "off",
      power::stateName(st.state), static_cast<unsigned long>(st.in_state_s),
      st.hold_on ? "on" : "off");
  say("  expander  MCP23008 at 0x%02X %s, %lu errors%s", cfg::kPowerExpanderAddress,
      st.expander_ok ? "answering" : "NOT answering (the supply follows the key)",
      static_cast<unsigned long>(st.expander_errors),
      st.held_at_boot ? ", hold was on at boot" : "");
  say("  key-offs  %lu since boot, last release: %s", static_cast<unsigned long>(st.key_offs),
      power::releaseName(st.last_release));
}

void doWifi(const char* a, const char* b) {
  if (a == nullptr || strcmp(a, "status") == 0) {
    printWifi();
  } else if (strcmp(a, "on") == 0) {
    const bool wokwi = b != nullptr && strcmp(b, "wokwi") == 0;
    if (b != nullptr && !wokwi) {
      say("Usage: wifi on [wokwi]");
      return;
    }
    const char* why = nullptr;
    if (!garage_wifi::request(wokwi ? garage_wifi::Network::kWokwi : garage_wifi::Network::kHotspot,
                              &why)) {
      say("Not started: %s", why != nullptr ? why : "refused");
      return;
    }
    say("Garage Wi-Fi requested (%s). It starts once the engine has been stopped for 5 s%s; "
        "'wifi status' shows why it waits.",
        wokwi ? "Wokwi-GUEST" : "hotspot", cfg::kLiveMode ? " and the key has been off for 5 s" : "");
  } else if (strcmp(a, "off") == 0) {
    garage_wifi::cancel();
    say("Garage Wi-Fi off");
  } else if (strcmp(a, "pass") == 0 && b != nullptr && strcmp(b, "set") == 0) {
    g_expect = SecretInput::kWifiPass;
    say("Type the hotspot password (12-63 characters) and press Enter. It is not shown.");
  } else if (strcmp(a, "webpass") == 0 && b != nullptr && strcmp(b, "set") == 0) {
    g_expect = SecretInput::kWebPass;
    say("Type the web page password (8-63 characters) and press Enter. It is not shown.");
  } else if (strcmp(a, "channel") == 0 && b != nullptr) {
    const long ch = strtol(b, nullptr, 10);
    if (ch < 1 || ch > 13 || !garage_wifi::setChannel(static_cast<uint8_t>(ch))) {
      say("Channel must be 1-13");
      return;
    }
    say("Hotspot channel %ld (used from the next session)", ch);
  } else {
    say("Usage: wifi status | on [wokwi] | off | pass set | webpass set | channel <1-13>");
  }
}

void doOta(const char* a) {
  const ota_update::Status st = ota_update::status();
  if (a == nullptr || strcmp(a, "status") == 0) {
    char build[24];
    ota::formatBuild(st.running.build, build, sizeof(build));
    say("Firmware: %s build %s, running from %s", st.running.name, build, st.partition);
    say("  signing key %s", st.key_built_in ? "built in: signed updates accepted"
                                            : "NOT built in: all updates refused");
    if (st.pending_verify) say("  new firmware: kept after 60 s of running, a reset before that rolls back");
    if (st.rolled_back) say("  an earlier update was rolled back");
    if (st.installed) {
      ota::formatBuild(st.installed_build, build, sizeof(build));
      say("  installed: build %s, starts at the next restart", build);
    }
    if (st.downgrade_allowed) say("  an older build is allowed at the next update");
  } else if (strcmp(a, "allow-downgrade") == 0) {
    ota_update::allowDowngrade();
    say("The next update may install an older or the same build (once).");
  } else {
    say("Usage: ota status | allow-downgrade");
  }
}

// A password line: never echoed or lower-cased; wiped after use.
void takeSecret(char* line, size_t len) {
  const SecretInput what = g_expect;
  g_expect = SecretInput::kNone;
  bool ok = false;
  if (what == SecretInput::kWifiPass) {
    ok = garage_wifi::setWifiPassword(line);
    say(ok ? "Hotspot password saved." : "Not saved: it must be 12-63 printable characters.");
  } else if (what == SecretInput::kWebPass) {
    ok = garage_wifi::setWebPassword(line);
    say(ok ? "Web password saved (only a salted hash is kept)."
           : "Not saved: it must be 8-63 printable characters.");
  }
  auth::wipe(line, len);
}

void execute(char* line) {
  for (char* p = line; *p != '\0'; ++p) *p = static_cast<char>(tolower(static_cast<unsigned char>(*p)));
  char* save = nullptr;
  const char* cmd = strtok_r(line, " \t", &save);
  if (cmd == nullptr) return;
  const char* a1 = strtok_r(nullptr, " \t", &save);
  const char* a2 = strtok_r(nullptr, " \t", &save);
  const char* a3 = strtok_r(nullptr, " \t", &save);
  if (strcmp(cmd, "help") == 0 || strcmp(cmd, "?") == 0) {
    printHelp();
  } else if (strcmp(cmd, "sensors") == 0) {
    printSensors();
  } else if (strcmp(cmd, "install") == 0) {
    doInstall(a1, a2);
  } else if (strcmp(cmd, "sender") == 0) {
    doSender(a1, a2, a3, strtok_r(nullptr, " \t", &save));
  } else if (strcmp(cmd, "cal") == 0) {
    doCal(a1, a2, a3);
  } else if (strcmp(cmd, "air") == 0) {
    printAir();
  } else if (strcmp(cmd, "ina") == 0) {
    printIna();
  } else if (strcmp(cmd, "fuel") == 0) {
    doFuel(a1, a2, a3);
  } else if (strcmp(cmd, "log") == 0) {
    printLog();
  } else if (strcmp(cmd, "dash") == 0) {
    doDash(a1, a2, a3, strtok_r(nullptr, " \t", &save));
  } else if (strcmp(cmd, "wifi") == 0) {
    doWifi(a1, a2);
  } else if (strcmp(cmd, "power") == 0) {
    doPower();
  } else if (strcmp(cmd, "ota") == 0) {
    doOta(a1);
  } else {
    say("Unknown command '%s'. Type 'help'.", cmd);
  }
}

}  // namespace

void begin(AnalogSensor* const* analog, size_t analog_count, ThermocoupleSensor* const* thermo,
           size_t thermo_count, ResistiveSensor* resistive, AirSensor* air, SupplySensor* feed) {
  g_sensors = analog;
  g_count = analog_count;
  g_thermo = thermo;
  g_thermo_count = thermo_count;
  g_resistive = resistive;
  g_air = air;
  g_feed = feed;
}

void task(void*) {
  if (esp_task_wdt_add(nullptr) != ESP_OK) say("WARNING: console task not on the watchdog");
  char line[cfg::kConsoleInputMax] = {};
  size_t len = 0;
  bool overflow = false;
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(cfg::kConsolePeriodMs);
  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    esp_task_wdt_reset();
    // CAN commands are carried out here too: this task is the only writer
    // of the NVS settings.
    can_commands::service(esp_timer_get_time());
    while (Serial.available() > 0) {
      const int c = Serial.read();
      if (c < 0) break;
      if (c == '\r' || c == '\n') {
        if (overflow && g_expect != SecretInput::kNone) {
          g_expect = SecretInput::kNone;
          auth::wipe(line, sizeof(line));
          say("Not saved: too long.");
        } else if (overflow) {
          say("Line too long (max %u characters)", static_cast<unsigned>(sizeof(line) - 1));
        } else if (len > 0 && g_expect != SecretInput::kNone) {
          line[len] = '\0';
          takeSecret(line, sizeof(line));
        } else if (len > 0) {
          line[len] = '\0';
          say("> %s", line);
          execute(line);
        }
        len = 0;
        overflow = false;
      } else if (len < sizeof(line) - 1) {
        line[len++] = static_cast<char>(c);
      } else {
        overflow = true;
      }
    }
  }
}

}  // namespace console
