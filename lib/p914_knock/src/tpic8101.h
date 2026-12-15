// tpic8101.h - TPIC8101 knock sensor interface: SPI command bytes, the chip's
// setting tables and the integrator read-back, as pure code.
//
// The TPIC8101 (Texas Instruments) takes two piezo knock sensors, filters the
// selected one with a programmable band-pass, rectifies it and integrates it
// while its INT/HOLD pin is high. After the window closes the 10-bit
// integrator result is read over SPI (advanced mode). Values from the TI data
// sheet (SLIS110C).
//
// No Arduino or ESP-IDF headers: built and unit tested on the native platform.
// The driver is src/node_e/knock_sensor.*.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace tpic8101 {

// ---------------------------------------------------------------------------
// Setting tables, index = the value sent in the command
// ---------------------------------------------------------------------------
constexpr size_t kBandCount = 64;
constexpr size_t kGainCount = 64;
constexpr size_t kIntegratorCount = 32;

// Band-pass centre frequency in Hz (index 0 = 1.22 kHz ... 63 = 19.98 kHz).
extern const uint16_t kBandHz[kBandCount];
// Gain x1000 (index 0 = 2.000 ... 14 = 1.000 ... 63 = 0.111).
extern const uint16_t kGainX1000[kGainCount];
// Integrator time constant in microseconds (index 0 = 40 us ... 31 = 600 us).
extern const uint16_t kIntegratorUs[kIntegratorCount];

// Nearest table index for a value (ties go to the lower index).
uint8_t bandIndexForHz(float hz);
uint8_t gainIndexFor(float gain);
uint8_t integratorIndexForUs(float us);

// ---------------------------------------------------------------------------
// Commands (one byte each, CS low around every byte, SPI mode 1, MSB first)
// ---------------------------------------------------------------------------
constexpr uint8_t kAdvancedMode = 0x71;       // enter advanced mode (digital read-back)
constexpr uint8_t kAdvancedModeReply = 0x8E;  // the chip answers the inverted byte

constexpr uint8_t bandPass(uint8_t index) { return static_cast<uint8_t>(index & 0x3F); }
constexpr uint8_t gain(uint8_t index) { return static_cast<uint8_t>(0x80 | (index & 0x3F)); }
constexpr uint8_t integrator(uint8_t index) {
  return static_cast<uint8_t>(0xC0 | (index & 0x1F));
}
constexpr uint8_t channel(uint8_t ch) { return static_cast<uint8_t>(0xE0 | (ch & 0x01)); }
// Prescaler for the chip's clock input, SDO left active.
constexpr uint8_t prescaler(uint8_t code) {
  return static_cast<uint8_t>(0x40 | ((code & 0x0F) << 1));
}

// Prescaler code for a clock frequency: 4, 5, 6, 8, 10, 12, 16, 20 or 24 MHz
// give codes 0-8; any other frequency gives -1 (not supported).
int prescalerCode(uint32_t clock_hz);

// ---------------------------------------------------------------------------
// Integrator read-back (advanced mode)
// ---------------------------------------------------------------------------
// The read is three commands: prescaler, channel(next), channel(next). The
// reply to the second byte is integrator bits D7-D0, the reply to the third
// is D9-D8 in its top two bits with the other six bits zero. The channel
// command also selects the sensor for the next window.
// Returns the 10-bit value (0-1023), or -1 when the low six bits of `hi` are
// not zero (no chip, a floating or stuck data line, or lost sync).
int decodeIntegrator(uint8_t lo, uint8_t hi);

// ---------------------------------------------------------------------------
// Engine maths
// ---------------------------------------------------------------------------
// First circumferential resonance of the combustion chamber, the frequency
// knock rings at: f = 1.841 x c / (pi x bore), with c = 950 m/s, the speed of
// sound in hot burnt gas. 103 mm bore -> about 5.4 kHz.
float knockFrequencyHz(float bore_mm);

// Integrator time constant for a window: TC = window / (2 x pi x Vout), with
// a 5 V target output, so a full window of strong knock uses the whole range.
float integratorUsForWindow(float window_us);

}  // namespace tpic8101
