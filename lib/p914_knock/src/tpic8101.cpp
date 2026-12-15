#include "tpic8101.h"

#include <math.h>

namespace tpic8101 {

// TI data sheet SLIS110C, band-pass centre frequency table (kHz x 1000).
const uint16_t kBandHz[kBandCount] = {
    1220,  1260,  1310,  1350,  1400,  1450,  1510,  1570,   //
    1630,  1710,  1780,  1870,  1960,  2070,  2180,  2310,   //
    2460,  2540,  2620,  2710,  2810,  2920,  3030,  3150,   //
    3280,  3430,  3590,  3760,  3950,  4160,  4390,  4660,   //
    4950,  5120,  5290,  5480,  5680,  5900,  6120,  6370,   //
    6640,  6940,  7270,  7630,  8020,  8460,  8950,  9500,   //
    10120, 10460, 10830, 11220, 11650, 12100, 12600, 13140,  //
    13720, 14360, 15070, 15840, 16710, 17670, 18760, 19980,
};

// Gain table, index 0 = 2.0 down to index 63 = 0.111.
const uint16_t kGainX1000[kGainCount] = {
    2000, 1882, 1778, 1684, 1600, 1523, 1455, 1391,  //
    1333, 1280, 1231, 1185, 1143, 1063, 1000, 944,   //
    895,  850,  810,  773,  739,  708,  680,  654,   //
    630,  607,  586,  567,  548,  500,  471,  444,   //
    421,  400,  381,  364,  348,  333,  320,  308,   //
    296,  286,  276,  267,  258,  250,  236,  222,   //
    211,  200,  190,  182,  174,  167,  160,  154,   //
    148,  143,  138,  133,  129,  125,  118,  111,
};

const uint16_t kIntegratorUs[kIntegratorCount] = {
    40,  45,  50,  55,  60,  65,  70,  75,   //
    80,  90,  100, 110, 120, 130, 140, 150,  //
    160, 180, 200, 220, 240, 260, 280, 300,  //
    320, 360, 400, 440, 480, 520, 560, 600,
};

namespace {

uint8_t nearest(const uint16_t* table, size_t n, float value) {
  size_t best = 0;
  float best_err = fabsf(static_cast<float>(table[0]) - value);
  for (size_t i = 1; i < n; ++i) {
    const float err = fabsf(static_cast<float>(table[i]) - value);
    if (err < best_err) {
      best = i;
      best_err = err;
    }
  }
  return static_cast<uint8_t>(best);
}

constexpr float kPi = 3.14159265f;
constexpr float kSpeedOfSoundMps = 950.0f;
constexpr float kBesselRoot = 1.841f;  // first circumferential mode
constexpr float kTargetOutputV = 5.0f;

}  // namespace

uint8_t bandIndexForHz(float hz) { return nearest(kBandHz, kBandCount, hz); }
uint8_t gainIndexFor(float g) { return nearest(kGainX1000, kGainCount, g * 1000.0f); }
uint8_t integratorIndexForUs(float us) { return nearest(kIntegratorUs, kIntegratorCount, us); }

int prescalerCode(uint32_t clock_hz) {
  static const uint32_t kClocksMhz[] = {4, 5, 6, 8, 10, 12, 16, 20, 24};
  for (size_t i = 0; i < sizeof(kClocksMhz) / sizeof(kClocksMhz[0]); ++i) {
    if (clock_hz == kClocksMhz[i] * 1000000u) return static_cast<int>(i);
  }
  return -1;
}

int decodeIntegrator(uint8_t lo, uint8_t hi) {
  if ((hi & 0x3F) != 0) return -1;
  return static_cast<int>(lo) | (static_cast<int>(hi >> 6) << 8);
}

float knockFrequencyHz(float bore_mm) {
  if (!(bore_mm > 0.0f)) return 0.0f;
  return kBesselRoot * kSpeedOfSoundMps / (kPi * bore_mm / 1000.0f);
}

float integratorUsForWindow(float window_us) {
  if (!(window_us > 0.0f)) return 0.0f;
  return window_us / (2.0f * kPi * kTargetOutputV);
}

}  // namespace tpic8101
