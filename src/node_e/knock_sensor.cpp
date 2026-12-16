#include "knock_sensor.h"

#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <math.h>

#include <tpic8101.h>

#include "../node_a/config.h"
#include "../node_a/pins.h"
#include "knock_settings.h"

namespace {

namespace kp = pins::knock_node;

constexpr uint32_t kStoppedAfterUs = cfg::kRpmZeroTimeoutMs * 1000u;
constexpr uint32_t kSpiLockMs = 1;  // the knock task is the bus's only user

const SPISettings kTpicSpi(cfg::kKnockSpiHz, MSBFIRST, SPI_MODE1);

knock::MonitorConfig monitorConfig() {
  knock::MonitorConfig c;
  c.deg_between_sparks = cfg::kKnockDegBetweenSparks;
  c.sparks_per_rev = cfg::kKnockSparksPerRev;
  c.stopped_after_us = kStoppedAfterUs;
  return c;
}

uint8_t ratioX10(float ratio) {
  if (!(ratio >= 0.0f)) return p914::kNaU8;
  const float v = roundf(ratio * 10.0f);
  return static_cast<uint8_t>(v > 254.0f ? 254.0f : v);
}

}  // namespace

KnockSensor::KnockSensor() : bus_(FSPI, "knock"), monitor_(monitorConfig()) {
  for (uint8_t b = 0; b < knock::kBanks; ++b) {
    snap_.peak_x10[b] = p914::kNaU8;
    snap_.events[b] = 0;
    snap_.last_raw[b] = 0;
  }
}

bool KnockSensor::begin() {
  bool ok = true;

  // Chip clock first, so the TPIC8101 is running before the first command.
  prescaler_code_ = tpic8101::prescalerCode(cfg::kKnockChipClockHz);
  if (cfg::kKnockClockFromEsp32) {
    clock_ok_ = ledcAttach(kp::kChipClock, cfg::kKnockChipClockHz, 1) && ledcWrite(kp::kChipClock, 1);
    if (!clock_ok_) {
      Serial.printf("Knock: FAILED to start the %lu Hz chip clock on GPIO%u\r\n",
                    static_cast<unsigned long>(cfg::kKnockChipClockHz), kp::kChipClock);
      ok = false;
    }
  } else {
    clock_ok_ = true;  // simulator: the chip model needs no clock
  }

  // INT/HOLD: idle low (hold) before RMT takes the pin.
  digitalWrite(kp::kIntHold, LOW);
  pinMode(kp::kIntHold, OUTPUT);
  rmt_ok_ = rmtInit(kp::kIntHold, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_1, cfg::kKnockRmtTickHz) &&
            rmtSetEOT(kp::kIntHold, LOW);
  if (!rmt_ok_) {
    Serial.printf("Knock: FAILED to start RMT on GPIO%u (INT/HOLD)\r\n", kp::kIntHold);
    ok = false;
  }

  // The SO line comes through a divider, so it is not pulled up.
  if (!bus_.begin(kp::kSpiSck, kp::kSpiMiso, kp::kSpiMosi, false)) {
    Serial.println("Knock: FAILED to start SPI2");
    ok = false;
  }
  bus_.addDevice(kp::kCs);

  const knock::Settings s = knock_settings::current();
  settings_gen_ = knock_settings::generation();
  applySettings(s);

  pinMode(kp::kIgnitionIn, INPUT);
  attachInterruptArg(kp::kIgnitionIn, &KnockSensor::onSparkIsr, this, RISING);
  return ok;
}

// Timestamp, count and wake the task: no Serial, logging, malloc or float.
void ARDUINO_ISR_ATTR KnockSensor::onSparkIsr(void* arg) {
  KnockSensor* self = static_cast<KnockSensor*>(arg);
  const int64_t t_us = esp_timer_get_time();
  portENTER_CRITICAL_ISR(&self->isr_mux_);
  rpm::onEdge(self->edges_, t_us, cfg::kRpmMinEdgeGapUs, kStoppedAfterUs);
  TaskHandle_t task = self->task_handle_;
  portEXIT_CRITICAL_ISR(&self->isr_mux_);
  if (task != nullptr) {
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(task, &woken);
    portYIELD_FROM_ISR(woken);
  }
}

void KnockSensor::task(void* arg) { static_cast<KnockSensor*>(arg)->run(); }

bool KnockSensor::exchange(uint8_t cmd, uint8_t& reply) {
  uint8_t b = cmd;
  if (!bus_.transfer(kp::kCs, kTpicSpi, &b, 1, kSpiLockMs)) return false;
  reply = b;
  return true;
}

// Set the filter, gain and integrator, then enter advanced mode. The chip
// answers each byte during the next one, so the last advanced-mode byte
// must come back inverted (0x8E) if the chip is there and listening.
bool KnockSensor::initChip(const knock::Settings& s) {
  if (prescaler_code_ < 0 || !clock_ok_) return false;
  uint8_t reply = 0;
  const uint8_t setup[] = {
      tpic8101::prescaler(static_cast<uint8_t>(prescaler_code_)),
      tpic8101::bandPass(tpic8101::bandIndexForHz(s.band_hz)),
      tpic8101::gain(tpic8101::gainIndexFor(s.gain)),
      tpic8101::integrator(integrator_index_),
      tpic8101::channel(s.installed[0] ? 0 : 1),
      tpic8101::kAdvancedMode,
      tpic8101::kAdvancedMode,
      tpic8101::kAdvancedMode,
  };
  for (uint8_t cmd : setup) {
    if (!exchange(cmd, reply)) return false;
  }
  return reply == tpic8101::kAdvancedModeReply;
}

// Between windows: two advanced-mode bytes; the second must come back 0x8E.
// Catches a chip that stops answering while the engine runs or is stopped
// (a silent SO line would otherwise read as a believable 0).
bool KnockSensor::chipAnswers() {
  uint8_t reply = 0;
  return exchange(tpic8101::kAdvancedMode, reply) && exchange(tpic8101::kAdvancedMode, reply) &&
         reply == tpic8101::kAdvancedModeReply;
}

// One read: integrator time constant for the next window, then prescaler,
// channel, channel. Returns the previous window's 10-bit result, or -1.
int KnockSensor::readAndSelect(uint8_t next_bank, uint8_t integrator_index) {
  uint8_t r[4] = {};
  const uint8_t cmds[4] = {
      tpic8101::integrator(integrator_index),
      tpic8101::prescaler(static_cast<uint8_t>(prescaler_code_)),
      tpic8101::channel(next_bank),
      tpic8101::channel(next_bank),
  };
  for (size_t i = 0; i < 4; ++i) {
    if (!exchange(cmds[i], r[i])) return -1;
  }
  return tpic8101::decodeIntegrator(r[2], r[3]);
}

void KnockSensor::applySettings(const knock::Settings& s) {
  monitor_.setSettings(s);
  window_armed_ = false;
  // Integrator for the middle of the range until the first window sets it.
  const float mid_period_us = 60.0e6f / (3000.0f * cfg::kKnockSparksPerRev);
  integrator_index_ = tpic8101::integratorIndexForUs(tpic8101::integratorUsForWindow(
      mid_period_us * (s.window_end_deg - s.window_start_deg) / cfg::kKnockDegBetweenSparks));
  const bool chip = initChip(s);
  monitor_.setChipOk(chip);
  next_chip_retry_us_ = esp_timer_get_time() + static_cast<int64_t>(cfg::kKnockChipRetryMs) * 1000;
  Serial.printf("Knock: TPIC8101 %s (filter %.2f kHz, gain %.3f, window %.0f-%.0f deg, "
                "threshold %.1fx, %.0f-%.0f rpm)\r\n",
                chip ? "answered" : "NOT answering",
                static_cast<double>(tpic8101::kBandHz[tpic8101::bandIndexForHz(s.band_hz)]) / 1000.0,
                static_cast<double>(tpic8101::kGainX1000[tpic8101::gainIndexFor(s.gain)]) / 1000.0,
                static_cast<double>(s.window_start_deg), static_cast<double>(s.window_end_deg),
                static_cast<double>(s.threshold_ratio), static_cast<double>(s.min_rpm),
                static_cast<double>(s.max_rpm));
}

void KnockSensor::onSpark(int64_t edge_us, uint32_t period_us, int64_t now_us) {
  const knock::SparkPlan plan = monitor_.planSpark(period_us, edge_us);
  uint8_t ti = integrator_index_;
  if (plan.open) {
    ti = tpic8101::integratorIndexForUs(
        tpic8101::integratorUsForWindow(static_cast<float>(plan.window.length_us)));
  }

  bool missed = false;
  int raw = -2;  // -2 = nothing read
  if (window_armed_) {
    if (!rmtTransmitCompleted(kp::kIntHold)) {
      // The last window is still open at this spark (sudden rpm rise): skip.
      monitor_.onWindowMissed();
      portENTER_CRITICAL(&snap_mux_);
      ++snap_.missed;
      portEXIT_CRITICAL(&snap_mux_);
      return;
    }
    raw = readAndSelect(plan.open ? plan.bank : armed_bank_, ti);
    window_armed_ = false;
    const knock::Detection d = monitor_.onReading(armed_bank_, raw, now_us);
    portENTER_CRITICAL(&snap_mux_);
    if (raw < 0) {
      ++snap_.spi_errors;
    } else {
      ++snap_.windows;
      snap_.last_raw[armed_bank_] = static_cast<uint16_t>(raw);
      const uint8_t r = ratioX10(d.ratio);
      if (d.ratio > 0.0f &&
          (snap_.peak_x10[armed_bank_] == p914::kNaU8 || r > snap_.peak_x10[armed_bank_])) {
        snap_.peak_x10[armed_bank_] = r;
      }
    }
    portEXIT_CRITICAL(&snap_mux_);
  } else if (plan.open && monitor_.chipOk()) {
    // No window pending: just select the sensor and integrator.
    if (readAndSelect(plan.bank, ti) < 0) monitor_.onReading(plan.bank, -1, now_us);
  }
  integrator_index_ = ti;

  if (!plan.open || !monitor_.chipOk() || !rmt_ok_) return;

  const int64_t open_at_us = edge_us + plan.window.open_after_spark_us;
  const int64_t lead_us = open_at_us - esp_timer_get_time();
  if (lead_us < static_cast<int64_t>(cfg::kKnockMinLeadUs) ||
      lead_us > static_cast<int64_t>(cfg::kKnockRmtMaxTicks) ||
      plan.window.length_us > cfg::kKnockRmtMaxTicks || plan.window.length_us == 0) {
    missed = true;
  } else {
    rmt_data_t symbol;
    symbol.level0 = 0;
    symbol.duration0 = static_cast<uint32_t>(lead_us);
    symbol.level1 = 1;
    symbol.duration1 = plan.window.length_us;
    if (rmtWriteAsync(kp::kIntHold, &symbol, 1)) {
      window_armed_ = true;
      armed_bank_ = plan.bank;
    } else {
      missed = true;
    }
  }
  if (missed) {
    monitor_.onWindowMissed();
    portENTER_CRITICAL(&snap_mux_);
    ++snap_.missed;
    portEXIT_CRITICAL(&snap_mux_);
  }
}

void KnockSensor::publish() {
  Snapshot s;
  portENTER_CRITICAL(&snap_mux_);
  s = snap_;
  portEXIT_CRITICAL(&snap_mux_);

  const knock::Settings& set = monitor_.settings();
  for (uint8_t b = 0; b < knock::kBanks; ++b) s.bank[b] = monitor_.bank(b);
  for (uint8_t b = 0; b < knock::kBanks; ++b) s.events[b] = monitor_.events(b);
  s.chip_ok = monitor_.chipOk();
  s.level = (set.installed[0] || set.installed[1]) && s.chip_ok ? monitor_.level()
                                                               : p914::KnockLevel::kUnknown;
  s.threshold_x10 = ratioX10(set.threshold_ratio);
  s.rpm = monitor_.rpm();
  s.monitoring = monitor_.monitoring();
  s.diag_bits = monitor_.diagBits(false);  // the frame task adds kWindowMissed
  if (!clock_ok_ || !rmt_ok_) s.diag_bits |= p914::knock_diag::kClockFault;

  portENTER_CRITICAL(&snap_mux_);
  // Only the fields the task owns; peaks and counters were updated in place.
  for (uint8_t b = 0; b < knock::kBanks; ++b) {
    snap_.bank[b] = s.bank[b];
    snap_.events[b] = s.events[b];
  }
  snap_.level = s.level;
  snap_.threshold_x10 = s.threshold_x10;
  snap_.rpm = s.rpm;
  snap_.monitoring = s.monitoring;
  snap_.chip_ok = s.chip_ok;
  snap_.diag_bits = s.diag_bits;
  portEXIT_CRITICAL(&snap_mux_);
}

void KnockSensor::run() {
  if (esp_task_wdt_add(nullptr) != ESP_OK) {
    Serial.println("WARNING: task 'knock' could not subscribe to the watchdog");
  }
  portENTER_CRITICAL(&isr_mux_);
  task_handle_ = xTaskGetCurrentTaskHandle();
  portEXIT_CRITICAL(&isr_mux_);

  for (;;) {
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(cfg::kKnockTaskWaitMs));
    esp_task_wdt_reset();

    const uint32_t gen = knock_settings::generation();
    if (gen != settings_gen_) {
      settings_gen_ = gen;
      applySettings(knock_settings::current());
    }

    portENTER_CRITICAL(&isr_mux_);
    const rpm::EdgeWindow edges = rpm::drain(edges_);
    portEXIT_CRITICAL(&isr_mux_);

    int64_t now_us = esp_timer_get_time();
    if (edges.have_edge && edges.last_edge_us != last_edge_seen_us_) {
      last_edge_seen_us_ = edges.last_edge_us;
      onSpark(edges.last_edge_us, edges.last_period_us, now_us);
      now_us = esp_timer_get_time();
    }
    if (edges.glitches > 0) {
      portENTER_CRITICAL(&snap_mux_);
      snap_.glitches += edges.glitches;
      portEXIT_CRITICAL(&snap_mux_);
    }

    // Never talk to the chip while a window is open: it ignores SPI then.
    const bool window_open = window_armed_ && !rmtTransmitCompleted(kp::kIntHold);
    if (monitor_.chipOk() && now_us >= next_alive_check_us_ && !window_open) {
      next_alive_check_us_ = now_us + static_cast<int64_t>(cfg::kKnockAliveCheckMs) * 1000;
      if (!chipAnswers()) {
        monitor_.setChipOk(false);
        window_armed_ = false;
        next_chip_retry_us_ = now_us + static_cast<int64_t>(cfg::kKnockChipRetryMs) * 1000;
      }
    }
    if (!monitor_.chipOk() && now_us >= next_chip_retry_us_ && !window_open) {
      window_armed_ = false;
      monitor_.setChipOk(initChip(monitor_.settings()));
      next_chip_retry_us_ = now_us + static_cast<int64_t>(cfg::kKnockChipRetryMs) * 1000;
    }

    monitor_.tick(now_us);
    publish();
  }
}

KnockSensor::Snapshot KnockSensor::takeFrame() {
  portENTER_CRITICAL(&snap_mux_);
  const Snapshot s = snap_;
  for (uint8_t b = 0; b < knock::kBanks; ++b) snap_.peak_x10[b] = p914::kNaU8;
  portEXIT_CRITICAL(&snap_mux_);
  return s;
}

KnockSensor::Snapshot KnockSensor::peek() const {
  portENTER_CRITICAL(&snap_mux_);
  const Snapshot s = snap_;
  portEXIT_CRITICAL(&snap_mux_);
  return s;
}
