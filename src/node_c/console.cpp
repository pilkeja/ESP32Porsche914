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
#include "remote_task.h"
#include "shift_light_task.h"

namespace console {

namespace {

char g_line[cfg::kConsoleLineMax + 1] = {};
size_t g_len = 0;
bool g_overflow = false;
bool g_expect_code = false;  // next line is the button tap code
bool g_expect_pass = false;  // next line is the SMS passphrase
bool g_expect_number = false;
remote_task::Request g_remote;  // too big for the stack

void send(const immobilizer_task::Request& r) {
  if (!immobilizer_task::request(r)) Serial.println("[CONSOLE] busy, try again");
}

void sendCommand(immob::Command c) {
  immobilizer_task::Request r;
  r.kind = immobilizer_task::RequestKind::kCommand;
  r.command = c;
  send(r);
}

void sendRemote(remote_task::RequestKind kind) {
  g_remote.kind = kind;
  if (!remote_task::request(g_remote)) Serial.println("[CONSOLE] remote side busy, try again");
  auth::wipe(&g_remote, sizeof(g_remote));
}

void setPassphrase(const char* line) {
  char pass[sms::kTextCap];
  const size_t len = sms::normalizePassphrase(line, pass, sizeof(pass));
  if (len < sms::kPassphraseMin || len > cfg::kPassphraseMax) {
    Serial.printf("[CONSOLE] not changed: use %u to %u characters\r\n",
                  static_cast<unsigned>(sms::kPassphraseMin),
                  static_cast<unsigned>(cfg::kPassphraseMax));
  } else {
    uint8_t salt[auth::kSaltLen];
    esp_fill_random(salt, sizeof(salt));
    g_remote.record = auth::makeRecord(salt, pass, len);
    sendRemote(remote_task::RequestKind::kSetPassphrase);
  }
  auth::wipe(pass, sizeof(pass));
}

void addNumber(const char* line) {
  if (!sms::normalizeNumber(line, g_remote.number)) {
    Serial.println("[CONSOLE] not added: type it as +, country code, number");
    return;
  }
  sendRemote(remote_task::RequestKind::kAddNumber);
}

// `sms <number> <text>`: play an incoming message through the real checks.
void simulateSms(const char* args) {
  while (*args == ' ') ++args;
  const char* space = strchr(args, ' ');
  if (space == nullptr || static_cast<size_t>(space - args) >= sizeof(g_remote.number)) {
    Serial.println("[CONSOLE] use: sms <number> <text>   (no spaces in the number)");
    return;
  }
  memcpy(g_remote.number, args, static_cast<size_t>(space - args));
  g_remote.number[space - args] = '\0';
  strlcpy(g_remote.text, space + 1, sizeof(g_remote.text));
  sendRemote(remote_task::RequestKind::kSimSms);
}

void printHelp() {
  Serial.println("[CONSOLE] commands:");
  Serial.println("  immob status | arm | disarm | kill | release | clear");
  Serial.println("  button set    - set the hidden button tap code (asked on the next line)");
  Serial.println("  button clear  - remove the tap code");
  Serial.println("  leds test     - one sweep on the shift light strip");
  Serial.println("  secret set | clear             - the SMS passphrase (asked on the next line)");
  Serial.println("  phone add | list | clear       - numbers allowed to text (up to 3)");
  Serial.println("  sms <number> <text>            - pretend that text arrived; reply is printed");
  Serial.println("  gps fix | last                 - take a position now / show the saved one");
  Serial.println("  modem status");
  Serial.println("  power                          - car power, cell, tracking and the recent log");
  Serial.println("  power test on | off            - short timers for the bench, until a restart");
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
  if (g_expect_pass) {
    g_expect_pass = false;
    setPassphrase(line);
    return;
  }
  if (g_expect_number) {
    g_expect_number = false;
    addNumber(line);
    return;
  }
  if (strncasecmp(line, "sms ", 4) == 0) {
    simulateSms(line + 4);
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
  if (strcasecmp(a, "power") == 0) {
    const char* c = b != nullptr ? strtok_r(nullptr, " \t", &save) : nullptr;
    if (b == nullptr) {
      sendRemote(remote_task::RequestKind::kPower);
      return;
    }
    if (strcasecmp(b, "test") == 0 && c != nullptr) {
      if (strcasecmp(c, "on") == 0) {
        sendRemote(remote_task::RequestKind::kPowerTestOn);
        return;
      }
      if (strcasecmp(c, "off") == 0) {
        sendRemote(remote_task::RequestKind::kPowerTestOff);
        return;
      }
    }
  }
  if (b != nullptr) {
    static constexpr struct {
      const char* first;
      const char* second;
      remote_task::RequestKind kind;
    } kRemote[] = {{"secret", "clear", remote_task::RequestKind::kClearPassphrase},
                   {"phone", "list", remote_task::RequestKind::kListNumbers},
                   {"phone", "clear", remote_task::RequestKind::kClearNumbers},
                   {"gps", "fix", remote_task::RequestKind::kGpsFix},
                   {"gps", "last", remote_task::RequestKind::kGpsLast},
                   {"modem", "status", remote_task::RequestKind::kStatus}};
    for (const auto& c : kRemote) {
      if (strcasecmp(a, c.first) == 0 && strcasecmp(b, c.second) == 0) {
        sendRemote(c.kind);
        return;
      }
    }
    if (strcasecmp(a, "secret") == 0 && strcasecmp(b, "set") == 0) {
      g_expect_pass = true;
      Serial.println("[CONSOLE] type the passphrase and press Enter. Only its salted hash is kept.");
      return;
    }
    if (strcasecmp(a, "phone") == 0 && strcasecmp(b, "add") == 0) {
      g_expect_number = true;
      Serial.println("[CONSOLE] type the number (+ country code ...) and press Enter.");
      return;
    }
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
          g_expect_pass = false;
          g_expect_number = false;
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
