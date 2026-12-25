#include "knock_console.h"

#include <Arduino.h>
#include <esp_task_wdt.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <tpic8101.h>

#include "../node_a/config.h"
#include "../node_update/node_update.h"
#include "knock_sensor.h"
#include "knock_settings.h"

namespace knock_console {
namespace {

const KnockSensor* g_sensor = nullptr;

// One write per line (CR LF) so lines from other tasks cannot interleave.
void say(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void say(const char* fmt, ...) {
  char buf[cfg::kConsoleLineMax];
  va_list args;
  va_start(args, fmt);
  const int n = vsnprintf(buf, sizeof(buf) - 2, fmt, args);
  va_end(args);
  if (n < 0) return;
  size_t len = static_cast<size_t>(n) < sizeof(buf) - 2 ? static_cast<size_t>(n) : sizeof(buf) - 3;
  buf[len++] = '\r';
  buf[len++] = '\n';
  Serial.write(reinterpret_cast<const uint8_t*>(buf), len);
}

const char* bankStateWord(p914::SignalState s) {
  switch (s) {
    case p914::SignalState::kOk:
      return "ok";
    case p914::SignalState::kStale:
      return "waiting";
    case p914::SignalState::kFault:
      return "FAULT";
    case p914::SignalState::kNotFitted:
      return "not fitted";
  }
  return "?";
}

const char* levelName(p914::KnockLevel l) {
  switch (l) {
    case p914::KnockLevel::kNone:
      return "none";
    case p914::KnockLevel::kKnock:
      return "KNOCK";
    case p914::KnockLevel::kHeavy:
      return "HEAVY KNOCK";
    case p914::KnockLevel::kUnknown:
      break;
  }
  return "n/a";
}

void printSettings(const knock::Settings& s) {
  say("Settings: bank1 %s, bank2 %s | window %.0f-%.0f deg after the spark | filter %.2f kHz | "
      "gain %.3f | threshold %.1fx | %.0f-%.0f rpm",
      s.installed[0] ? "fitted" : "off", s.installed[1] ? "fitted" : "off",
      static_cast<double>(s.window_start_deg), static_cast<double>(s.window_end_deg),
      static_cast<double>(tpic8101::kBandHz[tpic8101::bandIndexForHz(s.band_hz)]) / 1000.0,
      static_cast<double>(tpic8101::kGainX1000[tpic8101::gainIndexFor(s.gain)]) / 1000.0,
      static_cast<double>(s.threshold_ratio), static_cast<double>(s.min_rpm),
      static_cast<double>(s.max_rpm));
}

void printStatus() {
  const KnockSensor::Snapshot k = g_sensor->peek();
  say("Knock: level %s | rpm %.0f (%s) | chip %s | windows %lu, missed %lu, spi errors %lu, "
      "ignition glitches %lu",
      levelName(k.level), static_cast<double>(k.rpm), k.monitoring ? "monitoring" : "not monitoring",
      k.chip_ok ? "ok" : "NOT ANSWERING", static_cast<unsigned long>(k.windows),
      static_cast<unsigned long>(k.missed), static_cast<unsigned long>(k.spi_errors),
      static_cast<unsigned long>(k.glitches));
  for (uint8_t b = 0; b < knock::kBanks; ++b) {
    const knock::BankStatus& bs = k.bank[b];
    say("  bank%u (cyl %s): %s%s%s | background %.0f | last reading %u | knock events %u",
        b + 1, b == 0 ? "1-2" : "3-4", bankStateWord(bs.state), bs.learning ? ", learning" : "",
        bs.no_signal ? ", NO SIGNAL (sensor or wire?)" : "", static_cast<double>(bs.background),
        k.last_raw[b], k.events[b]);
  }
  printSettings(knock_settings::current());
}

void help() {
  say("Commands: knock | install <1|2> <on|off> | window <start> <end> | filter <kHz> | "
      "bore <mm> | gain <g> | threshold <ratio> | rpm <min> <max> | defaults");
  say("Updates through Node A: wifi status | wifi pass set | ota status | ota allow-downgrade");
}

bool parseFloat(const char* tok, float& out) {
  if (tok == nullptr) return false;
  char* end = nullptr;
  out = strtof(tok, &end);
  return end != tok && *end == '\0';
}

void store(const knock::Settings& s) {
  const char* why = nullptr;
  if (knock_settings::apply(s, &why)) {
    say("Saved.");
    printSettings(s);
  } else {
    say("Not changed: %s", why != nullptr ? why : "invalid");
  }
}

void execute(char* line) {
  char* save = nullptr;
  const char* cmd = strtok_r(line, " \t", &save);
  const char* a = strtok_r(nullptr, " \t", &save);
  const char* b = strtok_r(nullptr, " \t", &save);
  if (cmd == nullptr) return;
  knock::Settings s = knock_settings::current();
  float x = 0.0f;
  float y = 0.0f;

  if (strcmp(cmd, "help") == 0) {
    help();
  } else if (strcmp(cmd, "knock") == 0) {
    printStatus();
  } else if (strcmp(cmd, "install") == 0) {
    const bool on = b != nullptr && strcmp(b, "on") == 0;
    const bool off = b != nullptr && strcmp(b, "off") == 0;
    if (a == nullptr || (strcmp(a, "1") != 0 && strcmp(a, "2") != 0) || (!on && !off)) {
      say("Usage: install <1|2> <on|off>");
      return;
    }
    s.installed[a[0] - '1'] = on;
    store(s);
  } else if (strcmp(cmd, "window") == 0) {
    if (!parseFloat(a, x) || !parseFloat(b, y)) {
      say("Usage: window <start deg> <end deg>, e.g. window 20 80");
      return;
    }
    s.window_start_deg = x;
    s.window_end_deg = y;
    store(s);
  } else if (strcmp(cmd, "filter") == 0) {
    if (!parseFloat(a, x)) {
      say("Usage: filter <kHz>, e.g. filter 5.48");
      return;
    }
    s.band_hz = x * 1000.0f;
    store(s);
  } else if (strcmp(cmd, "bore") == 0) {
    if (!parseFloat(a, x) || x < 50.0f || x > 150.0f) {
      say("Usage: bore <mm>, 50-150, e.g. bore 103");
      return;
    }
    s.band_hz = tpic8101::knockFrequencyHz(x);
    say("Bore %.1f mm: knock rings at about %.2f kHz", static_cast<double>(x),
        static_cast<double>(s.band_hz) / 1000.0);
    store(s);
  } else if (strcmp(cmd, "gain") == 0) {
    if (!parseFloat(a, x)) {
      say("Usage: gain <0.111-2.0>");
      return;
    }
    s.gain = x;
    store(s);
  } else if (strcmp(cmd, "threshold") == 0) {
    if (!parseFloat(a, x)) {
      say("Usage: threshold <ratio>, e.g. threshold 2.0");
      return;
    }
    s.threshold_ratio = x;
    store(s);
  } else if (strcmp(cmd, "rpm") == 0) {
    if (!parseFloat(a, x) || !parseFloat(b, y)) {
      say("Usage: rpm <min> <max>, e.g. rpm 1500 7000");
      return;
    }
    s.min_rpm = x;
    s.max_rpm = y;
    store(s);
  } else if (strcmp(cmd, "defaults") == 0) {
    store(knock_settings::defaults());
  } else {
    say("Unknown command '%s'.", cmd);
    help();
  }
}

}  // namespace

void begin(const KnockSensor* sensor) { g_sensor = sensor; }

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
        } else if (len > 0 && g_sensor != nullptr) {
          line[len] = '\0';
          if (!node_update::expectsSecret()) say("> %s", line);
          if (!node_update::consoleLine(line, sizeof(line))) execute(line);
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

}  // namespace knock_console
