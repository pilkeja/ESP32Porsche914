#include "pmu.h"

#include <Arduino.h>
#include <Wire.h>
#include <XPowersLib.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "config.h"
#include "pins.h"

namespace pmu {

namespace {

XPowersAXP2101 g_chip;
StaticSemaphore_t g_mutex_buf;
SemaphoreHandle_t g_mutex = nullptr;
bool g_present = false;

bool lock() {
  return g_mutex != nullptr && xSemaphoreTake(g_mutex, pdMS_TO_TICKS(cfg::kPmuLockTimeoutMs)) == pdTRUE;
}
void unlock() { xSemaphoreGive(g_mutex); }

}  // namespace

bool begin() {
  if (g_mutex == nullptr) g_mutex = xSemaphoreCreateMutexStatic(&g_mutex_buf);
  if (!lock()) return false;
  g_present = g_chip.begin(Wire, AXP2101_SLAVE_ADDRESS, pins::kPmuSda, pins::kPmuScl);
  if (g_present) {
    Wire.setClock(cfg::kPmuI2cHz);
    Wire.setTimeOut(cfg::kPmuI2cTimeoutMs);
    g_chip.disableTSPinMeasure();  // no battery thermistor on this board
  }
  unlock();
  return g_present;
}

bool present() { return g_present; }

bool status(Status& out) {
  if (!g_present || !lock()) return false;
  out.vbus_in = g_chip.isVbusIn();
  out.vbus_mv = g_chip.getVbusVoltage();
  out.sys_mv = g_chip.getSystemVoltage();
  out.battery = g_chip.isBatteryConnect();
  out.batt_mv = g_chip.getBattVoltage();
  out.dc3_mv = g_chip.getDC3Voltage();
  out.bldo1_mv = g_chip.getBLDO1Voltage();
  unlock();
  return true;
}

bool modemPowerOn() {
  if (!g_present || !lock()) return false;
  const bool dc3 = g_chip.setDC3Voltage(cfg::kModemSupplyMv) && g_chip.enableDC3();
  const bool bldo = g_chip.setBLDO1Voltage(cfg::kModemLevelShifterMv) && g_chip.enableBLDO1();
  unlock();
  return dc3 && bldo;
}

bool modemPowerOff() {
  if (!g_present || !lock()) return false;
  const bool ok = g_chip.disableDC3();
  unlock();
  return ok;
}

bool gnssAntenna(bool on) {
  if (!g_present || !lock()) return false;
  const bool ok = on ? g_chip.setBLDO2Voltage(cfg::kGnssAntennaMv) && g_chip.enableBLDO2()
                     : g_chip.disableBLDO2();
  unlock();
  return ok;
}

}  // namespace pmu
