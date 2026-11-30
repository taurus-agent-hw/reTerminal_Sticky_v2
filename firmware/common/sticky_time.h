#pragma once

// Unified cross-system UTC + User Timezone engine for reTerminal Sticky (ota_0, ota_1, ota_2).
// Design contract:
//   1. Hardware PCF8563 RTC (I2C0 @ 0x51) and ESP32 system clock (`time(nullptr)`) ALWAYS store UTC.
//      This matches upstream ESPHome `pcf8563` (`RealTimeClock::utcnow()`) and POSIX `settimeofday`,
//      guaranteeing zero 8-hour jumps when switching across ota_0 <-> ota_1 <-> ota_2.
//   2. Display clocks, quiet hours, and ISO-8601 note timestamps use `localtime_r` driven by the
//      user's configured timezone (`STICKY_TIMEZONE`, SD `/sticky/ota0_config.json`, or BLE/HTTP sync).
//   3. Physical exchange schedules (TWSE 08:55-13:40 & 13:38 Asia/Taipei) are evaluated from true UTC.

#include <Arduino.h>
#ifdef __has_include
#  if __has_include(<Wire.h>)
#    include <Wire.h>
#    define STICKY_TIME_HAS_WIRE 1
#  endif
#endif
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <nvs.h>
#include <nvs_flash.h>
#include <sys/time.h>
#include <time.h>

#include "sticky_board.h"

namespace sticky_time {

// 2024-01-01T00:00:00Z — sanity floor for valid wall-clock epochs (never set in the future).
static constexpr time_t kMinValidEpoch = 1704067200L;
static constexpr const char* kDefaultPosixTz = "CST-8";  // Asia/Taipei (UTC+8)
static constexpr const char* kSharedNvsNs = "sticky_boot";
static constexpr const char* kNvsKeyPosixTz = "posix_tz";

inline bool isPlaceholderOrEmpty(const char* s) {
  if (!s || s[0] == '\0') return true;
  if (s[0] == '$' && s[1] == '{') return true;
  return std::strstr(s, "${") != nullptr;
}

inline bool hasValidPemCert(const char* pem) {
  if (!pem || pem[0] == '\0') return false;
  if (std::strstr(pem, "${") != nullptr) return false;
  return std::strstr(pem, "BEGIN CERTIFICATE") != nullptr;
}

struct TzMapping {
  const char* iana;
  const char* posix;
};

// Maps IANA timezone names, `UTC+N` / `+HH:MM` offsets, or raw POSIX TZ rules into POSIX TZ syntax.
inline const char* toPosixTz(const char* spec, char* customBuf = nullptr, size_t customBufSz = 0) {
  if (isPlaceholderOrEmpty(spec)) return kDefaultPosixTz;
  while (*spec == ' ' || *spec == '\t') ++spec;
  if (*spec == '\0') return kDefaultPosixTz;

  static constexpr TzMapping kMap[] = {
      {"Asia/Taipei", "CST-8"},
      {"Asia/Shanghai", "CST-8"},
      {"Asia/Hong_Kong", "HKT-8"},
      {"Asia/Singapore", "SGT-8"},
      {"Asia/Kuala_Lumpur", "MYT-8"},
      {"Asia/Manila", "PST-8"},
      {"Asia/Makassar", "WITA-8"},
      {"Australia/Perth", "AWST-8"},
      {"Asia/Tokyo", "JST-9"},
      {"Asia/Seoul", "KST-9"},
      {"Asia/Bangkok", "ICT-7"},
      {"Asia/Ho_Chi_Minh", "ICT-7"},
      {"Asia/Jakarta", "WIB-7"},
      {"Asia/Kolkata", "IST-5:30"},
      {"Asia/Dubai", "GST-4"},
      {"UTC", "UTC0"},
      {"Etc/UTC", "UTC0"},
      {"GMT", "GMT0"},
      {"Europe/London", "GMT0BST,M3.5.0/1,M10.5.0"},
      {"Europe/Dublin", "IST-1GMT0,M10.5.0,M3.5.0/1"},
      {"Europe/Lisbon", "WET0WEST,M3.5.0/1,M10.5.0"},
      {"Europe/Berlin", "CET-1CEST,M3.5.0,M10.5.0/3"},
      {"Europe/Paris", "CET-1CEST,M3.5.0,M10.5.0/3"},
      {"Europe/Amsterdam", "CET-1CEST,M3.5.0,M10.5.0/3"},
      {"Europe/Rome", "CET-1CEST,M3.5.0,M10.5.0/3"},
      {"Europe/Madrid", "CET-1CEST,M3.5.0,M10.5.0/3"},
      {"Europe/Zurich", "CET-1CEST,M3.5.0,M10.5.0/3"},
      {"Europe/Athens", "EET-2EEST,M3.5.0/3,M10.5.0/4"},
      {"Europe/Helsinki", "EET-2EEST,M3.5.0/3,M10.5.0/4"},
      {"America/New_York", "EST5EDT,M3.2.0,M11.1.0"},
      {"America/Toronto", "EST5EDT,M3.2.0,M11.1.0"},
      {"America/Chicago", "CST6CDT,M3.2.0,M11.1.0"},
      {"America/Denver", "MST7MDT,M3.2.0,M11.1.0"},
      {"America/Phoenix", "MST7"},
      {"America/Los_Angeles", "PST8PDT,M3.2.0,M11.1.0"},
      {"America/Vancouver", "PST8PDT,M3.2.0,M11.1.0"},
      {"America/Anchorage", "AKST9AKDT,M3.2.0,M11.1.0"},
      {"Pacific/Honolulu", "HST10"},
      {"America/Sao_Paulo", "<-03>3"},
      {"Australia/Sydney", "AEST-10AEDT,M10.1.0,M4.1.0/3"},
      {"Australia/Melbourne", "AEST-10AEDT,M10.1.0,M4.1.0/3"},
      {"Australia/Brisbane", "AEST-10"},
      {"Pacific/Auckland", "NZST-12NZDT,M9.5.0,M4.1.0/3"},
  };
  for (const auto& m : kMap) {
    if (strcasecmp(spec, m.iana) == 0) return m.posix;
  }

  // Handle ISO offset strings like "+08:00", "-05:00", "UTC+8", "UTC-5:30" (note POSIX sign inversion!)
  const char* p = spec;
  if (strncasecmp(p, "UTC", 3) == 0 && (p[3] == '+' || p[3] == '-')) p += 3;
  if (p[0] == '+' || p[0] == '-') {
    static char sFallbackBuf[32] = "";
    char* outBuf = (customBuf && customBufSz >= 16) ? customBuf : sFallbackBuf;
    const size_t outSz = (customBuf && customBufSz >= 16) ? customBufSz : sizeof(sFallbackBuf);
    const char isoSign = p[0];
    int hh = 0, mm = 0;
    if (std::sscanf(p + 1, "%d:%d", &hh, &mm) >= 1 && hh >= 0 && hh <= 14 && mm >= 0 && mm < 60) {
      const char posixSign = (isoSign == '+') ? '-' : '+';
      if (mm > 0) {
        std::snprintf(outBuf, outSz, "<%c%02d%02d>%c%d:%02d", isoSign, hh, mm, posixSign, hh, mm);
      } else {
        std::snprintf(outBuf, outSz, "<%c%02d>%c%d", isoSign, hh, posixSign, hh);
      }
      return outBuf;
    }
  }

  // If no '/' is present, treat as an already-valid POSIX TZ string (e.g. "CST-8", "JST-9", "EST5EDT...")
  if (std::strchr(spec, '/') == nullptr) {
    return spec;
  }
  return kDefaultPosixTz;
}

inline bool savePosixTzToNvs(const char* posixTz) {
  if (isPlaceholderOrEmpty(posixTz)) return false;
  esp_err_t err = nvs_flash_init();
  if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    nvs_flash_erase();
    nvs_flash_init();
  }
  nvs_handle_t h = 0;
  if (nvs_open(kSharedNvsNs, NVS_READWRITE, &h) != ESP_OK) return false;
  char prev[44] = "";
  size_t len = sizeof(prev);
  const bool same = (nvs_get_str(h, kNvsKeyPosixTz, prev, &len) == ESP_OK && std::strcmp(prev, posixTz) == 0);
  if (!same) {
    nvs_set_str(h, kNvsKeyPosixTz, posixTz);
    nvs_commit(h);
  }
  nvs_close(h);
  return true;
}

inline bool loadPosixTzFromNvs(char* outBuf, size_t outSz) {
  if (!outBuf || outSz == 0) return false;
  esp_err_t err = nvs_flash_init();
  if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    nvs_flash_erase();
    nvs_flash_init();
  }
  nvs_handle_t h = 0;
  if (nvs_open(kSharedNvsNs, NVS_READONLY, &h) != ESP_OK) return false;
  size_t len = outSz;
  const esp_err_t gerr = nvs_get_str(h, kNvsKeyPosixTz, outBuf, &len);
  nvs_close(h);
  return gerr == ESP_OK && outBuf[0] != '\0';
}

inline const char* applyTimeZone(const char* spec, char* outPosixBuf = nullptr, size_t outPosixSz = 0,
                                 bool persistSharedNvs = false) {
  char tmp[32] = "";
  const char* posix = toPosixTz(spec, tmp, sizeof(tmp));
  setenv("TZ", posix, 1);
  tzset();
  if (persistSharedNvs) {
    savePosixTzToNvs(posix);
  }
  if (outPosixBuf && outPosixSz > 0) {
    std::snprintf(outPosixBuf, outPosixSz, "%s", posix);
  }
  return outPosixBuf ? outPosixBuf : posix;
}

inline const char* bootInitTimezone(const char* compileFallbackSpec = "Asia/Taipei",
                                    char* outPosixBuf = nullptr, size_t outPosixSz = 0) {
  char nvsPosix[44] = "";
  if (loadPosixTzFromNvs(nvsPosix, sizeof(nvsPosix))) {
    return applyTimeZone(nvsPosix, outPosixBuf, outPosixSz, false);
  }
  return applyTimeZone(compileFallbackSpec, outPosixBuf, outPosixSz, false);
}

inline void ensureTimeZoneApplied(const char* fallbackSpec) {
  char nvsPosix[44] = "";
  if (loadPosixTzFromNvs(nvsPosix, sizeof(nvsPosix))) {
    applyTimeZone(nvsPosix);
    return;
  }
  const char* cur = std::getenv("TZ");
  if (!cur || cur[0] == '\0') {
    if (!isPlaceholderOrEmpty(fallbackSpec)) {
      applyTimeZone(fallbackSpec);
    }
  }
}

// Pure proleptic Gregorian UTC fields -> Unix epoch (thread-safe `timegm` without mutating TZ).
inline time_t utcFieldsToEpoch(int year, int month, int day, int hour, int minute, int second) {
  if (year < 2024 || month < 1 || month > 12 || day < 1 || day > 31) return 0;
  int y = year;
  int m = month;
  y -= (m <= 2) ? 1 : 0;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + static_cast<unsigned>(day) - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  const int64_t days = static_cast<int64_t>(era) * 146097 + static_cast<int64_t>(doe) - 719468;
  const int64_t secs = days * 86400LL + hour * 3600LL + minute * 60LL + second;
  return (secs >= static_cast<int64_t>(kMinValidEpoch)) ? static_cast<time_t>(secs) : 0;
}

inline uint8_t bcdToDec(uint8_t v) { return static_cast<uint8_t>(((v >> 4) * 10) + (v & 0x0F)); }
inline uint8_t decToBcd(uint8_t v) { return static_cast<uint8_t>(((v / 10) << 4) | (v % 10)); }

#ifdef STICKY_TIME_HAS_WIRE
// Direct I2C0 PCF8563 (@0x51) UTC reader/writer so ota_0, ota_1 (ESPHome), and ota_2 share UTC cleanly.
inline time_t readPcf8563Utc(TwoWire& wire = Wire) {
  wire.beginTransmission(sticky_board::kI2cAddrRtc);
  wire.write(0x02);
  if (wire.endTransmission(false) != 0) return 0;
  if (wire.requestFrom(static_cast<int>(sticky_board::kI2cAddrRtc), 7) != 7) return 0;
  uint8_t r[7];
  for (int i = 0; i < 7; ++i) r[i] = static_cast<uint8_t>(wire.read());
  // Note: PCF8563 VL bit (r[0] & 0x80) may stay set until first write; check year >= 2024 instead.
  const int sec = bcdToDec(r[0] & 0x7F);
  const int min = bcdToDec(r[1] & 0x7F);
  const int hr = bcdToDec(r[2] & 0x3F);
  const int day = bcdToDec(r[3] & 0x3F);
  const int mon = bcdToDec(r[5] & 0x1F);
  const int yr = ((r[5] & 0x80) ? 1900 : 2000) + bcdToDec(r[6]);
  return utcFieldsToEpoch(yr, mon, day, hr, min, sec);
}

inline bool writePcf8563Utc(time_t utcEpoch, TwoWire& wire = Wire) {
  if (utcEpoch < kMinValidEpoch) return false;
  struct tm u{};
  if (!gmtime_r(&utcEpoch, &u)) return false;
  wire.beginTransmission(sticky_board::kI2cAddrRtc);
  wire.write(0x02);
  wire.write(decToBcd(static_cast<uint8_t>(u.tm_sec)));  // clears VL bit
  wire.write(decToBcd(static_cast<uint8_t>(u.tm_min)));
  wire.write(decToBcd(static_cast<uint8_t>(u.tm_hour)));
  wire.write(decToBcd(static_cast<uint8_t>(u.tm_mday)));
  wire.write(static_cast<uint8_t>(u.tm_wday & 0x07));
  wire.write(decToBcd(static_cast<uint8_t>(u.tm_mon + 1)));
  wire.write(decToBcd(static_cast<uint8_t>((u.tm_year + 1900) % 100)));
  return wire.endTransmission() == 0;
}

inline time_t syncSystemClockFromPcf8563(TwoWire& wire = Wire) {
  const time_t ep = readPcf8563Utc(wire);
  if (ep >= kMinValidEpoch) {
    struct timeval tv{ep, 0};
    settimeofday(&tv, nullptr);
  }
  return ep;
}
#endif

// Compute local UTC offset in seconds for a given UTC epoch using active `TZ`.
inline int localUtcOffsetSeconds(time_t utcEpoch) {
  struct tm loc{};
  struct tm gmt{};
  if (!localtime_r(&utcEpoch, &loc) || !gmtime_r(&utcEpoch, &gmt)) return 8 * 3600;
  const time_t locAsUtc = utcFieldsToEpoch(
      loc.tm_year + 1900, loc.tm_mon + 1, loc.tm_mday, loc.tm_hour, loc.tm_min, loc.tm_sec);
  const time_t gmtAsUtc = utcFieldsToEpoch(
      gmt.tm_year + 1900, gmt.tm_mon + 1, gmt.tm_mday, gmt.tm_hour, gmt.tm_min, gmt.tm_sec);
  if (locAsUtc == 0 || gmtAsUtc == 0) return 8 * 3600;
  return static_cast<int>(locAsUtc - gmtAsUtc);
}

inline void formatIso8601Local(time_t utcEpoch, char* out, size_t outSz) {
  if (!out || outSz == 0) return;
  struct tm loc{};
  if (utcEpoch >= kMinValidEpoch && localtime_r(&utcEpoch, &loc)) {
    const int offSec = localUtcOffsetSeconds(utcEpoch);
    const char sign = (offSec >= 0) ? '+' : '-';
    const int absMin = std::abs(offSec) / 60;
    std::snprintf(out, outSz, "%04d-%02d-%02dT%02d:%02d:%02d%c%02d:%02d",
                  loc.tm_year + 1900, loc.tm_mon + 1, loc.tm_mday,
                  loc.tm_hour, loc.tm_min, loc.tm_sec,
                  sign, absMin / 60, absMin % 60);
  } else {
    std::snprintf(out, outSz, "1970-01-01T00:00:00+00:00");
  }
}

// Physical TWSE market window (Mon-Fri 08:55..13:40 Asia/Taipei = UTC+8), independent of user display TZ.
inline bool isTwMarketHoursUtc(time_t utcEpoch) {
  if (utcEpoch < kMinValidEpoch) return false;
  const time_t twEpoch = utcEpoch + 8 * 3600;
  struct tm tw{};
  if (!gmtime_r(&twEpoch, &tw)) return false;
  return sticky_board::isTwMarketHours(
      static_cast<uint16_t>(tw.tm_year + 1900),
      static_cast<uint8_t>(tw.tm_wday),
      static_cast<uint8_t>(tw.tm_hour),
      static_cast<uint8_t>(tw.tm_min));
}

// Physical TWSE post-settlement clean freeze window (Mon-Fri 13:38..13:45 Asia/Taipei).
inline bool isTwCloseFreezeWindowUtc(time_t utcEpoch, uint32_t* outTaipeiYmd = nullptr) {
  if (utcEpoch < kMinValidEpoch) return false;
  const time_t twEpoch = utcEpoch + 8 * 3600;
  struct tm tw{};
  if (!gmtime_r(&twEpoch, &tw)) return false;
  if (outTaipeiYmd) {
    *outTaipeiYmd = static_cast<uint32_t>(tw.tm_year + 1900) * 10000U +
                    static_cast<uint32_t>(tw.tm_mon + 1) * 100U +
                    static_cast<uint32_t>(tw.tm_mday);
  }
  return tw.tm_wday >= 1 && tw.tm_wday <= 5 && tw.tm_hour == 13 && tw.tm_min >= 38 && tw.tm_min <= 45;
}

}  // namespace sticky_time
