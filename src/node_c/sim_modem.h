// sim_modem.h - AT command driver for the board's SIM7080G (docs/node_c.md
// "Modem and texting"). Command formats: SIMCom "SIM7080 Series AT Command
// Manual" V1.02. Only the remote task calls it, so it has no lock of its own.
//
// Every wait feeds the task watchdog. Nothing sent or received is printed: a
// text message can hold the passphrase.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <modem.h>
#include <sms_gate.h>

namespace sim_modem {

// Set up UART1. Call once from setup().
void begin();

// True if "AT" is answered.
bool alive();
// Rails on and, if the modem does not already answer, one power key pulse.
bool powerOn();
// Asks the modem to leave the network and switch off, then cuts its supplies.
void powerOff();

bool simReady();
// Text mode, plain character set, LTE-M only. Needs a SIM.
bool configure();
int signalQuality();  // 0-31, -1 unknown
bool registered();

bool sendSms(const char* number, const char* text);

// The storage indexes of the messages waiting. Returns how many (up to `max`).
int listSms(int* indexes, int max);
// Sender and first line of one message.
bool readSms(int index, char (&from)[sms::kNumberCap], char (&text)[sms::kTextCap]);
void deleteSms(int index);

enum class FixResult : uint8_t { kFix, kNoFix, kAborted, kNoModem };
// Switch the cellular radio off (the SIM7080G cannot use both at once), wait
// for a GNSS fix, then switch the radio back on. `abort` is asked about once
// a second.
FixResult gnssFix(uint32_t timeout_ms, bool (*abort)(), modem::Position& out);

}  // namespace sim_modem
