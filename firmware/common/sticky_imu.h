#pragma once

// Lightweight LSM6DS3TR-C (I2C0 @ 0x6A, INT1 = GPIO7) driver for ota_0:
//   1. Active-LOW Double-Tap wake routed to INT1 (compatible with EXT1 ANY_LOW wakeup).
//   2. Low-power 26Hz orientation gravity readout (0 / 90 / 180 / 270 deg) for USB secondary display.
//   3. Sub-3uA power-down when pure-battery standby disables IMU tap wake.

#include <Arduino.h>
#include <Wire.h>
#include <cstdint>
#include <cstdlib>

#include "sticky_board.h"

namespace sticky_imu {

static constexpr uint8_t kRegWhoAmI = 0x0F;
static constexpr uint8_t kRegCtrl1Xl = 0x10;
static constexpr uint8_t kRegCtrl2G = 0x11;
static constexpr uint8_t kRegCtrl3C = 0x12;
static constexpr uint8_t kRegCtrl6C = 0x15;
static constexpr uint8_t kRegOutXL = 0x28;
static constexpr uint8_t kRegTapCfg = 0x58;
static constexpr uint8_t kRegTapThs6d = 0x59;
static constexpr uint8_t kRegIntDur2 = 0x5A;
static constexpr uint8_t kRegWakeUpThs = 0x5B;
static constexpr uint8_t kRegMd1Cfg = 0x5E;

inline bool writeReg(TwoWire& wire, uint8_t reg, uint8_t val) {
  wire.beginTransmission(sticky_board::kI2cAddrImu);
  wire.write(reg);
  wire.write(val);
  return wire.endTransmission() == 0;
}

inline bool readRegs(TwoWire& wire, uint8_t startReg, uint8_t* dst, size_t len) {
  wire.beginTransmission(sticky_board::kI2cAddrImu);
  wire.write(startReg);
  if (wire.endTransmission(false) != 0) return false;
  if (wire.requestFrom(static_cast<int>(sticky_board::kI2cAddrImu), static_cast<int>(len)) !=
      static_cast<int>(len)) {
    return false;
  }
  for (size_t i = 0; i < len; ++i) {
    dst[i] = static_cast<uint8_t>(wire.read());
  }
  return true;
}

inline bool probe(TwoWire& wire = Wire) {
  uint8_t id = 0;
  if (!readRegs(wire, kRegWhoAmI, &id, 1)) return false;
  return id == 0x69 || id == 0x6A;
}

// Put accelerometer + gyro into power-down (<3uA) when tap-wake is disabled.
inline void powerDown(TwoWire& wire = Wire) {
  writeReg(wire, kRegMd1Cfg, 0x00);
  writeReg(wire, kRegTapCfg, 0x00);
  writeReg(wire, kRegCtrl1Xl, 0x00);
  writeReg(wire, kRegCtrl2G, 0x00);
}

// Enable low-power 26Hz accelerometer for USB secondary display orientation tracking.
inline bool beginOrientationMode(TwoWire& wire = Wire) {
  if (!probe(wire)) return false;
  writeReg(wire, kRegCtrl2G, 0x00);   // Gyro OFF
  writeReg(wire, kRegCtrl3C, 0x44);   // BDU=1, IF_INC=1
  writeReg(wire, kRegCtrl6C, 0x10);   // XL_HM_MODE=1 (low-power accel)
  return writeReg(wire, kRegCtrl1Xl, 0x20);  // 26Hz, +/-2g
}

// Returns orientation code: 0=Portrait(0), 1=Landscape(90), 2=PortraitInv(180), 3=LandscapeInv(270), 0xFF=unchanged/flat.
inline uint8_t readOrientationCode(TwoWire& wire = Wire) {
  uint8_t raw[6] = {0};
  if (!readRegs(wire, kRegOutXL, raw, 6)) return 0xFF;
  const int16_t ax = static_cast<int16_t>(static_cast<uint16_t>(raw[0]) | (static_cast<uint16_t>(raw[1]) << 8));
  const int16_t ay = static_cast<int16_t>(static_cast<uint16_t>(raw[2]) | (static_cast<uint16_t>(raw[3]) << 8));
  constexpr int16_t kTiltThreshold = 7500;  // ~0.45g at +/-2g
  if (std::abs(ax) < kTiltThreshold && std::abs(ay) < kTiltThreshold) {
    return 0xFF;
  }
  if (std::abs(ay) >= std::abs(ax)) {
    // Hardware LSM6DS3TR-C mounts with -Y pointing up in standard 0-deg upright portrait.
    return (ay < 0) ? 0 : 2;
  }
  return (ax >= 0) ? 1 : 3;
}


// Returns true when screen is placed face-down on a flat surface (Z-axis <= -0.76g).
inline bool isFaceDown(TwoWire& wire = Wire) {
  uint8_t raw[6] = {0};
  if (!readRegs(wire, kRegOutXL, raw, 6)) return false;
  const int16_t ax = static_cast<int16_t>(static_cast<uint16_t>(raw[0]) | (static_cast<uint16_t>(raw[1]) << 8));
  const int16_t ay = static_cast<int16_t>(static_cast<uint16_t>(raw[2]) | (static_cast<uint16_t>(raw[3]) << 8));
  const int16_t az = static_cast<int16_t>(static_cast<uint16_t>(raw[4]) | (static_cast<uint16_t>(raw[5]) << 8));
  return (az < -12500) && (std::abs(ax) < 5500) && (std::abs(ay) < 5500);
}

// Configure 416Hz Double-Tap routed to INT1 (GPIO7) as active-LOW pulse for EXT1 ANY_LOW wakeup.
// Returns true ONLY if IMU is configured and GPIO7 rests cleanly at HIGH.
inline bool armDoubleTapWakeActiveLow(TwoWire& wire = Wire) {
  if (!probe(wire)) return false;
  pinMode(sticky_board::kPinImuInt, INPUT_PULLUP);

  writeReg(wire, kRegCtrl2G, 0x00);    // Gyro OFF
  writeReg(wire, kRegCtrl3C, 0x24);    // H_LACTIVE=1 (active-LOW INT1), PP_OD=0, IF_INC=1
  writeReg(wire, kRegCtrl6C, 0x10);    // XL_HM_MODE=1
  writeReg(wire, kRegCtrl1Xl, 0x60);   // 416Hz, +/-2g
  writeReg(wire, kRegTapCfg, 0x8E);    // INTERRUPTS_ENABLE=1, X/Y/Z tap enabled, LIR=0 (pulsed)
  writeReg(wire, kRegTapThs6d, 0x0A);  // ~0.625g tap threshold (resists gentle desk bumps)
  writeReg(wire, kRegIntDur2, 0x7F);   // DUR=7, QUIET=3, SHOCK=3
  writeReg(wire, kRegWakeUpThs, 0x80); // SINGLE_DOUBLE_TAP=1 (double-tap)
  writeReg(wire, kRegMd1Cfg, 0x08);    // Route double-tap to INT1 (GPIO7)

  delay(8);
  return digitalRead(sticky_board::kPinImuInt) == HIGH;
}

}  // namespace sticky_imu
