#pragma once

// Unified Tri-Boot NVS preferences in shared namespace "sticky_boot" (ota_0, ota_1, ota_2).
// Works across all slots even when MicroSD is absent or isolated (e.g. ota_1).

#include <cstdint>
#include <nvs.h>
#include <nvs_flash.h>

#include "sticky_i18n.h"

namespace sticky_prefs {

enum class SleepMode : uint8_t {
  Calendar = 0,     // Style-2 portrait calendar with daily 00:00:30 wake refresh (default)
  CustomImage = 1,  // Static /sticky/sleep_screen.bin (or /sleep.bmp) artwork, no timer wake
};

enum class ClockViewMode : uint8_t {
  PureClock = 0,  // Minimalist design clock on Page 0 with subtle memo/unread trigger
  MemoView = 1,   // Split clock + AI voice memo / notice browser card
};

namespace detail {

inline bool readU8(const char* key, uint8_t& outVal) {
  sticky_i18n::ensureNvsInit();
  nvs_handle_t h = 0;
  if (nvs_open(sticky_i18n::kSharedNvsNs, NVS_READONLY, &h) != ESP_OK) return false;
  uint8_t v = 0;
  const esp_err_t err = nvs_get_u8(h, key, &v);
  nvs_close(h);
  if (err != ESP_OK) return false;
  outVal = v;
  return true;
}

inline bool writeU8(const char* key, uint8_t val) {
  sticky_i18n::ensureNvsInit();
  nvs_handle_t h = 0;
  if (nvs_open(sticky_i18n::kSharedNvsNs, NVS_READWRITE, &h) != ESP_OK) return false;
  uint8_t cur = 0xFF;
  if (nvs_get_u8(h, key, &cur) == ESP_OK && cur == val) {
    nvs_close(h);
    return true;
  }
  const bool ok = (nvs_set_u8(h, key, val) == ESP_OK) && (nvs_commit(h) == ESP_OK);
  nvs_close(h);
  return ok;
}

inline bool readU32(const char* key, uint32_t& outVal) {
  sticky_i18n::ensureNvsInit();
  nvs_handle_t h = 0;
  if (nvs_open(sticky_i18n::kSharedNvsNs, NVS_READONLY, &h) != ESP_OK) return false;
  uint32_t v = 0;
  const esp_err_t err = nvs_get_u32(h, key, &v);
  nvs_close(h);
  if (err != ESP_OK) return false;
  outVal = v;
  return true;
}

inline bool writeU32(const char* key, uint32_t val) {
  sticky_i18n::ensureNvsInit();
  nvs_handle_t h = 0;
  if (nvs_open(sticky_i18n::kSharedNvsNs, NVS_READWRITE, &h) != ESP_OK) return false;
  uint32_t cur = 0;
  if (nvs_get_u32(h, key, &cur) == ESP_OK && cur == val) {
    nvs_close(h);
    return true;
  }
  const bool ok = (nvs_set_u32(h, key, val) == ESP_OK) && (nvs_commit(h) == ESP_OK);
  nvs_close(h);
  return ok;
}

}  // namespace detail

static constexpr const char* kKeySleepMode = "sleep_mode";
static constexpr const char* kKeySleepCalActive = "sleep_cal";
static constexpr const char* kKeyClockView = "clk_view";
static constexpr const char* kKeyDayIncClock = "day_clk";
static constexpr const char* kKeyOta1TextOnly = "va_txtonly";
static constexpr const char* kKeySleepImgRev = "slp_rev";

inline SleepMode getSleepMode() {
  uint8_t v = 0;
  if (!detail::readU8(kKeySleepMode, v)) return SleepMode::Calendar;
  return (v == static_cast<uint8_t>(SleepMode::CustomImage)) ? SleepMode::CustomImage : SleepMode::Calendar;
}

inline bool setSleepMode(SleepMode m) {
  return detail::writeU8(kKeySleepMode, static_cast<uint8_t>(m));
}

inline bool isSleepCalendarActive() {
  uint8_t v = 0;
  return detail::readU8(kKeySleepCalActive, v) && (v != 0);
}

inline bool setSleepCalendarActive(bool active) {
  return detail::writeU8(kKeySleepCalActive, active ? 1u : 0u);
}

inline ClockViewMode getClockViewMode() {
  uint8_t v = 0;
  if (!detail::readU8(kKeyClockView, v)) return ClockViewMode::PureClock;
  return (v == static_cast<uint8_t>(ClockViewMode::MemoView)) ? ClockViewMode::MemoView : ClockViewMode::PureClock;
}

inline bool setClockViewMode(ClockViewMode v) {
  return detail::writeU8(kKeyClockView, static_cast<uint8_t>(v));
}

inline bool getDayIncludeClock() {
  uint8_t v = 0;
  return detail::readU8(kKeyDayIncClock, v) && (v != 0);
}

inline bool setDayIncludeClock(bool en) {
  return detail::writeU8(kKeyDayIncClock, en ? 1u : 0u);
}

inline bool getVoiceTextOnly() {
  uint8_t v = 0;
  return detail::readU8(kKeyOta1TextOnly, v) && (v != 0);
}

inline bool setVoiceTextOnly(bool textOnly) {
  return detail::writeU8(kKeyOta1TextOnly, textOnly ? 1u : 0u);
}

inline uint32_t getSleepImageRev() {
  uint32_t v = 0;
  detail::readU32(kKeySleepImgRev, v);
  return v;
}

inline bool setSleepImageRev(uint32_t rev) {
  return detail::writeU32(kKeySleepImgRev, rev);
}

}  // namespace sticky_prefs
