#include "console.h"

#include <Arduino.h>
#include <ctype.h>
#include <esp_task_wdt.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <p914_can.h>

#include "config.h"
#include "settings.h"
#include "sensors/analog_sensor.h"

namespace console {
namespace {

AnalogSensor* const* g_sensors = nullptr;
size_t g_count = 0;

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

// p914::sensor_channel bit for a name, or -1.
int channelOf(const char* name) {
  if (strcmp(name, "rpm") == 0) return p914::sensor_channel::kRpm;
  const AnalogSensor* s = findAnalog(name);
  return s != nullptr ? s->def().can_channel : -1;
}

void printHelp() {
  say("Commands:");
  say("  sensors                      list every sensor channel");
  say("  install <name|all> on|off    switch a sensor channel on or off (saved)");
  say("  cal <name> <offset> <scale>  value = curve x scale + offset (saved)");
  say("  cal <name> reset             offset 0, scale 1");
  say("Names: rpm supply tps map oil fuel afr batt");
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
    say("all: %s%s", on ? "installed" : "not installed", ok ? " (saved)" : " - NVS write FAILED");
    return;
  }
  const int ch = channelOf(name);
  if (ch < 0) {
    say("Unknown sensor '%s'. Names: rpm supply tps map oil fuel afr batt", name);
    return;
  }
  const bool ok = settings::setInstalled(static_cast<uint8_t>(ch), on);
  say("%s: %s%s", name, on ? "installed" : "not installed", ok ? " (saved)" : " - NVS write FAILED");
  if (ok && (ch == p914::sensor_channel::kBattery || ch == p914::sensor_channel::kSensorSupply)) {
    say("%s: the boot check %s this supply from the next boot", name, on ? "tests" : "skips");
  }
}

bool parseFloat(const char* s, float& out) {
  if (s == nullptr) return false;
  char* end = nullptr;
  out = strtof(s, &end);
  return end != s && *end == '\0';
}

void doCal(const char* name, const char* a, const char* b) {
  AnalogSensor* s = name != nullptr ? findAnalog(name) : nullptr;
  if (s == nullptr) {
    say("Usage: cal <supply|tps|map|oil|fuel|afr|batt> <offset> <scale> | reset");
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
  } else if (strcmp(cmd, "cal") == 0) {
    doCal(a1, a2, a3);
  } else {
    say("Unknown command '%s'. Type 'help'.", cmd);
  }
}

}  // namespace

void begin(AnalogSensor* const* sensors, size_t count) {
  g_sensors = sensors;
  g_count = count;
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
    while (Serial.available() > 0) {
      const int c = Serial.read();
      if (c < 0) break;
      if (c == '\r' || c == '\n') {
        if (overflow) {
          say("Line too long (max %u characters)", static_cast<unsigned>(sizeof(line) - 1));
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
