// qmi8658.h - QMI8658 motion sensor (accelerometer and gyroscope): registers,
// conversions and the rules for what a reading means.
//
// The chip is soldered on Node B's dash board. Numbers are from the QST data
// sheet 13-52-25 (QMI8658A Rev A); the older QMI8658C has the same registers
// and nearly the same rates. Pure C++17, no hardware calls: unit tested on
// native. The driver is src/node_b/motion_sensor.*.
#pragma once

#include <stdint.h>

#include <p914_can.h>

namespace qmi8658 {

constexpr uint8_t kRegWhoAmI = 0x00;
constexpr uint8_t kRegCtrl1 = 0x02;
constexpr uint8_t kRegCtrl2 = 0x03;
constexpr uint8_t kRegCtrl3 = 0x04;
constexpr uint8_t kRegCtrl5 = 0x06;
constexpr uint8_t kRegCtrl7 = 0x08;
constexpr uint8_t kRegStatus0 = 0x2E;
constexpr uint8_t kRegData = 0x35;  // AX_L; 12 bytes: accel x, y, z, gyro x, y, z
constexpr uint8_t kRegReset = 0x60;

constexpr uint8_t kWhoAmI = 0x05;
constexpr uint8_t kResetValue = 0xB0;
constexpr uint8_t kDataLen = 12;

struct RegValue {
  uint8_t reg;
  uint8_t value;
};

// +-8 g leaves room for vibration on top of about 1.5 g of cornering, and
// +-512 deg/s is well above a spinning car. The chip measures 897 times a
// second and its low-pass filter (2.66 % of that, about 24 Hz) takes out engine
// vibration, which would otherwise show up as false slow swings at 50 Hz.
constexpr RegValue kSetup[] = {
    {kRegCtrl1, 0x40},                      // register address counts up, low byte first
    {kRegCtrl2, (2u << 4) | 3u},            // accel +-8 g, 896.8 Hz
    {kRegCtrl3, (5u << 4) | 3u},            // gyro +-512 deg/s, 896.8 Hz
    {kRegCtrl5, (1u << 4) | 1u},            // both low-pass filters on, mode 0
    {kRegCtrl7, 0x03},                      // accel and gyro on
};

// STATUS0: new accel (bit 0) and gyro (bit 1) data since the last read. A chip
// that restarted by itself has both sensors off and never sets them.
constexpr uint8_t kNewData = 0x03;
constexpr bool hasNewData(uint8_t status0) { return (status0 & kNewData) == kNewData; }

int16_t accelMg(int16_t raw);     // 4096 counts per g
int16_t gyroDpsX10(int16_t raw);  // 64 counts per deg/s

// At the end of the range: the real value is this much or more.
constexpr bool clipped(int16_t raw) { return raw >= 32700 || raw <= -32700; }

// What goes on CAN, decided from what the chip answered.
// - Good reading: ok. An axis at the end of the range: fault, values kept.
// - Missed reading: not available, never an old value (at 50 Hz a held value
//   would look like a real steady g-force). `bad_to_fault` in a row: fault.
class Tracker {
 public:
  explicit Tracker(uint8_t bad_to_fault) : bad_to_fault_(bad_to_fault) {}

  void onReading(const uint8_t (&data)[kDataLen]);
  void onMissedReading();

  const p914::MotionAxes& accel() const { return accel_; }  // mg
  const p914::MotionAxes& gyro() const { return gyro_; }    // 0.1 deg/s
  bool lost() const { return missed_ >= bad_to_fault_; }

 private:
  uint8_t bad_to_fault_;
  uint8_t missed_ = 0;
  // Always soldered on the board, so "not ready" at start, never "not fitted".
  p914::MotionAxes accel_ = notAvailable(p914::SignalState::kStale);
  p914::MotionAxes gyro_ = notAvailable(p914::SignalState::kStale);

  static p914::MotionAxes notAvailable(p914::SignalState state);
};

}  // namespace qmi8658
