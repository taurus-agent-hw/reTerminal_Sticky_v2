#pragma once

// Shared Smart 90% Automatic Battery Care (BQ25616 GPIO39 EN_BAT_CHGn, active LOW = charge, HIGH = pause)
// Used consistently across ota_0 and ota_1 so USB-docked devices always protect the LiPo cell.

#include <Arduino.h>
#include <cmath>
#include <cstdint>

#include "sticky_board.h"

namespace sticky_battery_care {

struct State {
  bool chgPausedByCare = false;
  bool chgBoost100Once = false;
  bool sawPortableDischarge = false;
  uint32_t lastFull100Epoch = 0;
  uint32_t dockedAt100Epoch = 0;
};

inline void update(State& st, bool usbAttached, bool hasPct, uint16_t pct, float tempC, uint32_t nowEp) {
  pinMode(sticky_board::kPinChgEn, OUTPUT);

  if (!usbAttached) {
    if (hasPct && pct <= 60u) {
      st.sawPortableDischarge = true;
    }
    st.chgPausedByCare = false;
    st.dockedAt100Epoch = 0;
    digitalWrite(sticky_board::kPinChgEn, LOW);
    return;
  }

  // Thermal safety guard (>= 40C pause charging until < 36C)
  if (!isnan(tempC)) {
    if (tempC >= 40.0f) {
      st.chgPausedByCare = true;
      digitalWrite(sticky_board::kPinChgEn, HIGH);
      return;
    }
    if (st.chgPausedByCare && tempC > 36.0f && (!hasPct || pct >= 82u)) {
      digitalWrite(sticky_board::kPinChgEn, HIGH);
      return;
    }
  }

  // Auto one-time 100% top-up after portable use (<60%) or 30-day gauge calibration
  if (st.sawPortableDischarge) {
    st.sawPortableDischarge = false;
    st.chgBoost100Once = true;
    st.dockedAt100Epoch = 0;
  } else if (nowEp > 0 && st.lastFull100Epoch > 0 &&
             nowEp > st.lastFull100Epoch && (nowEp - st.lastFull100Epoch) >= (30UL * 86400UL)) {
    st.chgBoost100Once = true;
    st.dockedAt100Epoch = 0;
  }

  if (!hasPct) {
    digitalWrite(sticky_board::kPinChgEn, LOW);
    return;
  }

  if (st.chgBoost100Once) {
    if (pct >= 99u) {
      if (nowEp > 0) {
        st.lastFull100Epoch = nowEp;
        if (st.dockedAt100Epoch == 0) st.dockedAt100Epoch = nowEp;
        if ((nowEp - st.dockedAt100Epoch) >= (6UL * 3600UL)) {
          st.chgBoost100Once = false;
          st.chgPausedByCare = true;
        }
      } else {
        st.chgBoost100Once = false;
        st.chgPausedByCare = true;
      }
    } else {
      st.chgPausedByCare = false;
    }
  } else {
    if (pct >= 90u) {
      st.chgPausedByCare = true;
    } else if (pct <= 82u) {
      st.chgPausedByCare = false;
    }
  }

  digitalWrite(sticky_board::kPinChgEn, st.chgPausedByCare ? HIGH : LOW);
}

}  // namespace sticky_battery_care
