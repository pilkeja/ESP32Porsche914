#include "console.h"

#include <Arduino.h>
#include <esp_random.h>
#include <esp_task_wdt.h>
#include <string.h>
#include <strings.h>

#include <auth.h>
#include <immobilizer.h>

#include "config.h"
#include "immobilizer_task.h"
#include "shift_light_task.h"

namespace console {

namespace {

char g_line[cfg::kConsoleLineMax + 1] = {};
size_t g_len = 0;
bool g_overflow = false;
bool g_expect_code = false;  // next line is the button tap code

void send(const immobilizer_task::Request& r) {
  if (!immobilizer_task::request(r)) Serial.println("[CONSOLE] busy, try again");
}

void sendCommand(immob::Command c) {
  immobilizer_task::Request r;
  r.kind = immobilizer_task::RequestKind::kCommand;
  r.command = c;
  send(r);
}

void printHelp() {
  Serial.println("[CONSOLE] commands:");
  Serial.println("  immob status | arm | disarm | kill | release | clear");
  Serial.println("  button set    - set the hidden button tap code (asked on the next line)");
  Serial.println("  button clear  - remove the tap code");
  Serial.println("  leds test     - one sweep on the shift light strip");
}

void setButtonCode(char* code) {
  if (!immob::validTapCode(code, cfg::kTapCodeDigits)) {
    Serial.printf("[CONSOLE] not changed: the code must be %u digits, each 1-9\r\n",
                  cfg::kTapCodeDigits);
    return;
  }
  uint8_t salt[auth::kSaltLen];
  esp_fill_random(salt, sizeof(salt));
  immobilizer_task::Request r;
  r.kind = immobilizer_task::RequestKind::kSetButtonCode;
  r.record = auth::makeRecord(salt, code, strlen(code));
  send(r);
  auth::wipe(&r, sizeof(r));
}

void handleLine(char* line) {
  if (g_expect_code) {
    g_expect_code = false;
    setButtonCode(line);
    return;
  }
  char* save = nullptr;
  const char* a = strtok_r(line, " \t", &save);
  const char* b = strtok_r(nullptr, " \t", &save);
  if (a == nullptr) return;
  if (strcasecmp(a, "help") == 0) {
    printHelp();
    return;
  }
  if (strcasecmp(a, "leds") == 0 && b != nullptr && strcasecmp(b, "test") == 0) {
    Serial.println(shift_light_task::test() ? "[CONSOLE] shift light sweep"
                                            : "[CONSOLE] the shift light is not running");
    return;
  }
  if (strcasecmp(a, "immob") == 0 && b != nullptr) {
    if (strcasecmp(b, "status") == 0) {
      immobilizer_task::Request r;
      r.kind = immobilizer_task::RequestKind::kStatus;
      send(r);
      return;
    }
    static constexpr struct {
      const char* word;
      immob::Command cmd;
    } kCommands[] = {{"arm", immob::Command::kArm},         {"disarm", immob::Command::kDisarm},
                     {"kill", immob::Command::kKill},       {"release", immob::Command::kRelease},
                     {"clear", immob::Command::kClearFault}};
    for (const auto& c : kCommands) {
      if (strcasecmp(b, c.word) == 0) {
        sendCommand(c.cmd);
        return;
      }
    }
  }
  if (strcasecmp(a, "button") == 0 && b != nullptr) {
    if (strcasecmp(b, "set") == 0) {
      g_expect_code = true;
      Serial.printf("[CONSOLE] type the %u-digit tap code (digits 1-9) and press Enter. "
                    "It is not shown or stored, only its salted hash.\r\n",
                    cfg::kTapCodeDigits);
      return;
    }
    if (strcasecmp(b, "clear") == 0) {
      immobilizer_task::Request r;
      r.kind = immobilizer_task::RequestKind::kClearButtonCode;
      send(r);
      return;
    }
  }
  Serial.println("[CONSOLE] unknown command; type 'help'");
}

void consoleTask(void*) {
  if (esp_task_wdt_add(nullptr) != ESP_OK) {
    Serial.println("WARNING: task 'console' could not subscribe to the watchdog");
  }
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(cfg::kConsoleTaskPeriodMs);
  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    esp_task_wdt_reset();
    while (Serial.available() > 0) {
      const int c = Serial.read();
      if (c < 0) break;
      if (c == '\r' || c == '\n') {
        if (g_overflow) {
          Serial.println("[CONSOLE] line too long, ignored");
          g_expect_code = false;
        } else if (g_len > 0) {
          g_line[g_len] = '\0';
          handleLine(g_line);
        }
        auth::wipe(g_line, sizeof(g_line));  // may have held the tap code
        g_len = 0;
        g_overflow = false;
        continue;
      }
      if (g_len < cfg::kConsoleLineMax) {
        g_line[g_len++] = static_cast<char>(c);
      } else {
        g_overflow = true;
      }
    }
  }
}

}  // namespace

bool begin() {
  return xTaskCreatePinnedToCore(consoleTask, "console", cfg::kConsoleTaskStack, nullptr,
                                 cfg::kConsoleTaskPrio, nullptr, ARDUINO_RUNNING_CORE) == pdPASS;
}

}  // namespace console
