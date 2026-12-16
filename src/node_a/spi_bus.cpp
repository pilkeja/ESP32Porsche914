#include "spi_bus.h"

#include <driver/gpio.h>

SpiBus::SpiBus(uint8_t spi_num, const char* name) : spi_(spi_num), name_(name) {}

bool SpiBus::begin(int8_t sck, int8_t miso, int8_t mosi, bool miso_pull_up) {
  if (mutex_ == nullptr) mutex_ = xSemaphoreCreateMutexStatic(&mutex_buf_);
  // The caller reports a failure (setup() prints it).
  if (mutex_ == nullptr || !spi_.begin(sck, miso, mosi, -1)) {
    ready_ = false;
    return false;
  }
  if (miso_pull_up && miso >= 0) gpio_pullup_en(static_cast<gpio_num_t>(miso));
  ready_ = true;
  return true;
}

void SpiBus::addDevice(uint8_t cs_pin) {
  digitalWrite(cs_pin, HIGH);  // idle level before the pin becomes an output
  pinMode(cs_pin, OUTPUT);
  digitalWrite(cs_pin, HIGH);
}

bool SpiBus::transfer(uint8_t cs_pin, const SPISettings& settings, uint8_t* buf, size_t len,
                      uint32_t lock_timeout_ms) {
  if (!ready_ || buf == nullptr || len == 0) return false;
  if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(lock_timeout_ms)) != pdTRUE) {
    lock_timeouts_ = lock_timeouts_ + 1;
    return false;
  }
  spi_.beginTransaction(settings);
  digitalWrite(cs_pin, LOW);
  spi_.transfer(buf, static_cast<uint32_t>(len));
  digitalWrite(cs_pin, HIGH);
  spi_.endTransaction();
  xSemaphoreGive(mutex_);
  return true;
}

SpiBus::Lock::Lock(SpiBus& bus, uint32_t timeout_ms) : bus_(bus) {
  if (!bus_.ready_) return;
  held_ = xSemaphoreTake(bus_.mutex_, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
  if (!held_) bus_.lock_timeouts_ = bus_.lock_timeouts_ + 1;
}

SpiBus::Lock::~Lock() {
  if (held_) xSemaphoreGive(bus_.mutex_);
}
