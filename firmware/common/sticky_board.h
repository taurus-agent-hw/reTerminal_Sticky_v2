#pragma once

// Single source of truth for Seeed Studio reTerminal Sticky (2026-06-05 Rev 01 Schematic).
//   MCU: ESP32-S3R8 (512KB SRAM, 8MB Octal PSRAM, 32MB QSPI Flash DIO @ 80MHz)
//   EPD: 3.97" 800x480 4-gray (SSD1677/SSD2677 SPI2)
//   Touch: GT911 @0x5D (I2C1) | Sensors (I2C0): SHT40 @0x44, PCF8563 @0x51, BQ27220 @0x55, LSM6DS3TR-C @0x6A
//   Power: 74AHC1G79GW latch + BQ25616 + TPS631000 + TPS22916 + 750mAh Li-ion | USB-UART0: CH343P

#include <Arduino.h>
#include <cstdint>

namespace sticky_board {

// Buttons, IMU wake & power rails
static constexpr int kPinBtnOk = 4;
static constexpr int kPinBtnUp = 5;
static constexpr int kPinBtnDown = 6;
static constexpr int kPinImuInt = 7;       // LSM6DS3TR-C INT1 (RTC GPIO, EXT1 capable)
static constexpr int kPinPwrInVolt = 9;    // VBUS ADC sense (~2437mV on USB)
static constexpr int kPinChgEn = 39;       // BQ25616 EN_BAT_CHGn (active LOW)
static constexpr int kPinPwrHold = 45;     // 74AHC1G79GW PWR_HOLD (HIGH)
static constexpr int kPinPwrLock = 46;     // 74AHC1G79GW PWR_LOCK (HIGH)

// Shared SPI2 bus (SSD1677 E-Paper + MicroSD)
static constexpr int kPinSdCs = 8;
static constexpr int kPinSdPwrEn = 10;
static constexpr int kPinSdCdDet = 11;
static constexpr int kPinSpiMiso = 12;
static constexpr int kPinSpiSck = 13;
static constexpr int kPinSpiMosi = 14;
static constexpr int kPinEpdCs = 15;
static constexpr int kPinEpdDc = 16;
static constexpr int kPinEpdRst = 17;
static constexpr int kPinEpdBusy = 18;
static constexpr int kPinEpPwrEn = 47;

// Touch, PDM microphone, buzzer & CH343P UART0
static constexpr int kPinPdmClk = 19;
static constexpr int kPinPdmData = 20;
static constexpr int kPinTouchInt = 21;
static constexpr int kPinPdmEn = 38;
static constexpr int kPinTouchRst = 41;
static constexpr int kPinTouchEn = 42;
static constexpr int kPinUartTx = 43;
static constexpr int kPinUartRx = 44;
static constexpr int kPinBuzzer = 48;

// I2C buses & addresses
static constexpr int kPinSensorScl = 0;  // Strapping pin: keep passive at reset
static constexpr int kPinSensorSda = 1;
static constexpr int kPinTouchScl = 2;
static constexpr int kPinTouchSda = 3;
static constexpr uint8_t kI2cAddrSht40 = 0x44;
static constexpr uint8_t kI2cAddrRtc = 0x51;
static constexpr uint8_t kI2cAddrGauge = 0x55;
static constexpr uint8_t kI2cAddrTouch = 0x5D;
static constexpr uint8_t kI2cAddrImu = 0x6A;

// Thresholds & shared rules
static constexpr int kPwrInThresholdMv = 1000;
static constexpr uint16_t kLowBatteryPct = 15;
static constexpr float kUsbThermalCompC = -1.8f;
static constexpr uint8_t kQuietHourStart = 22;
static constexpr uint8_t kQuietHourEnd = 7;

// GPIO9 ADC VBUS presence check (reliable even when battery is 100% and BQ25616 stops charging).
// Never use `if (Serial)` on CH343P UART0.
inline bool isVbusAdcPresent() {
  return analogReadMilliVolts(kPinPwrInVolt) >= kPwrInThresholdMv;
}

// Keep both SPI2 chip-selects deselected before bus transactions or sleep transitions.
inline void deselectSpiSlaves() {
  pinMode(kPinEpdCs, OUTPUT);
  digitalWrite(kPinEpdCs, HIGH);
  pinMode(kPinSdCs, OUTPUT);
  digitalWrite(kPinSdCs, HIGH);
}

// MicroSD mechanical card-detect check (active-LOW switch on GPIO11).
inline bool isSdCardDetectLow() {
  pinMode(kPinSdCdDet, INPUT_PULLUP);
  return digitalRead(kPinSdCdDet) == LOW;
}

// Taiwan Stock Exchange open window in local Asia/Taipei time:
// Mon (1) .. Fri (5), 08:55 .. 13:40 (covers pre-open through 13:38 post-close freeze).
inline bool isTwMarketHours(uint16_t year, uint8_t weekdaySun0, uint8_t hour, uint8_t minute) {
  if (year < 2024) return false;
  if (weekdaySun0 < 1 || weekdaySun0 > 5) return false;
  const int mins = static_cast<int>(hour) * 60 + static_cast<int>(minute);
  return mins >= (8 * 60 + 55) && mins <= (13 * 60 + 40);
}

inline bool isQuietHours(uint8_t hour, uint8_t startHour = 22, uint8_t endHour = 7) {
  if (startHour == endHour) return false;
  if (startHour > endHour) {
    return hour >= startHour || hour < endHour;
  }
  return hour >= startHour && hour < endHour;
}

}  // namespace sticky_board
