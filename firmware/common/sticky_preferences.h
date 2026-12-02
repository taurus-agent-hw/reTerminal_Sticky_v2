#pragma once

// Unified Tri-Boot NVS preferences in shared namespace "sticky_boot" (ota_0, ota_1, ota_2).
// Works across all slots even when MicroSD is absent or isolated (e.g. ota_1).

#include <algorithm>
#include <cmath>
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

enum class PowerProfile : uint8_t {
  Eco = 0,       // Aggressive battery saving (30s idle, 5m clock, quiet skip, 45s ota_1)
  Balanced = 1,  // Default balanced mode (45s idle, 1m clock, quiet skip, 60s/90s ota_1)
  Active = 2,    // High responsiveness (120s idle, 1m clock 24/7, 180s ota_1)
};

enum class RotationMode : uint8_t {
  Auto4Way = 0,   // Automatic 0 / 90 / 180 / 270 deg via IMU gravity
  Auto0_180 = 1,  // Automatic Portrait 0 / 180 deg only via IMU
  Lock0 = 2,      // Locked upright Portrait (0 deg)
  Lock90 = 3,     // Locked Landscape CW (90 deg)
  Lock180 = 4,    // Locked inverted Portrait (180 deg)
  Lock270 = 5,    // Locked Landscape CCW (270 deg)
};

inline PowerProfile parsePowerProfile(const char* raw, PowerProfile fallback = PowerProfile::Balanced) {
  if (!raw || raw[0] == '\0' || (raw[0] == '$' && raw[1] == '{')) return fallback;
  if (strncasecmp(raw, "eco", 3) == 0 || strcmp(raw, "0") == 0) return PowerProfile::Eco;
  if (strncasecmp(raw, "act", 3) == 0 || strncasecmp(raw, "always", 6) == 0 || strcmp(raw, "2") == 0) {
    return PowerProfile::Active;
  }
  if (strncasecmp(raw, "bal", 3) == 0 || strncasecmp(raw, "std", 3) == 0 || strcmp(raw, "1") == 0) {
    return PowerProfile::Balanced;
  }
  return fallback;
}

inline const char* powerProfileCode(PowerProfile p) {
  switch (p) {
    case PowerProfile::Eco:
      return "eco";
    case PowerProfile::Active:
      return "active";
    default:
      return "balanced";
  }
}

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

inline bool readI32(const char* key, int32_t& outVal) {
  sticky_i18n::ensureNvsInit();
  nvs_handle_t h = 0;
  if (nvs_open(sticky_i18n::kSharedNvsNs, NVS_READONLY, &h) != ESP_OK) return false;
  int32_t v = 0;
  const esp_err_t err = nvs_get_i32(h, key, &v);
  nvs_close(h);
  if (err != ESP_OK) return false;
  outVal = v;
  return true;
}

inline bool writeI32(const char* key, int32_t val) {
  sticky_i18n::ensureNvsInit();
  nvs_handle_t h = 0;
  if (nvs_open(sticky_i18n::kSharedNvsNs, NVS_READWRITE, &h) != ESP_OK) return false;
  int32_t cur = 0;
  if (nvs_get_i32(h, key, &cur) == ESP_OK && cur == val) {
    nvs_close(h);
    return true;
  }
  const bool ok = (nvs_set_i32(h, key, val) == ESP_OK) && (nvs_commit(h) == ESP_OK);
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
static constexpr const char* kKeyPowerProfile = "pwr_prof";
static constexpr const char* kKeyApHidden = "ap_hid";
static constexpr const char* kKeyApPass = "ap_pass";
static constexpr const char* kKeyApSsid = "ap_ssid";
static constexpr const char* kKeyFlip180 = "flip_180";
static constexpr const char* kKeyRotMode = "rot_mode";
static constexpr const char* kKeyRotIdx = "rot_idx";
static constexpr const char* kKeyQuietEn = "quiet_en";
static constexpr const char* kKeyClkQuietPause = "clk_qp";
static constexpr const char* kKeyQuietStart = "q_sh";
static constexpr const char* kKeyQuietEnd = "q_eh";
static constexpr const char* kKeyPrefsRev = "pref_rev";
static constexpr const char* kKeyBuzzerEn = "buz_en";
static constexpr const char* kKeyGlassOwner = "glass_own";
static constexpr const char* kKeyFastSwitch = "fast_sw";
static constexpr const char* kKeyVadAutoStop = "vad_auto";
static constexpr const char* kKeyLatE4 = "lat_e4";
static constexpr const char* kKeyLonE4 = "lon_e4";
static constexpr const char* kKeyHolYm = "hol_ym";
static constexpr const char* kKeyHolMask = "hol_mask";
static constexpr const char* kKeyHolDay = "hol_day";
static constexpr const char* kKeyHolLabel = "hol_lbl";
static constexpr const char* kKeyWeatherTs = "w_ts";
static constexpr const char* kKeyWeatherCode = "w_code";
static constexpr const char* kKeyWeatherTMin = "w_tmin";
static constexpr const char* kKeyWeatherTMax = "w_tmax";
static constexpr const char* kKeyWeatherPop = "w_pop";
static constexpr const char* kKeyWeatherCur = "w_cur";
static constexpr const char* kKeyWeatherCurTs = "w_curts";
static constexpr const char* kKeyWeatherS0 = "w_s0";
static constexpr const char* kKeyWeatherS1 = "w_s1";
static constexpr const char* kKeyWeatherS2 = "w_s2";
static constexpr const char* kKeyHomeLock = "hm_lock";
static constexpr const char* kKeyNoteUrl = "note_url";
static constexpr const char* kKeySyncUrl = "sync_url";
static constexpr const char* kKeyNoteTok = "note_tok";
static constexpr const char* kKeyHaWeather = "ha_wth";

inline SleepMode getSleepMode() {
  uint8_t v = 0;
  if (!detail::readU8(kKeySleepMode, v)) return SleepMode::CustomImage;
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

inline PowerProfile getPowerProfile() {
  uint8_t v = static_cast<uint8_t>(PowerProfile::Balanced);
  if (!detail::readU8(kKeyPowerProfile, v)) return PowerProfile::Balanced;
  if (v == static_cast<uint8_t>(PowerProfile::Eco)) return PowerProfile::Eco;
  if (v == static_cast<uint8_t>(PowerProfile::Active)) return PowerProfile::Active;
  return PowerProfile::Balanced;
}

inline bool setPowerProfile(PowerProfile p) {
  return detail::writeU8(kKeyPowerProfile, static_cast<uint8_t>(p));
}

inline unsigned long ota0IdleMs(PowerProfile p = getPowerProfile()) {
  if (p == PowerProfile::Eco) return 30000UL;
  if (p == PowerProfile::Active) return 120000UL;
  return 45000UL;
}

inline uint32_t getPiPrefsRev() {
  uint32_t v = 0;
  return detail::readU32("pi_prev", v) ? v : 0u;
}
inline bool setPiPrefsRev(uint32_t rev) {
  return detail::writeU32("pi_prev", rev);
}
inline uint32_t getPrefsRev() {
  sticky_i18n::ensureNvsInit();
  nvs_handle_t h = 0;
  if (nvs_open(sticky_i18n::kSharedNvsNs, NVS_READONLY, &h) != ESP_OK) return 0;
  uint32_t v = 0;
  nvs_get_u32(h, kKeyPrefsRev, &v);
  nvs_close(h);
  return v;
}

inline uint32_t bumpPrefsRev() {
  const uint32_t next = getPrefsRev() + 1u;
  sticky_i18n::ensureNvsInit();
  nvs_handle_t h = 0;
  if (nvs_open(sticky_i18n::kSharedNvsNs, NVS_READWRITE, &h) == ESP_OK) {
    if (nvs_set_u32(h, kKeyPrefsRev, next) == ESP_OK) nvs_commit(h);
    nvs_close(h);
  }
  return next;
}

inline bool setPrefsRev(uint32_t rev) { return detail::writeU32(kKeyPrefsRev, rev); }

inline bool getClockQuietPause() {
  uint8_t v = 0;
  return detail::readU8(kKeyClkQuietPause, v) && (v != 0);
}

inline bool setClockQuietPause(bool pause) {
  return detail::writeU8(kKeyClkQuietPause, pause ? 1u : 0u);
}

inline void getQuietHours(uint8_t& startHour, uint8_t& endHour) {
  uint8_t sh = 22, eh = 7;
  if (detail::readU8(kKeyQuietStart, sh) && sh <= 23) startHour = sh;
  else startHour = 22;
  if (detail::readU8(kKeyQuietEnd, eh) && eh <= 23) endHour = eh;
  else endHour = 7;
}

inline bool setQuietHours(uint8_t startHour, uint8_t endHour) {
  if (startHour > 23) startHour = 22;
  if (endHour > 23) endHour = 7;
  return detail::writeU8(kKeyQuietStart, startHour) && detail::writeU8(kKeyQuietEnd, endHour);
}

inline uint32_t ota0ClockStepSec(PowerProfile p = getPowerProfile()) {
  return (p == PowerProfile::Eco) ? 300u : 60u;
}

inline bool ota0QuietSkipClock(PowerProfile p = getPowerProfile()) {
  if (p == PowerProfile::Active) return false;
  if (p == PowerProfile::Eco) return true;
  return getClockQuietPause();
}

inline uint32_t ota1IdleTimeoutMs(bool nonVoicePage, bool lowBat, PowerProfile p = getPowerProfile()) {
  if (lowBat) return 30000u;
  if (p == PowerProfile::Eco) return 45000u;
  if (p == PowerProfile::Active) return 180000u;
  return nonVoicePage ? 90000u : 60000u;
}

inline bool getApHidden() {
  uint8_t v = 0;
  return detail::readU8(kKeyApHidden, v) && (v != 0);
}

inline bool setApHidden(bool hidden) {
  return detail::writeU8(kKeyApHidden, hidden ? 1u : 0u);
}

inline bool readNvsStr(const char* key, char* out, size_t outSz) {
  if (!out || outSz == 0) return false;
  out[0] = '\0';
  sticky_i18n::ensureNvsInit();
  nvs_handle_t h = 0;
  if (nvs_open(sticky_i18n::kSharedNvsNs, NVS_READONLY, &h) != ESP_OK) return false;
  size_t len = outSz;
  const esp_err_t err = nvs_get_str(h, key, out, &len);
  nvs_close(h);
  if (err != ESP_OK) {
    out[0] = '\0';
    return false;
  }
  return out[0] != '\0';
}

inline bool writeNvsStr(const char* key, const char* val) {
  if (!val) val = "";
  sticky_i18n::ensureNvsInit();
  nvs_handle_t h = 0;
  if (nvs_open(sticky_i18n::kSharedNvsNs, NVS_READWRITE, &h) != ESP_OK) return false;
  char cur[192] = "";
  size_t len = sizeof(cur);
  if (nvs_get_str(h, key, cur, &len) == ESP_OK && strcmp(cur, val) == 0) {
    nvs_close(h);
    return true;
  }
  const bool ok = (nvs_set_str(h, key, val) == ESP_OK) && (nvs_commit(h) == ESP_OK);
  nvs_close(h);
  return ok;
}

inline bool getApPassword(char* out, size_t outSz) { return readNvsStr(kKeyApPass, out, outSz); }
inline bool setApPassword(const char* pass) { return writeNvsStr(kKeyApPass, pass); }
inline bool getApSsid(char* out, size_t outSz) { return readNvsStr(kKeyApSsid, out, outSz); }
inline bool setApSsid(const char* ssid) { return writeNvsStr(kKeyApSsid, ssid); }

inline bool getNoteUrl(char* out, size_t outSz) { return readNvsStr(kKeyNoteUrl, out, outSz); }
inline bool setNoteUrl(const char* url) { return writeNvsStr(kKeyNoteUrl, url); }
inline bool getSyncUrl(char* out, size_t outSz) { return readNvsStr(kKeySyncUrl, out, outSz); }
inline bool setSyncUrl(const char* url) { return writeNvsStr(kKeySyncUrl, url); }
inline bool getNoteToken(char* out, size_t outSz) { return readNvsStr(kKeyNoteTok, out, outSz); }
inline bool setNoteToken(const char* tok) { return writeNvsStr(kKeyNoteTok, tok); }

inline bool getHaDevEntity(int idx, char* out, size_t outSz) {
  if (idx < 0 || idx >= 6) return false;
  char key[8];
  snprintf(key, sizeof(key), "ha_e%d", idx);
  return readNvsStr(key, out, outSz);
}
inline bool setHaDevEntity(int idx, const char* val) {
  if (idx < 0 || idx >= 6) return false;
  char key[8];
  snprintf(key, sizeof(key), "ha_e%d", idx);
  return writeNvsStr(key, val);
}
inline bool getHaDevLabel(int idx, char* out, size_t outSz) {
  if (idx < 0 || idx >= 6) return false;
  char key[8];
  snprintf(key, sizeof(key), "ha_l%d", idx);
  return readNvsStr(key, out, outSz);
}
inline bool setHaDevLabel(int idx, const char* val) {
  if (idx < 0 || idx >= 6) return false;
  char key[8];
  snprintf(key, sizeof(key), "ha_l%d", idx);
  return writeNvsStr(key, val);
}
inline bool getHaSpkCmd(int idx, char* out, size_t outSz) {
  if (idx < 0 || idx >= 3) return false;
  char key[8];
  snprintf(key, sizeof(key), "ha_c%d", idx);
  return readNvsStr(key, out, outSz);
}
inline bool setHaSpkCmd(int idx, const char* val) {
  if (idx < 0 || idx >= 3) return false;
  char key[8];
  snprintf(key, sizeof(key), "ha_c%d", idx);
  return writeNvsStr(key, val);
}
inline bool getHaWeatherEntity(char* out, size_t outSz) { return readNvsStr(kKeyHaWeather, out, outSz); }
inline bool setHaWeatherEntity(const char* val) { return writeNvsStr(kKeyHaWeather, val); }

inline bool getFlip180() {
  uint8_t v = 0;
  return detail::readU8(kKeyFlip180, v) && (v != 0);
}

inline bool setFlip180(bool flipped) {
  return detail::writeU8(kKeyFlip180, flipped ? 1u : 0u);
}

inline RotationMode getRotationMode() {
  uint8_t v = 0;
  if (!detail::readU8(kKeyRotMode, v)) return RotationMode::Auto4Way;
  if (v <= static_cast<uint8_t>(RotationMode::Lock270)) return static_cast<RotationMode>(v);
  return RotationMode::Auto4Way;
}

inline bool setRotationMode(RotationMode m) {
  return detail::writeU8(kKeyRotMode, static_cast<uint8_t>(m));
}

inline uint8_t getActiveRot() {
  uint8_t v = 0;
  if (detail::readU8(kKeyRotIdx, v)) return static_cast<uint8_t>(v & 3u);
  return getFlip180() ? 2u : 0u;
}

inline bool setActiveRot(uint8_t rotIdx) {
  const uint8_t clean = static_cast<uint8_t>(rotIdx & 3u);
  bool ok = detail::writeU8(kKeyRotIdx, clean);
  ok = setFlip180(clean == 2u) && ok;
  return ok;
}

inline uint8_t resolveInitialRotation(RotationMode m = getRotationMode()) {
  switch (m) {
    case RotationMode::Lock0:
      return 0u;
    case RotationMode::Lock90:
      return 1u;
    case RotationMode::Lock180:
      return 2u;
    case RotationMode::Lock270:
      return 3u;
    case RotationMode::Auto0_180: {
      const uint8_t r = getActiveRot();
      return (r == 2u) ? 2u : 0u;
    }
    case RotationMode::Auto4Way:
    default:
      return getActiveRot();
  }
}

inline bool getQuietEnabled() {
  uint8_t v = 1;
  if (!detail::readU8(kKeyQuietEn, v)) return true;
  return v != 0;
}

inline bool setQuietEnabled(bool en) {
  return detail::writeU8(kKeyQuietEn, en ? 1u : 0u);
}

inline bool getBuzzerEnabled() {
  uint8_t v = 1;
  if (!detail::readU8(kKeyBuzzerEn, v)) return true;
  return v != 0;
}

inline bool setBuzzerEnabled(bool en) {
  return detail::writeU8(kKeyBuzzerEn, en ? 1u : 0u);
}

inline uint8_t getGlassOwner() {
  uint8_t v = 0xFFu;
  detail::readU8(kKeyGlassOwner, v);
  return v;
}

inline bool setGlassOwner(uint8_t slot) {
  return detail::writeU8(kKeyGlassOwner, slot);
}

inline uint8_t getClockSceneMode() {
  uint8_t v = 0u;
  return (detail::readU8("clk_scene", v) && v <= 2u) ? v : 0u;
}
inline bool setClockSceneMode(uint8_t mode) {
  return detail::writeU8("clk_scene", (mode <= 2u) ? mode : 0u);
}

inline bool getFastSwitch() {
  uint8_t v = 0;
  return detail::readU8(kKeyFastSwitch, v) && (v != 0);
}

inline bool setFastSwitch(bool fast) {
  return detail::writeU8(kKeyFastSwitch, fast ? 1u : 0u);
}

inline bool getVadAutoStop() {
  uint8_t v = 0;
  return detail::readU8(kKeyVadAutoStop, v) && (v != 0);
}

inline bool setVadAutoStop(bool enabled) {
  return detail::writeU8(kKeyVadAutoStop, enabled ? 1u : 0u);
}

inline bool getHomePanelLock() {
  uint8_t v = 0;
  return detail::readU8(kKeyHomeLock, v) && (v != 0);
}

inline bool setHomePanelLock(bool locked) {
  return detail::writeU8(kKeyHomeLock, locked ? 1u : 0u);
}

inline void getGeoCoords(float& outLat, float& outLon, float defLat = 25.0330f, float defLon = 121.5654f) {
  int32_t latE4 = 0;
  int32_t lonE4 = 0;
  if (detail::readI32(kKeyLatE4, latE4) && detail::readI32(kKeyLonE4, lonE4) &&
      latE4 >= -900000 && latE4 <= 900000 && lonE4 >= -1800000 && lonE4 <= 1800000) {
    outLat = static_cast<float>(latE4) / 10000.0f;
    outLon = static_cast<float>(lonE4) / 10000.0f;
  } else {
    outLat = defLat;
    outLon = defLon;
  }
}

inline bool setGeoCoords(float latDeg, float lonDeg) {
  const int32_t latE4 = static_cast<int32_t>(latDeg * 10000.0f);
  const int32_t lonE4 = static_cast<int32_t>(lonDeg * 10000.0f);
  if (latE4 < -900000 || latE4 > 900000 || lonE4 < -1800000 || lonE4 > 1800000) return false;
  return detail::writeI32(kKeyLatE4, latE4) && detail::writeI32(kKeyLonE4, lonE4);
}

struct HolidayCache {
  uint32_t ym = 0;       // YYYYMM (e.g. 202611)
  uint32_t mask = 0;     // bit (day-1) = 1 if national holiday
  uint8_t todayDay = 0;  // 1..31 day matching label
  char label[28] = "";
};

inline bool getHolidayCache(HolidayCache& out) {
  out = HolidayCache{};
  if (!detail::readU32(kKeyHolYm, out.ym) || out.ym < 202401u) return false;
  detail::readU32(kKeyHolMask, out.mask);
  detail::readU8(kKeyHolDay, out.todayDay);
  readNvsStr(kKeyHolLabel, out.label, sizeof(out.label));
  return true;
}

inline bool setHolidayCache(uint32_t ym, uint32_t mask, uint8_t todayDay = 0, const char* label = "") {
  if (ym < 202401u) return false;
  bool ok = detail::writeU32(kKeyHolYm, ym) && detail::writeU32(kKeyHolMask, mask);
  ok = detail::writeU8(kKeyHolDay, todayDay) && ok;
  ok = writeNvsStr(kKeyHolLabel, label ? label : "") && ok;
  return ok;
}

struct HourlyWeatherSlot {
  uint8_t hour = 255;     // 0..23 local hour (255 = unused)
  uint8_t wmoCode = 255;  // WMO weather code
  int8_t tempC = 0;       // rounded degC
  uint8_t pop = 0;        // precipitation probability 0..100
};

struct WeatherCache {
  uint32_t ts = 0;      // Unix epoch of forecast
  uint8_t wmoCode = 255;
  int16_t tMin10 = 0;   // degC * 10
  int16_t tMax10 = 0;   // degC * 10
  uint8_t pop = 0;      // precipitation probability 0..100
  bool hasCur = false;
  int16_t curTemp10 = 0;
  uint8_t curWmoCode = 255;
  uint8_t curPop = 0;
  HourlyWeatherSlot slots[3];
};

inline uint32_t packWeatherSlot(const HourlyWeatherSlot& s) {
  return static_cast<uint32_t>(s.hour) |
         (static_cast<uint32_t>(s.wmoCode) << 8) |
         (static_cast<uint32_t>(static_cast<uint8_t>(s.tempC)) << 16) |
         (static_cast<uint32_t>(s.pop) << 24);
}

inline HourlyWeatherSlot unpackWeatherSlot(uint32_t v) {
  HourlyWeatherSlot s;
  s.hour = static_cast<uint8_t>(v & 0xFFu);
  s.wmoCode = static_cast<uint8_t>((v >> 8) & 0xFFu);
  s.tempC = static_cast<int8_t>((v >> 16) & 0xFFu);
  s.pop = static_cast<uint8_t>((v >> 24) & 0xFFu);
  return s;
}

inline bool getWeatherCache(WeatherCache& out) {
  out = WeatherCache{};
  if (!detail::readU32(kKeyWeatherTs, out.ts) || out.ts == 0) return false;
  if (!detail::readU8(kKeyWeatherCode, out.wmoCode) || out.wmoCode == 255) return false;
  int32_t tmin = 0, tmax = 0;
  detail::readI32(kKeyWeatherTMin, tmin);
  detail::readI32(kKeyWeatherTMax, tmax);
  out.tMin10 = static_cast<int16_t>(tmin);
  out.tMax10 = static_cast<int16_t>(tmax);
  detail::readU8(kKeyWeatherPop, out.pop);
  uint32_t curTs = 0, curPacked = 0;
  if (detail::readU32(kKeyWeatherCurTs, curTs) && curTs > 0 && detail::readU32(kKeyWeatherCur, curPacked)) {
    const uint16_t tBias = static_cast<uint16_t>(curPacked & 0xFFFFu);
    out.curTemp10 = static_cast<int16_t>(static_cast<int32_t>(tBias) - 1000);
    out.curWmoCode = static_cast<uint8_t>((curPacked >> 16) & 0xFFu);
    out.curPop = static_cast<uint8_t>((curPacked >> 24) & 0xFFu);
    out.hasCur = (out.curWmoCode != 255u);
  }
  const char* skeys[3] = {kKeyWeatherS0, kKeyWeatherS1, kKeyWeatherS2};
  for (int i = 0; i < 3; ++i) {
    uint32_t pv = 0;
    if (detail::readU32(skeys[i], pv)) {
      HourlyWeatherSlot hs = unpackWeatherSlot(pv);
      if (hs.hour <= 23u && hs.wmoCode != 255u) out.slots[i] = hs;
    }
  }
  return true;
}

inline bool setWeatherCache(uint32_t ts, uint8_t wmoCode, int16_t tMin10, int16_t tMax10, uint8_t pop) {
  if (ts == 0 || wmoCode == 255) return false;
  return detail::writeU32(kKeyWeatherTs, ts) && detail::writeU8(kKeyWeatherCode, wmoCode) &&
         detail::writeI32(kKeyWeatherTMin, tMin10) && detail::writeI32(kKeyWeatherTMax, tMax10) &&
         detail::writeU8(kKeyWeatherPop, pop);
}

inline bool setWeatherForecastCache(uint32_t curTs, int16_t curTemp10, uint8_t curWmoCode, uint8_t curPop,
                                    const HourlyWeatherSlot slots[3]) {
  bool ok = true;
  if (curTs > 0 && curWmoCode != 255u) {
    const uint16_t tBias = static_cast<uint16_t>(std::max<int>(-1000, std::min<int>(2000, curTemp10)) + 1000);
    const uint32_t packed = static_cast<uint32_t>(tBias) |
                            (static_cast<uint32_t>(curWmoCode) << 16) |
                            (static_cast<uint32_t>(curPop) << 24);
    ok = detail::writeU32(kKeyWeatherCurTs, curTs) && detail::writeU32(kKeyWeatherCur, packed);
  }
  const char* skeys[3] = {kKeyWeatherS0, kKeyWeatherS1, kKeyWeatherS2};
  for (int i = 0; i < 3; ++i) {
    ok = detail::writeU32(skeys[i], packWeatherSlot(slots[i])) && ok;
  }
  return ok;
}


static constexpr const char* kKeyDefaultPage = "def_pg";
static constexpr const char* kKeyCarouselMode = "car_mode";
static constexpr const char* kKeyUse12h = "use_12h";
static constexpr const char* kKeyTempUnitF = "tmp_f";
static constexpr const char* kKeyThermalCompX10 = "th_c10";
static constexpr const char* kKeyFaceDownSleep = "fd_slp";
static constexpr const char* kKeyClockScrubMin = "clk_scb";
static constexpr const char* kKeyLowBatCutoff = "lb_pct";

inline uint8_t getDefaultPage() { uint8_t v = 0; return (detail::readU8(kKeyDefaultPage, v) && v <= 3u) ? v : 0u; }
inline bool setDefaultPage(uint8_t v) { return detail::writeU8(kKeyDefaultPage, (v <= 3u) ? v : 0u); }

inline uint8_t getCarouselMode() { uint8_t v = 0; return (detail::readU8(kKeyCarouselMode, v) && v <= 2u) ? v : 0u; }
inline bool setCarouselMode(uint8_t v) { return detail::writeU8(kKeyCarouselMode, (v <= 2u) ? v : 0u); }

inline bool getUse12h() { uint8_t v = 0; return detail::readU8(kKeyUse12h, v) && (v != 0u); }
inline bool setUse12h(bool en) { return detail::writeU8(kKeyUse12h, en ? 1u : 0u); }

inline bool getTempUnitF() { uint8_t v = 0; return detail::readU8(kKeyTempUnitF, v) && (v != 0u); }
inline bool setTempUnitF(bool en) { return detail::writeU8(kKeyTempUnitF, en ? 1u : 0u); }

inline float getThermalCompC() {
  int32_t v10 = -18;
  if (!detail::readI32(kKeyThermalCompX10, v10)) return -1.8f;
  return std::max(-5.0f, std::min(2.0f, static_cast<float>(v10) / 10.0f));
}
inline bool setThermalCompC(float c) {
  const int32_t v10 = static_cast<int32_t>(std::lround(std::max(-5.0f, std::min(2.0f, c)) * 10.0f));
  return detail::writeI32(kKeyThermalCompX10, v10);
}

inline bool getFaceDownSleep() { uint8_t v = 1; return !detail::readU8(kKeyFaceDownSleep, v) || (v != 0u); }
inline bool setFaceDownSleep(bool en) { return detail::writeU8(kKeyFaceDownSleep, en ? 1u : 0u); }

inline uint8_t getClockScrubMin() {
  uint8_t v = 10;
  if (!detail::readU8(kKeyClockScrubMin, v)) return 10u;
  return (v == 30u || v == 60u) ? v : 10u;
}
inline bool setClockScrubMin(uint8_t v) { return detail::writeU8(kKeyClockScrubMin, (v == 30u || v == 60u) ? v : 10u); }

inline uint8_t getLowBatCutoffPct() {
  uint8_t v = 5;
  if (!detail::readU8(kKeyLowBatCutoff, v)) return 5u;
  return (v == 10u || v == 15u) ? v : 5u;
}
inline bool setLowBatCutoffPct(uint8_t v) { return detail::writeU8(kKeyLowBatCutoff, (v == 10u || v == 15u) ? v : 5u); }


static constexpr const char* kKeyRotateSec = "rot_sec";
static constexpr const char* kKeyImuTap = "imu_tap";

inline uint16_t getRotateSec() {
  uint32_t v = 20;
  if (!detail::readU32(kKeyRotateSec, v)) return 20u;
  return static_cast<uint16_t>(std::max<uint32_t>(10u, std::min<uint32_t>(600u, v)));
}
inline bool setRotateSec(uint16_t sec) {
  return detail::writeU32(kKeyRotateSec, std::max<uint32_t>(10u, std::min<uint32_t>(600u, sec)));
}

inline bool getImuTapWake() {
  uint8_t v = 0;
  return detail::readU8(kKeyImuTap, v) && (v != 0u);
}
inline bool setImuTapWake(bool en) {
  return detail::writeU8(kKeyImuTap, en ? 1u : 0u);
}

}  // namespace sticky_prefs
