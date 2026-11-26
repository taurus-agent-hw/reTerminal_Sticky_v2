#pragma once

// Lightweight high-speed MicroSD shared storage bridge for ota_0
// (ota_2 uses CrossMux/CrossPoint's native SdFat HalStorage; both share /sticky/ & /notes/ paths).
// Protects shared SPI2 (SCK=13, MOSI=14, MISO=12) against EPD (CS=15) contention.

#include <Arduino.h>
#include <FS.h>
#include <SD.h>
#include <SPI.h>
#include <driver/gpio.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "sticky_board.h"

#if __has_include(<ArduinoJson.h>)
#include <ArduinoJson.h>
#define STICKY_SD_HAS_JSON 1
#else
#define STICKY_SD_HAS_JSON 0
#endif

namespace sticky_sd_bridge {

static constexpr uint32_t kSdSpiFreqHz = 20000000;  // 20MHz high-speed SPI2
static constexpr const char* kSharedDir = "/sticky";
static constexpr const char* kNotesRootDir = "/notes";
static constexpr const char* kNotesQueueDir = "/notes/queue";
static constexpr const char* kNotesArchiveDir = "/notes/archive";
static constexpr const char* kOta0ConfigPath = "/sticky/ota0_config.json";
static constexpr const char* kWifiProfilesPath = "/sticky/wifi_profiles.json";
static constexpr const char* kNoticeLatestPath = "/sticky/notice_latest.json";
static constexpr const char* kUsbStandbyPath = "/sticky/usb_standby.bin";

struct Ota0Preferences {
  uint16_t rotateSec = 20;
  uint8_t defaultPage = 0;
  bool imuTapWake = false;
  uint8_t quietStartHour = 22;
  uint8_t quietEndHour = 7;
  char timezone[48] = "";
  char locale[16] = "";
};

class ScopedSdMount {
 public:
  ScopedSdMount() {
    static constexpr int kSdPins[] = {
        sticky_board::kPinSdCs,    sticky_board::kPinSdPwrEn, sticky_board::kPinSdCdDet,
        sticky_board::kPinSpiMiso, sticky_board::kPinSpiSck,   sticky_board::kPinSpiMosi,
        sticky_board::kPinEpdCs,
    };
    for (int p : kSdPins) {
      gpio_hold_dis(static_cast<gpio_num_t>(p));
    }

    sticky_board::deselectSpiSlaves();
    const bool cdInserted = sticky_board::isSdCardDetectLow();
    pinMode(sticky_board::kPinSdPwrEn, OUTPUT);
    digitalWrite(sticky_board::kPinSdPwrEn, HIGH);
    delay(cdInserted ? 45 : 15);

    const int maxAttempts = cdInserted ? 3 : 1;
    static constexpr uint32_t kFreqs[3] = {kSdSpiFreqHz, 12000000u, 8000000u};
    for (int attempt = 0; attempt < maxAttempts; ++attempt) {
      SPI.begin(sticky_board::kPinSpiSck, sticky_board::kPinSpiMiso, sticky_board::kPinSpiMosi);
      sticky_board::deselectSpiSlaves();
      SPI.beginTransaction(SPISettings(400000u, MSBFIRST, SPI_MODE0));
      for (int i = 0; i < 10; ++i) SPI.transfer(0xFF);
      SPI.endTransaction();

      mounted_ = SD.begin(sticky_board::kPinSdCs, SPI, kFreqs[attempt]);
      if (mounted_) break;
      SD.end();
      sticky_board::deselectSpiSlaves();
      if (attempt + 1 < maxAttempts) {
        digitalWrite(sticky_board::kPinSdPwrEn, LOW);
        delay(45);
        digitalWrite(sticky_board::kPinSdPwrEn, HIGH);
        delay(45);
      }
    }
    if (!mounted_) {
      digitalWrite(sticky_board::kPinSdPwrEn, LOW);
    }
  }

  ~ScopedSdMount() {
    if (mounted_) {
      SD.end();
    }
    sticky_board::deselectSpiSlaves();
    digitalWrite(sticky_board::kPinSdPwrEn, LOW);
  }

  bool ok() const { return mounted_; }

 private:
  bool mounted_ = false;
};

inline bool readTextFile(const char* path, std::string& out, const size_t maxBytes = 16384) {
  out.clear();
  ScopedSdMount sd;
  if (!sd.ok() || !SD.exists(path)) return false;
  File f = SD.open(path, FILE_READ);
  if (!f || f.isDirectory()) return false;
  const size_t sz = std::min<size_t>(f.size(), maxBytes);
  out.resize(sz);
  const size_t got = (sz > 0) ? f.read(reinterpret_cast<uint8_t*>(&out[0]), sz) : 0;
  f.close();
  out.resize(got);
  return got > 0;
}

inline bool writeTextFile(const char* path, const char* data, const size_t len) {
  ScopedSdMount sd;
  if (!sd.ok()) return false;
  if (!SD.exists(kSharedDir)) SD.mkdir(kSharedDir);
  if (!SD.exists(kNotesRootDir)) SD.mkdir(kNotesRootDir);
  if (!SD.exists(kNotesQueueDir)) SD.mkdir(kNotesQueueDir);
  if (!SD.exists(kNotesArchiveDir)) SD.mkdir(kNotesArchiveDir);
  const std::string tmpPath = std::string(path) + ".tmp";
  File f = SD.open(tmpPath.c_str(), FILE_WRITE);
  if (!f) return false;
  const size_t written = f.write(reinterpret_cast<const uint8_t*>(data), len);
  f.flush();
  f.close();
  if (written != len) {
    SD.remove(tmpPath.c_str());
    return false;
  }
  if (SD.exists(path)) SD.remove(path);
  return SD.rename(tmpPath.c_str(), path);
}

inline bool readBinaryExact(const char* path, uint8_t* dst, const size_t expectedBytes) {
  if (!dst || expectedBytes == 0) return false;
  ScopedSdMount sd;
  if (!sd.ok() || !SD.exists(path)) return false;
  File f = SD.open(path, FILE_READ);
  if (!f || f.isDirectory() || f.size() != expectedBytes) {
    if (f) f.close();
    return false;
  }
  size_t total = 0;
  while (total < expectedBytes) {
    const int n = f.read(dst + total, expectedBytes - total);
    if (n <= 0) break;
    total += static_cast<size_t>(n);
  }
  f.close();
  return total == expectedBytes;
}

inline bool writeBinaryExact(const char* path, const uint8_t* data, const size_t len) {
  if (!path || !data || len == 0) return false;
  ScopedSdMount sd;
  if (!sd.ok()) return false;
  if (!SD.exists(kSharedDir)) SD.mkdir(kSharedDir);
  const std::string tmpPath = std::string(path) + ".tmp";
  File f = SD.open(tmpPath.c_str(), FILE_WRITE);
  if (!f) return false;
  const size_t written = f.write(data, len);
  f.flush();
  f.close();
  if (written != len) {
    SD.remove(tmpPath.c_str());
    return false;
  }
  if (SD.exists(path)) SD.remove(path);
  return SD.rename(tmpPath.c_str(), path);
}

inline bool removeFileIfExists(const char* path) {
  if (!path) return false;
  ScopedSdMount sd;
  if (!sd.ok()) return false;
  if (!SD.exists(path)) return true;
  return SD.remove(path);
}

#if STICKY_SD_HAS_JSON
inline bool loadOta0Preferences(Ota0Preferences& out) {
  std::string raw;
  if (!readTextFile(kOta0ConfigPath, raw, 4096)) return false;
  JsonDocument doc;
  if (deserializeJson(doc, raw) != DeserializationError::Ok) return false;
  out.rotateSec = static_cast<uint16_t>(std::max<int>(0, std::min<int>(600, doc["rotate_sec"] | 20)));
  out.defaultPage = static_cast<uint8_t>(std::max<int>(0, std::min<int>(3, doc["default_page"] | 0)));
  out.imuTapWake = doc["imu_tap_wake"] | false;
  out.quietStartHour = static_cast<uint8_t>(std::max<int>(0, std::min<int>(23, doc["quiet_start_hour"] | 22)));
  out.quietEndHour = static_cast<uint8_t>(std::max<int>(0, std::min<int>(23, doc["quiet_end_hour"] | 7)));
  const char* tz = doc["timezone"] | (doc["tz"] | "");
  snprintf(out.timezone, sizeof(out.timezone), "%s", tz);
  const char* loc = doc["locale"] | (doc["lang"] | "");
  snprintf(out.locale, sizeof(out.locale), "%s", loc);
  return true;
}

inline bool loadWifiProfiles(std::vector<std::pair<std::string, std::string>>& out) {
  std::string raw;
  if (!readTextFile(kWifiProfilesPath, raw, 8192)) return false;
  JsonDocument doc;
  if (deserializeJson(doc, raw) != DeserializationError::Ok) return false;
  JsonArrayConst arr = doc.is<JsonArrayConst>() ? doc.as<JsonArrayConst>() : doc["networks"].as<JsonArrayConst>();
  if (arr.isNull()) return false;
  size_t added = 0;
  for (JsonVariantConst v : arr) {
    const char* ssid = v["ssid"] | "";
    const char* pass = v["pass"] | (v["password"] | "");
    if (ssid[0] != '\0') {
      out.emplace_back(ssid, pass);
      ++added;
    }
  }
  return added > 0;
}

inline bool readLatestNotice(char* titleOut, size_t titleSz, char* tsOut, size_t tsSz,
                             char* bodyOut, size_t bodySz, uint32_t& outSeq) {
  std::string raw;
  if (!readTextFile(kNoticeLatestPath, raw, 4096)) return false;
  JsonDocument doc;
  if (deserializeJson(doc, raw) != DeserializationError::Ok) return false;
  outSeq = doc["seq"] | 0u;
  const char* t = doc["title"] | "";
  const char* ts = doc["ts"] | "";
  const char* b = doc["body"] | "";
  if (b[0] == '\0') return false;
  if (titleOut && titleSz > 0) snprintf(titleOut, titleSz, "%s", t[0] ? t : "最新通知");
  if (tsOut && tsSz > 0) snprintf(tsOut, tsSz, "%s", ts);
  if (bodyOut && bodySz > 0) snprintf(bodyOut, bodySz, "%s", b);
  return true;
}
#endif

}  // namespace sticky_sd_bridge
