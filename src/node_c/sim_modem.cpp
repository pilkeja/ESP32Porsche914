#include "sim_modem.h"

#include <Arduino.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <string.h>

#include "config.h"
#include "pins.h"
#include "pmu.h"

namespace sim_modem {

namespace {

HardwareSerial& g_port = Serial1;
char g_line[cfg::kModemLineMax + 1];
size_t g_len = 0;

uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }
bool before(uint32_t deadline) { return static_cast<int32_t>(deadline - nowMs()) > 0; }

void wait(uint32_t ms) {
  const uint32_t end = nowMs() + ms;
  do {
    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(cfg::kModemPollMs));
  } while (before(end));
}

// The next non-empty line into g_line, or false at the deadline. With
// `prompt`, a ">" also ends the wait.
bool readLine(uint32_t deadline, bool prompt = false) {
  g_len = 0;
  for (;;) {
    while (g_port.available() > 0) {
      const int c = g_port.read();
      if (c < 0) break;
      if (prompt && c == '>' && g_len == 0) {
        g_line[0] = '>';
        g_line[1] = '\0';
        return true;
      }
      if (c == '\n') {
        if (g_len == 0) continue;
        g_line[g_len] = '\0';
        return true;
      }
      if (c != '\r' && g_len < cfg::kModemLineMax) g_line[g_len++] = static_cast<char>(c);
    }
    if (!before(deadline)) return false;
    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(cfg::kModemPollMs));
  }
}

enum class Final : uint8_t { kNone, kOk, kError };
Final finalOf(const char* line) {
  if (strcmp(line, "OK") == 0) return Final::kOk;
  if (strcmp(line, "ERROR") == 0 || strncmp(line, "+CME ERROR", 10) == 0 ||
      strncmp(line, "+CMS ERROR", 10) == 0) {
    return Final::kError;
  }
  return Final::kNone;
}

using LineFn = void (*)(const char* line, void* ctx);

bool finish(uint32_t deadline, LineFn fn, void* ctx) {
  while (readLine(deadline)) {
    const Final f = finalOf(g_line);
    if (f != Final::kNone) return f == Final::kOk;
    if (fn != nullptr) fn(g_line, ctx);
  }
  return false;
}

void flushInput() {
  while (g_port.available() > 0) g_port.read();
}

bool command(const char* cmd, uint32_t timeout_ms = cfg::kModemCmdTimeoutMs, LineFn fn = nullptr,
             void* ctx = nullptr) {
  flushInput();
  g_port.print(cmd);
  g_port.print('\r');
  return finish(nowMs() + timeout_ms, fn, ctx);
}

bool radioOn() {
  for (int i = 0; i < cfg::kRadioOnTries; ++i) {
    if (i > 0) wait(cfg::kModemAtRetryMs);
    if (command("AT+CFUN=1", cfg::kModemRadioTimeoutMs)) return true;
  }
  Serial.println("[MODEM] the radio did not switch on");
  return false;
}

// The modem keeps its state through an ESP32 reset, so a reset during a fix
// leaves the GNSS on and the radio off. Done before the SIM is looked at,
// which may not answer with the radio off.
bool leaveGnssMode() {
  command("AT+CGNSPWR=0");  // an error only means it was off already
  pmu::gnssAntenna(false);
  return radioOn();
}

}  // namespace

void begin() {
  g_port.setRxBufferSize(cfg::kModemRxBuffer);
  g_port.begin(cfg::kModemBaud, SERIAL_8N1, pins::kModemRx, pins::kModemTx);
  pinMode(pins::kModemPwrKey, OUTPUT);
  digitalWrite(pins::kModemPwrKey, LOW);
}

bool alive() { return command("AT"); }

bool powerOn() {
  if (!pmu::modemPowerOn()) return false;
  wait(cfg::kModemRailSettleMs);
  // The power chip keeps the modem running through an ESP32 reset, and the
  // key toggles it: only pulse a modem that does not answer.
  if (!alive() && !alive()) {
    digitalWrite(pins::kModemPwrKey, LOW);
    wait(cfg::kModemPwrKeyLowMs);
    digitalWrite(pins::kModemPwrKey, HIGH);
    wait(cfg::kModemPwrKeyPulseMs);
    digitalWrite(pins::kModemPwrKey, LOW);
  }
  const uint32_t deadline = nowMs() + cfg::kModemAtTimeoutMs;
  while (before(deadline)) {
    if (alive()) return command("ATE0") && leaveGnssMode();
    wait(cfg::kModemAtRetryMs);
  }
  return false;
}

void powerOff() {
  flushInput();
  g_port.print("AT+CPOWD=1\r");
  const uint32_t deadline = nowMs() + cfg::kModemPowerDownTimeoutMs;
  while (readLine(deadline)) {
    if (strstr(g_line, "NORMAL POWER DOWN") != nullptr || finalOf(g_line) == Final::kError) break;
  }
  pmu::modemPowerOff();
}

bool simReady() {
  bool ready = false;
  command("AT+CPIN?", cfg::kModemCmdTimeoutMs,
          [](const char* l, void* c) {
            if (modem::parseSimReady(l)) *static_cast<bool*>(c) = true;
          },
          &ready);
  return ready;
}

bool configure() {
  bool ok = command("AT+CMGF=1");
  ok = command("AT+CSCS=\"IRA\"") && ok;
  ok = command("AT+CNMI=0,0,0,0") && ok;  // no unsolicited lines: we poll
  ok = command("AT+CNMP=38") && ok;       // LTE only
  ok = command("AT+CMNB=1") && ok;        // LTE-M (Cat-M1)
  return ok;
}

int signalQuality() {
  int q = -1;
  command("AT+CSQ", cfg::kModemCmdTimeoutMs,
          [](const char* l, void* c) {
            const int v = modem::parseCsq(l);
            if (v >= 0) *static_cast<int*>(c) = v;
          },
          &q);
  return q;
}

bool registered() {
  bool reg = false;
  command("AT+CEREG?", cfg::kModemCmdTimeoutMs,
          [](const char* l, void* c) {
            if (modem::parseCeregRegistered(l)) *static_cast<bool*>(c) = true;
          },
          &reg);
  return reg;
}

bool sendSms(const char* number, const char* text) {
  flushInput();
  g_port.print("AT+CMGS=\"");
  g_port.print(number);
  g_port.print("\"\r");
  const uint32_t deadline = nowMs() + cfg::kModemCmdTimeoutMs;
  while (readLine(deadline, true)) {
    if (g_line[0] == '>') {
      g_port.print(text);
      g_port.write(0x1A);  // Ctrl-Z: send
      return finish(nowMs() + cfg::kModemSendTimeoutMs, nullptr, nullptr);
    }
    if (finalOf(g_line) == Final::kError) return false;
  }
  g_port.write(0x1B);  // Esc: give up
  return false;
}

int listSms(int* indexes, int max) {
  struct Ctx {
    int* out;
    int max;
    int n;
  } ctx{indexes, max, 0};
  // Mode 1 would keep them unread; they are deleted after reading anyway.
  command("AT+CMGL=\"ALL\"", cfg::kModemListTimeoutMs,
          [](const char* l, void* c) {
            Ctx& x = *static_cast<Ctx*>(c);
            const int i = modem::parseCmglIndex(l);
            if (i >= 0 && x.n < x.max) x.out[x.n++] = i;
          },
          &ctx);
  return ctx.n;
}

bool readSms(int index, char (&from)[sms::kNumberCap], char (&text)[sms::kTextCap]) {
  // The sender comes only from the first line of the answer, so nothing a
  // message says can pass itself off as another number.
  struct Ctx {
    char* from;
    char* text;
    int lines;
    bool header;
  } ctx{from, text, 0, false};
  from[0] = '\0';
  text[0] = '\0';
  char cmd[24];
  snprintf(cmd, sizeof(cmd), "AT+CMGR=%d", index);
  const bool ok = command(cmd, cfg::kModemCmdTimeoutMs,
                          [](const char* l, void* c) {
                            Ctx& x = *static_cast<Ctx*>(c);
                            if (x.lines == 0) {
                              x.header = modem::parseCmgrSender(l, x.from, sms::kNumberCap);
                            } else if (x.lines == 1) {
                              strlcpy(x.text, l, sms::kTextCap);
                            }
                            ++x.lines;
                          },
                          &ctx);
  memset(g_line, 0, sizeof(g_line));
  return ok && ctx.header;
}

void deleteSms(int index) {
  char cmd[24];
  snprintf(cmd, sizeof(cmd), "AT+CMGD=%d", index);
  command(cmd);
}

FixResult gnssFix(uint32_t timeout_ms, bool (*abort)(), modem::Position& out) {
  if (!alive()) return FixResult::kNoModem;
  command("AT+CFUN=0", cfg::kModemRadioTimeoutMs);
  pmu::gnssAntenna(true);
  FixResult result = FixResult::kNoFix;
  if (command("AT+CGNSPWR=1")) {
    const uint32_t deadline = nowMs() + timeout_ms;
    modem::Position pos;
    while (before(deadline)) {
      command("AT+CGNSINF", cfg::kModemCmdTimeoutMs,
              [](const char* l, void* c) {
                modem::parseCgnsinf(l, *static_cast<modem::Position*>(c));
              },
              &pos);
      if (pos.valid) {
        out = pos;
        result = FixResult::kFix;
        break;
      }
      if (abort != nullptr && abort()) {
        result = FixResult::kAborted;
        break;
      }
      wait(cfg::kGnssPollMs);
    }
    command("AT+CGNSPWR=0");
  }
  pmu::gnssAntenna(false);
  radioOn();
  return result;
}

}  // namespace sim_modem
