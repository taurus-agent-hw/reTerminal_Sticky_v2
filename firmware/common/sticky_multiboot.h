#pragma once

#include <Arduino.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <nvs.h>
#include <nvs_flash.h>

#include "sticky_board.h"
#include "sticky_i18n.h"

namespace sticky_multiboot {

static constexpr unsigned long OK_LONG_PRESS_MS = 800;
static constexpr unsigned long OK_SLEEP_WARN_MS = 3000;
static constexpr unsigned long OK_SLEEP_COMMIT_MS = 4200;
static constexpr unsigned long ESCAPE_HOLD_MS = 300;
static constexpr unsigned long RELEASE_STABLE_HIGH_MS = 50;
static constexpr unsigned long RELEASE_TIMEOUT_MS = 3000;

static constexpr uint64_t kWakeMaskOkOnly = (1ULL << sticky_board::kPinBtnOk);
static constexpr uint64_t kWakeMaskAllButtons = (1ULL << sticky_board::kPinBtnOk) |
                                                (1ULL << sticky_board::kPinBtnUp) |
                                                (1ULL << sticky_board::kPinBtnDown);
static constexpr uint64_t kWakeMaskImuInt = (1ULL << sticky_board::kPinImuInt);

static constexpr const char* kBootNvsNamespace = "sticky_boot";
static constexpr const char* kBootIntentKey = "boot_intent";

enum class BootIntent : uint8_t {
  Normal = 0,
  PttFastStart = 1,
  IdleReturnSleep = 2,
  OpenWebStudio = 3,
};

enum class OkHoldEvent : uint8_t {
  None = 0,
  ShortRelease,
  MenuBeep800,
  MenuRelease,
  SleepWarn3000,
  SleepCommit4200,
  // Legacy aliases retained for compatibility
  MenuBeep600 = MenuBeep800,
  SleepCommit3500 = SleepCommit4200,
};

// Unified 2-stage GPIO4 hold state machine:
//   - <800ms release -> ShortRelease
//   - >=800ms held -> immediate MenuBeep800 (2000Hz 20ms); release before 4200ms -> MenuRelease
//   - >=3000ms held -> immediate SleepWarn3000 (3 warning beeps)
//   - >=4200ms held -> immediate SleepCommit4200 (direct safe deep sleep without opening menu)
class OkHoldTracker {
 public:
  void reset(bool currentlyLow = false, unsigned long nowMs = 0) {
    pressing_ = false;
    suppressUntilRelease_ = currentlyLow;
    beeped800_ = false;
    warned3000_ = false;
    committed4200_ = false;
    pressStartMs_ = nowMs;
  }

  OkHoldEvent update(bool isLow, unsigned long nowMs) {
    if (suppressUntilRelease_) {
      if (!isLow) suppressUntilRelease_ = false;
      return OkHoldEvent::None;
    }

    if (isLow) {
      if (!pressing_) {
        pressing_ = true;
        pressStartMs_ = nowMs;
        beeped800_ = false;
        warned3000_ = false;
        committed4200_ = false;
        return OkHoldEvent::None;
      }
      const unsigned long held = nowMs - pressStartMs_;
      if (!committed4200_ && held >= OK_SLEEP_COMMIT_MS) {
        committed4200_ = true;
        return OkHoldEvent::SleepCommit4200;
      }
      if (!warned3000_ && held >= OK_SLEEP_WARN_MS) {
        warned3000_ = true;
        return OkHoldEvent::SleepWarn3000;
      }
      if (!beeped800_ && held >= OK_LONG_PRESS_MS) {
        beeped800_ = true;
        return OkHoldEvent::MenuBeep800;
      }
      return OkHoldEvent::None;
    }

    if (!pressing_) return OkHoldEvent::None;
    const unsigned long totalHeld = nowMs - pressStartMs_;
    const bool wasCommitted = committed4200_;
    pressing_ = false;
    if (wasCommitted) return OkHoldEvent::None;
    if (totalHeld >= OK_LONG_PRESS_MS) return OkHoldEvent::MenuRelease;
    if (totalHeld >= 30) return OkHoldEvent::ShortRelease;
    return OkHoldEvent::None;
  }

 private:
  bool pressing_ = false;
  bool suppressUntilRelease_ = false;
  bool beeped800_ = false;
  bool warned3000_ = false;
  bool committed4200_ = false;
  unsigned long pressStartMs_ = 0;
};

inline void ensureNvsReady() {
  static bool inited = false;
  if (inited) return;
  esp_err_t err = nvs_flash_init();
  if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    nvs_flash_erase();
    nvs_flash_init();
  }
  inited = true;
}

inline bool setBootIntent(BootIntent intent) {
  ensureNvsReady();
  nvs_handle_t h = 0;
  if (nvs_open(kBootNvsNamespace, NVS_READWRITE, &h) != ESP_OK) return false;
  const esp_err_t err = nvs_set_u8(h, kBootIntentKey, static_cast<uint8_t>(intent));
  if (err == ESP_OK) nvs_commit(h);
  nvs_close(h);
  return err == ESP_OK;
}

inline BootIntent consumeBootIntent() {
  ensureNvsReady();
  nvs_handle_t h = 0;
  if (nvs_open(kBootNvsNamespace, NVS_READWRITE, &h) != ESP_OK) return BootIntent::Normal;
  uint8_t raw = 0;
  if (nvs_get_u8(h, kBootIntentKey, &raw) == ESP_OK && raw != 0) {
    nvs_set_u8(h, kBootIntentKey, 0);
    nvs_commit(h);
  }
  nvs_close(h);
  if (raw == static_cast<uint8_t>(BootIntent::PttFastStart)) return BootIntent::PttFastStart;
  if (raw == static_cast<uint8_t>(BootIntent::IdleReturnSleep)) return BootIntent::IdleReturnSleep;
  if (raw == static_cast<uint8_t>(BootIntent::OpenWebStudio)) return BootIntent::OpenWebStudio;
  return BootIntent::Normal;
}

inline const char* slotDisplayName(esp_partition_subtype_t subtype) {
  const auto& tr = sticky_i18n::trBundle();
  switch (subtype) {
    case ESP_PARTITION_SUBTYPE_APP_OTA_0:
      return tr.title_ota0;
    case ESP_PARTITION_SUBTYPE_APP_OTA_1:
      return tr.title_ota1;
    case ESP_PARTITION_SUBTYPE_APP_OTA_2:
      return tr.title_ota2;
    default:
      return tr.title_unknown_sys;
  }
}

inline bool isSlotBootable(esp_partition_subtype_t subtype) {
  const esp_partition_t* part =
      esp_partition_find_first(ESP_PARTITION_TYPE_APP, subtype, nullptr);
  if (!part) return false;
  esp_app_desc_t desc;
  return esp_ota_get_partition_description(part, &desc) == ESP_OK;
}

// Clear any deep-sleep GPIO or RTC IO holds left by a previous firmware/sleep
// before peripherals (especially shared-SPI EPD & MicroSD) initialize.
inline void releaseAllGpioHolds() {
  gpio_deep_sleep_hold_dis();

  gpio_set_direction(static_cast<gpio_num_t>(sticky_board::kPinPwrHold), GPIO_MODE_OUTPUT);
  gpio_set_level(static_cast<gpio_num_t>(sticky_board::kPinPwrHold), 1);
  gpio_set_direction(static_cast<gpio_num_t>(sticky_board::kPinPwrLock), GPIO_MODE_OUTPUT);
  gpio_set_level(static_cast<gpio_num_t>(sticky_board::kPinPwrLock), 1);

  static constexpr gpio_num_t kHeldDigitalPins[] = {
      static_cast<gpio_num_t>(sticky_board::kPinPwrHold),  // PWR_HOLD (45)
      static_cast<gpio_num_t>(sticky_board::kPinPwrLock),  // PWR_LOCK (46)
      static_cast<gpio_num_t>(sticky_board::kPinEpPwrEn),  // EP_PWR_EN (47)
      static_cast<gpio_num_t>(sticky_board::kPinEpdRst),   // EPD_RST (17)
      static_cast<gpio_num_t>(sticky_board::kPinSdPwrEn),  // SD_PWR_EN (10)
      static_cast<gpio_num_t>(sticky_board::kPinSdCs),     // SD_CS (8)
      static_cast<gpio_num_t>(sticky_board::kPinTouchEn),  // TOUCH_EN (42)
      static_cast<gpio_num_t>(sticky_board::kPinPdmEn),    // PDM_EN (38)
      static_cast<gpio_num_t>(sticky_board::kPinChgEn),    // EN_BAT_CHGn (39)
  };
  for (gpio_num_t pin : kHeldDigitalPins) {
    gpio_hold_dis(pin);
  }

  gpio_deep_sleep_hold_dis();
  static constexpr gpio_num_t kAllDigitalHoldPins[] = {
      static_cast<gpio_num_t>(sticky_board::kPinSensorScl),  // 0
      static_cast<gpio_num_t>(sticky_board::kPinSensorSda),  // 1
      static_cast<gpio_num_t>(sticky_board::kPinTouchScl),   // 2
      static_cast<gpio_num_t>(sticky_board::kPinTouchSda),   // 3
      static_cast<gpio_num_t>(sticky_board::kPinBtnOk),      // 4
      static_cast<gpio_num_t>(sticky_board::kPinBtnUp),      // 5
      static_cast<gpio_num_t>(sticky_board::kPinBtnDown),    // 6
      static_cast<gpio_num_t>(sticky_board::kPinImuInt),     // 7
      static_cast<gpio_num_t>(sticky_board::kPinSdCs),       // 8
      static_cast<gpio_num_t>(sticky_board::kPinPwrInVolt),  // 9
      static_cast<gpio_num_t>(sticky_board::kPinSdPwrEn),    // 10
      static_cast<gpio_num_t>(sticky_board::kPinSdCdDet),    // 11
      static_cast<gpio_num_t>(sticky_board::kPinSpiMiso),    // 12
      static_cast<gpio_num_t>(sticky_board::kPinSpiSck),     // 13
      static_cast<gpio_num_t>(sticky_board::kPinSpiMosi),    // 14
      static_cast<gpio_num_t>(sticky_board::kPinEpdCs),      // 15
      static_cast<gpio_num_t>(sticky_board::kPinEpdDc),      // 16
      static_cast<gpio_num_t>(sticky_board::kPinEpdRst),     // 17
      static_cast<gpio_num_t>(sticky_board::kPinEpdBusy),    // 18
      static_cast<gpio_num_t>(sticky_board::kPinPdmClk),     // 19
      static_cast<gpio_num_t>(sticky_board::kPinPdmData),    // 20
      static_cast<gpio_num_t>(sticky_board::kPinTouchInt),   // 21
      static_cast<gpio_num_t>(sticky_board::kPinPdmEn),      // 38
      static_cast<gpio_num_t>(sticky_board::kPinChgEn),      // 39
      static_cast<gpio_num_t>(sticky_board::kPinTouchRst),   // 41
      static_cast<gpio_num_t>(sticky_board::kPinTouchEn),    // 42
      static_cast<gpio_num_t>(sticky_board::kPinPwrHold),    // 45
      static_cast<gpio_num_t>(sticky_board::kPinPwrLock),    // 46
      static_cast<gpio_num_t>(sticky_board::kPinBuzzer),     // 48
  };
  for (gpio_num_t pin : kAllDigitalHoldPins) {
    gpio_hold_dis(pin);
    if (rtc_gpio_is_valid_gpio(pin)) {
      rtc_gpio_hold_dis(pin);
      rtc_gpio_deinit(pin);
    }
  }
}

inline void latchPowerRailsForSleep() {
  gpio_set_direction(static_cast<gpio_num_t>(sticky_board::kPinPwrHold), GPIO_MODE_OUTPUT);
  gpio_set_level(static_cast<gpio_num_t>(sticky_board::kPinPwrHold), 1);
  gpio_hold_en(static_cast<gpio_num_t>(sticky_board::kPinPwrHold));

  gpio_set_direction(static_cast<gpio_num_t>(sticky_board::kPinPwrLock), GPIO_MODE_OUTPUT);
  gpio_set_level(static_cast<gpio_num_t>(sticky_board::kPinPwrLock), 1);
  gpio_hold_en(static_cast<gpio_num_t>(sticky_board::kPinPwrLock));

  gpio_set_direction(static_cast<gpio_num_t>(sticky_board::kPinChgEn), GPIO_MODE_OUTPUT);
  gpio_set_level(static_cast<gpio_num_t>(sticky_board::kPinChgEn), 0);
  gpio_hold_en(static_cast<gpio_num_t>(sticky_board::kPinChgEn));

  static constexpr gpio_num_t kOffRails[] = {
      static_cast<gpio_num_t>(sticky_board::kPinEpPwrEn),  // EP_PWR_EN (47)
      static_cast<gpio_num_t>(sticky_board::kPinEpdRst),   // EPD_RST (17)
      static_cast<gpio_num_t>(sticky_board::kPinSdPwrEn),  // SD_PWR_EN (10)
      static_cast<gpio_num_t>(sticky_board::kPinTouchEn),  // TOUCH_EN (42)
      static_cast<gpio_num_t>(sticky_board::kPinPdmEn),    // PDM_EN (38)
  };
  for (gpio_num_t pin : kOffRails) {
    gpio_reset_pin(pin);
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
    gpio_set_level(pin, 0);
    gpio_hold_en(pin);
  }

  gpio_deep_sleep_hold_en();
}

// Wait-for-Release guard before arming EXT1 ANY_LOW wakeup:
// Requires GPIO4 (and any active wake buttons in wakeupMask) to stay continuously HIGH for
// `stableHighMs` (default 50ms), with a `timeoutMs` (default 3000ms) safety cap so a user
// holding GPIO4 past 3500ms will never immediately bounce out of deep sleep.
inline void waitForWakeButtonsRelease(uint64_t wakeupMask = kWakeMaskOkOnly,
                                      unsigned long stableHighMs = RELEASE_STABLE_HIGH_MS,
                                      unsigned long timeoutMs = RELEASE_TIMEOUT_MS) {
  const uint64_t checkMask = wakeupMask | kWakeMaskOkOnly;
  static constexpr int kBtns[] = {
      sticky_board::kPinBtnOk,
      sticky_board::kPinBtnUp,
      sticky_board::kPinBtnDown,
  };
  for (int p : kBtns) {
    if (checkMask & (1ULL << p)) {
      pinMode(p, INPUT_PULLUP);
    }
  }

  const unsigned long t0 = millis();
  unsigned long highSinceMs = 0;
  bool timingHigh = false;
  while (millis() - t0 < timeoutMs) {
    bool allHigh = true;
    for (int p : kBtns) {
      if ((checkMask & (1ULL << p)) && digitalRead(p) == LOW) {
        allHigh = false;
        break;
      }
    }
    if (allHigh) {
      if (!timingHigh) {
        timingHigh = true;
        highSinceMs = millis();
      } else if (millis() - highSinceMs >= stableHighMs) {
        break;
      }
    } else {
      timingHigh = false;
    }
    delay(5);
  }
}

// Standalone Sticky deep sleep (Caller must send EPD deep-sleep command BEFORE calling this).
// Enforces 50ms stable HIGH Wait-for-Release (3s timeout) before arming EXT1 ANY_LOW.
[[noreturn]] inline void enterSafeDeepSleep(uint64_t wakeupMask = kWakeMaskOkOnly,
                                            uint64_t timerUs = 0) {
  waitForWakeButtonsRelease(wakeupMask, RELEASE_STABLE_HIGH_MS, RELEASE_TIMEOUT_MS);
  latchPowerRailsForSleep();

  static constexpr gpio_num_t kIsolatePins[] = {
      static_cast<gpio_num_t>(sticky_board::kPinSdCs),      // SD_CS (8)
      static_cast<gpio_num_t>(sticky_board::kPinSdCdDet),   // SD_CD_DET (11)
      static_cast<gpio_num_t>(sticky_board::kPinSpiMiso),   // SPI_MISO (12)
      static_cast<gpio_num_t>(sticky_board::kPinSpiSck),    // SPI_SCLK (13)
      static_cast<gpio_num_t>(sticky_board::kPinSpiMosi),   // SPI_MOSI (14)
      static_cast<gpio_num_t>(sticky_board::kPinEpdCs),     // EPD_CS (15)
      static_cast<gpio_num_t>(sticky_board::kPinEpdDc),     // EPD_DC (16)
      static_cast<gpio_num_t>(sticky_board::kPinPdmClk),    // PDM_CLK (19)
      static_cast<gpio_num_t>(sticky_board::kPinPdmData),   // PDM_DATA (20)
      static_cast<gpio_num_t>(sticky_board::kPinTouchInt),  // TOUCH_INT (21)
      static_cast<gpio_num_t>(sticky_board::kPinTouchRst),  // TOUCH_RST (41)
      static_cast<gpio_num_t>(sticky_board::kPinBuzzer),    // BUZZER (48)
  };
  for (gpio_num_t pin : kIsolatePins) {
    gpio_reset_pin(pin);
    if (rtc_gpio_is_valid_gpio(pin)) {
      rtc_gpio_isolate(pin);
    }
  }

  static constexpr gpio_num_t kWakeGpios[] = {
      static_cast<gpio_num_t>(sticky_board::kPinBtnOk),
      static_cast<gpio_num_t>(sticky_board::kPinBtnUp),
      static_cast<gpio_num_t>(sticky_board::kPinBtnDown),
      static_cast<gpio_num_t>(sticky_board::kPinImuInt),
  };
  for (gpio_num_t pin : kWakeGpios) {
    if (wakeupMask & (1ULL << static_cast<int>(pin))) {
      rtc_gpio_init(pin);
      rtc_gpio_set_direction(pin, RTC_GPIO_MODE_INPUT_ONLY);
      rtc_gpio_pulldown_dis(pin);
      rtc_gpio_pullup_en(pin);
    } else if (pin == static_cast<gpio_num_t>(sticky_board::kPinImuInt) &&
               rtc_gpio_is_valid_gpio(pin)) {
      gpio_reset_pin(pin);
      rtc_gpio_isolate(pin);
    }
  }

  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  if (wakeupMask != 0) {
    esp_sleep_enable_ext1_wakeup(wakeupMask, ESP_EXT1_WAKEUP_ANY_LOW);
  }
  if (timerUs > 0) {
    esp_sleep_enable_timer_wakeup(timerUs);
  }
  esp_deep_sleep_start();
}

inline bool switchToSlot(esp_partition_subtype_t subtype, BootIntent intent = BootIntent::Normal) {
  const esp_partition_t* part =
      esp_partition_find_first(ESP_PARTITION_TYPE_APP, subtype, nullptr);
  if (!part) return false;
  esp_app_desc_t desc;
  if (esp_ota_get_partition_description(part, &desc) != ESP_OK) {
    return false;
  }
  setBootIntent(intent);
  if (esp_ota_set_boot_partition(part) != ESP_OK) {
    return false;
  }
  delay(60);
  esp_restart();
  return true;
}

// Early boot escape hatch: release stale sleep holds and require UP(5)+DOWN(6) held LOW
// continuously for 300ms at reset to force recovery back to ota_0.
inline void checkBootRecovery() {
  releaseAllGpioHolds();
  sticky_board::deselectSpiSlaves();
  pinMode(sticky_board::kPinBtnUp, INPUT_PULLUP);
  pinMode(sticky_board::kPinBtnDown, INPUT_PULLUP);
  delay(10);
  if (digitalRead(sticky_board::kPinBtnUp) == LOW &&
      digitalRead(sticky_board::kPinBtnDown) == LOW) {
    const unsigned long t0 = millis();
    bool heldFull = true;
    while (millis() - t0 < ESCAPE_HOLD_MS) {
      if (digitalRead(sticky_board::kPinBtnUp) != LOW ||
          digitalRead(sticky_board::kPinBtnDown) != LOW) {
        heldFull = false;
        break;
      }
      delay(15);
    }
    if (heldFull) {
      const esp_partition_t* running = esp_ota_get_running_partition();
      const esp_partition_subtype_t target =
          isSlotBootable(ESP_PARTITION_SUBTYPE_APP_OTA_0)
              ? ESP_PARTITION_SUBTYPE_APP_OTA_0
              : ESP_PARTITION_SUBTYPE_APP_OTA_1;
      if (!running || running->subtype != target) {
        switchToSlot(target, BootIntent::Normal);
      }
    }
  }
}


inline void formatAllSlotVersions(char* outBuf, size_t outSz) {
  if (!outBuf || outSz == 0) return;
  static constexpr esp_partition_subtype_t kSubs[3] = {
      ESP_PARTITION_SUBTYPE_APP_OTA_0,
      ESP_PARTITION_SUBTYPE_APP_OTA_1,
      ESP_PARTITION_SUBTYPE_APP_OTA_2,
  };
  size_t pos = 0;
  outBuf[0] = '\0';
  for (int i = 0; i < 3; ++i) {
    const esp_partition_t* p = esp_partition_find_first(ESP_PARTITION_TYPE_APP, kSubs[i], nullptr);
    esp_app_desc_t desc{};
    const bool ok = (p && esp_ota_get_partition_description(p, &desc) == ESP_OK);
    const int n = snprintf(outBuf + pos, outSz - pos, "%sota_%d:%s",
                           i > 0 ? " | " : "", i, ok ? desc.version : "n/a");
    if (n <= 0 || static_cast<size_t>(n) >= outSz - pos) break;
    pos += static_cast<size_t>(n);
  }
}

}  // namespace sticky_multiboot
