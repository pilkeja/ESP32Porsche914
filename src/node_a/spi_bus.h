// spi_bus.h - The only way firmware code touches an SPI bus (CLAUDE.md).
//
// Each SpiBus owns one hardware SPI controller and a mutex. A transfer takes
// the mutex (with a timeout, never forever), drives the device's chip select,
// runs the transaction and releases the bus. Devices on the bus only differ
// in their chip-select pin and SPISettings.
//
// Node A uses one bus for the thermocouples (SPI2, pins::kThermo*) and one for
// the SD logger (SPI3, pins::kSd*), so a slow card write never holds up a
// temperature read.
//
// A driver that runs its own transactions (the SD card library) gets the
// controller only through a Lock: hold one around every call into it.
#pragma once

#include <Arduino.h>
#include <SPI.h>

class SpiBus {
 public:
  // `spi_num`: FSPI (SPI2) or HSPI (SPI3) on the ESP32-S3.
  SpiBus(uint8_t spi_num, const char* name);

  // Start the controller on these pins (-1 = not used). With
  // `miso_pull_up`, MISO reads 1 when no device answers, so a missing chip
  // gives an all-ones word instead of a believable zero. Call from setup().
  bool begin(int8_t sck, int8_t miso, int8_t mosi, bool miso_pull_up);

  // Set a chip-select pin up as an output, idle high. Call from setup().
  void addDevice(uint8_t cs_pin);

  // Full-duplex transfer of `len` bytes in place. Returns false if the bus
  // was not started or stayed busy for `lock_timeout_ms`.
  bool transfer(uint8_t cs_pin, const SPISettings& settings, uint8_t* buf, size_t len,
                uint32_t lock_timeout_ms);

  // Holds the bus mutex for its lifetime (or fails after a timeout). While
  // held(), spi() may be handed to a driver that runs its own transactions.
  class Lock {
   public:
    Lock(SpiBus& bus, uint32_t timeout_ms);
    ~Lock();
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;
    bool held() const { return held_; }
    SPIClass& spi() { return bus_.spi_; }

   private:
    SpiBus& bus_;
    bool held_ = false;
  };

  bool ready() const { return ready_; }
  const char* name() const { return name_; }
  // Transfers given up because the bus stayed busy (never reset).
  uint32_t lockTimeouts() const { return lock_timeouts_; }

 private:
  SPIClass spi_;
  const char* name_;
  StaticSemaphore_t mutex_buf_;
  SemaphoreHandle_t mutex_ = nullptr;
  bool ready_ = false;
  volatile uint32_t lock_timeouts_ = 0;
};
