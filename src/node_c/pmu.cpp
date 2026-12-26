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
    g_chip.enableBattVoltageMeasure();
    g_chip.setSysPowerDownVoltage(cfg::kPmuPowerDownMv);
  }
  unlock();
  return g_present;
}

bool present() { return g_present; }

bool status(Status& out) {
  if (!g_present || !lock()) return false;
  // The library's yes/no calls return "no" for a failed read as well, so the
  // two status registers are read here.
  const int status1 = g_chip.readRegister(XPOWERS_AXP2101_STATUS1);
  const int status2 = g_chip.readRegister(XPOWERS_AXP2101_STATUS2);
  if (status1 < 0 || status2 < 0) {
    unlock();
    return false;
  }
  constexpr int kVbusGood = 1 << 5;     // status 1
  constexpr int kVbusMissing = 1 << 3;  // status 2
  out.vbus_in = (status1 & kVbusGood) != 0 && (status2 & kVbusMissing) == 0;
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
  bool ok = g_chip.disableDC3();
  ok = g_chip.disableBLDO1() && ok;
  ok = g_chip.disableBLDO2() && ok;
  unlock();
  return ok;
}

bool wakeOnCarPower() {
  if (!g_present || !lock()) return false;
  g_chip.disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
  g_chip.clearIrqStatus();
  const bool ok = g_chip.enableIRQ(XPOWERS_AXP2101_VBUS_INSERT_IRQ);
  unlock();
  return ok;
}

void shutdown() {
  if (!g_present || !lock()) return;
  g_chip.shutdown();
  unlock();
}

bool gnssAntenna(bool on) {
  if (!g_present || !lock()) return false;
  const bool ok = on ? g_chip.setBLDO2Voltage(cfg::kGnssAntennaMv) && g_chip.enableBLDO2()
                     : g_chip.disableBLDO2();
  unlock();
  return ok;
}

}  // namespace pmu
