// knock_sensor.h - Node E knock driver: ignition input, TPIC8101 on SPI,
// listening window on INT/HOLD (RMT) and the chip clock (LEDC).
//
// On every spark the ignition ISR records the time and wakes the knock task.
// The task reads the result of the previous window from the TPIC8101 (and
// selects the sensor for the next one in the same SPI exchange), feeds it to
// knock::Monitor, then arms the next window with the RMT peripheral, so the
// window opens and closes on time even if the task is a little late.
//
// Monitor only: nothing here touches ignition or fuel.
#pragma once

#include <Arduino.h>

#include <knock_logic.h>
#include <p914_can.h>
#include <rpm_math.h>

#include "../node_a/spi_bus.h"

class KnockSensor {
 public:
  // What the frame task and the console see. Peaks collect between two
  // takeFrame() calls.
  struct Snapshot {
    knock::BankStatus bank[knock::kBanks];
    uint8_t peak_x10[knock::kBanks];  // 0xFF = no reading since the last frame
    uint8_t events[knock::kBanks];
    p914::KnockLevel level = p914::KnockLevel::kUnknown;
    uint8_t threshold_x10 = p914::kNaU8;
    float rpm = 0.0f;
    bool monitoring = false;
    bool chip_ok = false;
    uint8_t diag_bits = 0;
    uint32_t windows = 0;        // windows read since boot
    uint32_t missed = 0;         // windows skipped since boot
    uint32_t spi_errors = 0;     // bad integrator reads since boot
    uint32_t glitches = 0;       // ignition edges rejected as noise since boot
    uint16_t last_raw[knock::kBanks];  // last integrator reading per bank
  };

  KnockSensor();

  // Pins, chip clock, SPI, RMT, ISR, then the first chip init. Returns false
  // if a peripheral would not start (the chip not answering is not a failure
  // here: it shows as a fault and is retried).
  bool begin();

  // Body of the knock task (never returns). Pass `this` as the task argument.
  static void task(void* arg);

  // Copy for a 0x110 frame and reset the per-frame peaks.
  Snapshot takeFrame();
  // Copy without resetting anything (console, 0x111).
  Snapshot peek() const;

 private:
  static void ARDUINO_ISR_ATTR onSparkIsr(void* arg);
  void run();
  bool initChip(const knock::Settings& s);
  bool chipAnswers();
  bool exchange(uint8_t cmd, uint8_t& reply);
  int readAndSelect(uint8_t next_bank, uint8_t integrator_index);
  void onSpark(int64_t edge_us, uint32_t period_us, int64_t now_us);
  void applySettings(const knock::Settings& s);
  void publish();

  SpiBus bus_;
  knock::Monitor monitor_;
  int prescaler_code_ = -1;
  bool clock_ok_ = false;
  bool rmt_ok_ = false;
  bool window_armed_ = false;
  uint8_t armed_bank_ = 0;
  int64_t next_chip_retry_us_ = 0;
  int64_t next_alive_check_us_ = 0;
  int64_t last_edge_seen_us_ = -1;
  uint32_t settings_gen_ = 0;
  uint8_t integrator_index_ = 0;

  // ISR -> task, under isr_mux_.
  mutable portMUX_TYPE isr_mux_ = portMUX_INITIALIZER_UNLOCKED;
  rpm::EdgeWindow edges_{};
  TaskHandle_t task_handle_ = nullptr;

  // Task -> frame task and console, under snap_mux_.
  mutable portMUX_TYPE snap_mux_ = portMUX_INITIALIZER_UNLOCKED;
  Snapshot snap_{};
};
