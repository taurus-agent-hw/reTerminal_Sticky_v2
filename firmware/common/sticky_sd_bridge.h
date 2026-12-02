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
#include "sticky_voice_note_core.h"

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
static constexpr const char* kNotesMemosDir = "/notes/memos";
static constexpr const char* kMemosJsonPath = "/notes/memos/memos.json";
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
  bool clockQuietPause = false;  // Pause clock ticks at night under Balanced mode (default false = 24h clock)
  uint32_t prefsRev = 0;         // Monotonic NVS revision to prevent stale SD overwrite on slot switch
  uint8_t sleepMode = 0;         // 0=Calendar (Style 2), 1=Custom Image
  uint8_t clockView = 0;         // 0=Pure Clock, 1=Memo View
  uint8_t clockSceneMode = 0;    // 0=Nordic Cabin, 1=SD Scene, 2=Photo Watch
  uint8_t carouselMode = 0;      // 0=Market hours only (skip weekends/holidays), 1=24h when plugged, 2=OFF (stay on page)
  bool use12h = false;           // false=24H, true=12H
  bool tempUnitF = false;        // false=Celsius, true=Fahrenheit
  float thermalCompC = -1.8f;    // USB charging thermal offset (-5.0..+2.0 C)
  bool faceDownSleep = true;     // IMU face-down quick sleep
  uint8_t clockScrubMin = 10;    // 10, 30, or 60 min 4G full clean cadence
  uint8_t lowBatCutoffPct = 5;   // 5, 10, or 15% critical low-battery deep sleep cutoff
  bool dayIncludeClock = false;  // Include Page 0 in daytime stock rotation
  uint8_t powerProfile = 1;      // 0=Eco, 1=Balanced, 2=Active
  bool flip180 = false;          // Active 180-degree display/touch flip state
  uint8_t rotMode = 0;           // 0=Auto4Way, 1=Auto0/180, 2=Lock0, 3=Lock90, 4=Lock180, 5=Lock270
  uint8_t activeRot = 0;         // Last active rotation 0=0, 1=90, 2=180, 3=270
  bool quietEnabled = true;      // Quiet hours mute (22:00-07:00)
  bool buzzerEnabled = true;     // Global buzzer sound feedback enable/disable
  bool fastSwitch = false;       // Skip 2-4s transition card when switching OS
  bool vadAutoStop = false;      // Optional trailing-silence auto-stop (default OFF)
  float latDeg = 25.0330f;       // Latitude for NOAA sunrise/sunset
  float lonDeg = 121.5654f;      // Longitude for NOAA sunrise/sunset
  bool apHidden = false;
  char apSsid[33] = "";
  char apPassword[65] = "";
  char noteUrl[160] = "";
  char bleSyncUrl[160] = "";
  char noteToken[96] = "";
  char timezone[48] = "";
  char locale[16] = "";
};

struct MemoItem {
  char id[48] = "";
  char ts[24] = "";
  char title[56] = "";
  char body[320] = "";
  char source[16] = "";
  bool uploaded = true;
};

namespace detail {
inline int& sdMountDepth() {
  static int sDepth = 0;
  return sDepth;
}
inline bool& sdMountOk() {
  static bool sOk = false;
  return sOk;
}
inline uint32_t& sdErrorCount() {
  static uint32_t sErr = 0;
  return sErr;
}
}  // namespace detail

inline uint32_t getSdErrorCount() {
  return detail::sdErrorCount();
}

class ScopedSdMount {
 public:
  ScopedSdMount() {
    int& depth = detail::sdMountDepth();
    bool& okFlag = detail::sdMountOk();
    if (depth > 0) {
      ++depth;
      mounted_ = okFlag;
      return;
    }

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
    bool ok = false;
    for (int attempt = 0; attempt < maxAttempts; ++attempt) {
      SPI.begin(sticky_board::kPinSpiSck, sticky_board::kPinSpiMiso, sticky_board::kPinSpiMosi);
      sticky_board::deselectSpiSlaves();
      SPI.beginTransaction(SPISettings(400000u, MSBFIRST, SPI_MODE0));
      for (int i = 0; i < 10; ++i) SPI.transfer(0xFF);
      SPI.endTransaction();

      ok = SD.begin(sticky_board::kPinSdCs, SPI, kFreqs[attempt]);
      if (ok) break;
      SD.end();
      sticky_board::deselectSpiSlaves();
      if (attempt + 1 < maxAttempts) {
        digitalWrite(sticky_board::kPinSdPwrEn, LOW);
        delay(150);  // Full RC discharge to release latched SD controller
        digitalWrite(sticky_board::kPinSdPwrEn, HIGH);
        delay(60);
      }
    }
    if (!ok) {
      ++detail::sdErrorCount();
      digitalWrite(sticky_board::kPinSdPwrEn, LOW);
    }
    okFlag = ok;
    mounted_ = ok;
    depth = 1;
  }

  ~ScopedSdMount() {
    int& depth = detail::sdMountDepth();
    bool& okFlag = detail::sdMountOk();
    if (depth > 0) --depth;
    if (depth == 0) {
      if (okFlag) {
        SD.end();
      }
      okFlag = false;
      sticky_board::deselectSpiSlaves();
      digitalWrite(sticky_board::kPinSdPwrEn, LOW);
    }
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

inline void ensureLayoutDirsUnlocked() {
  if (!SD.exists(kSharedDir)) SD.mkdir(kSharedDir);
  if (!SD.exists(kNotesRootDir)) SD.mkdir(kNotesRootDir);
  if (!SD.exists(kNotesQueueDir)) SD.mkdir(kNotesQueueDir);
  if (!SD.exists(kNotesArchiveDir)) SD.mkdir(kNotesArchiveDir);
  if (!SD.exists(kNotesMemosDir)) SD.mkdir(kNotesMemosDir);
}

inline bool writeTextFile(const char* path, const char* data, const size_t len) {
  ScopedSdMount sd;
  if (!sd.ok()) return false;
  ensureLayoutDirsUnlocked();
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

inline bool appendTextFile(const char* path, const char* data, const size_t len) {
  ScopedSdMount sd;
  if (!sd.ok()) return false;
  ensureLayoutDirsUnlocked();
  File f = SD.open(path, FILE_APPEND);
  if (!f) return false;
  const size_t written = f.write(reinterpret_cast<const uint8_t*>(data), len);
  f.flush();
  f.close();
  return written == len;
}

inline bool writeChunkedWavToSd(const char* path, const sticky_voice_core::ChunkedWavBuffer& wav) {
  if (!path || wav.pcmSamples() == 0) return false;
  ScopedSdMount sd;
  if (!sd.ok()) return false;
  ensureLayoutDirsUnlocked();
  const std::string tmpPath = std::string(path) + ".tmp";
  File f = SD.open(tmpPath.c_str(), FILE_WRITE);
  if (!f) return false;
  uint8_t buf[4096];
  const size_t total = wav.totalWavBytes();
  size_t off = 0;
  bool ok = true;
  while (off < total) {
    const size_t n = wav.readWavSlice(off, buf, sizeof(buf));
    if (n == 0 || f.write(buf, n) != n) {
      ok = false;
      break;
    }
    off += n;
  }
  f.flush();
  f.close();
  if (!ok) {
    SD.remove(tmpPath.c_str());
    return false;
  }
  if (SD.exists(path)) SD.remove(path);
  return SD.rename(tmpPath.c_str(), path);
}

inline int countQueuedWavs(std::vector<std::string>* outBasenames = nullptr) {
  if (outBasenames) outBasenames->clear();
  ScopedSdMount sd;
  if (!sd.ok() || !SD.exists(kNotesQueueDir)) return 0;
  File dir = SD.open(kNotesQueueDir);
  if (!dir || !dir.isDirectory()) return 0;
  int count = 0;
  while (File entry = dir.openNextFile()) {
    if (!entry.isDirectory()) {
      std::string name = entry.name();
      const size_t slash = name.find_last_of('/');
      if (slash != std::string::npos) name = name.substr(slash + 1);
      if (name.size() > 4 && name.compare(name.size() - 4, 4, ".wav") == 0) {
        ++count;
        if (outBasenames) outBasenames->push_back(name);
      }
    }
    entry.close();
  }
  dir.close();
  return count;
}

inline bool archiveQueuePair(const std::string& wavName) {
  if (wavName.size() <= 4) return false;
  const std::string stem = wavName.substr(0, wavName.size() - 4);
  const std::string srcWav = std::string(kNotesQueueDir) + "/" + wavName;
  const std::string srcJson = std::string(kNotesQueueDir) + "/" + stem + ".json";
  const std::string dstWav = std::string(kNotesArchiveDir) + "/" + wavName;
  const std::string dstJson = std::string(kNotesArchiveDir) + "/" + stem + ".json";
  ScopedSdMount sd;
  if (!sd.ok()) return false;
  ensureLayoutDirsUnlocked();
  if (SD.exists(dstWav.c_str())) SD.remove(dstWav.c_str());
  const bool moved = SD.rename(srcWav.c_str(), dstWav.c_str());
  if (moved && SD.exists(srcJson.c_str())) {
    if (SD.exists(dstJson.c_str())) SD.remove(dstJson.c_str());
    SD.rename(srcJson.c_str(), dstJson.c_str());
  }
  return moved;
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
  const std::string pStr(path);
  for (size_t i = 1; i < pStr.size(); ++i) {
    if (pStr[i] == '/') {
      const std::string sub = pStr.substr(0, i);
      if (!sub.empty() && !SD.exists(sub.c_str())) SD.mkdir(sub.c_str());
    }
  }
  const std::string tmpPath = pStr + ".tmp";
  if (SD.exists(tmpPath.c_str())) SD.remove(tmpPath.c_str());
  File f = SD.open(tmpPath.c_str(), FILE_WRITE);
  if (f) {
    const size_t written = f.write(data, len);
    f.flush();
    f.close();
    if (written == len) {
      if (SD.exists(path)) SD.remove(path);
      if (SD.rename(tmpPath.c_str(), path)) return true;
    }
    SD.remove(tmpPath.c_str());
  }
  // Fallback direct write if FAT32 rename failed
  if (SD.exists(path)) SD.remove(path);
  File fd = SD.open(path, FILE_WRITE);
  if (!fd) return false;
  const size_t w2 = fd.write(data, len);
  fd.flush();
  fd.close();
  return w2 == len;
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
  out.clockQuietPause = doc["clock_quiet_pause"] | false;
  out.prefsRev = doc["prefs_rev"] | 0u;
  const char* sm = doc["sleep_mode"] | "";
  if (doc["sleep_mode"].is<int>()) {
    out.sleepMode = ((doc["sleep_mode"] | 0) == 1) ? 1 : 0;
  } else if (strcmp(sm, "image") == 0 || strcmp(sm, "custom") == 0) {
    out.sleepMode = 1;
  } else {
    out.sleepMode = 0;
  }
  out.clockView = static_cast<uint8_t>(((doc["clock_view"] | 0) == 1) ? 1 : 0);
  out.clockSceneMode = static_cast<uint8_t>(std::max<int>(0, std::min<int>(2, doc["clock_scene"] | 0)));
  out.carouselMode = static_cast<uint8_t>(std::max<int>(0, std::min<int>(2, doc["carousel_mode"] | 0)));
  out.use12h = doc["use_12h"] | false;
  out.tempUnitF = doc["temp_unit_f"] | false;
  out.thermalCompC = std::max(-5.0f, std::min(2.0f, static_cast<float>(doc["thermal_comp_c"] | -1.8f)));
  out.faceDownSleep = doc["face_down_sleep"] | true;
  {
    const int sm = doc["clock_scrub_min"] | 10;
    out.clockScrubMin = (sm == 30 || sm == 60) ? static_cast<uint8_t>(sm) : 10u;
  }
  {
    const int lb = doc["low_bat_pct"] | 5;
    out.lowBatCutoffPct = (lb == 10 || lb == 15) ? static_cast<uint8_t>(lb) : 5u;
  }
  out.dayIncludeClock = doc["day_include_clock"] | false;
  const char* pp = doc["power_profile"] | "";
  if (doc["power_profile"].is<int>()) {
    const int ppi = doc["power_profile"] | 1;
    out.powerProfile = static_cast<uint8_t>(std::max(0, std::min(2, ppi)));
  } else if (strncasecmp(pp, "eco", 3) == 0) {
    out.powerProfile = 0;
  } else if (strncasecmp(pp, "act", 3) == 0) {
    out.powerProfile = 2;
  } else {
    out.powerProfile = 1;
  }
  out.flip180 = doc["flip_180"] | false;
  out.rotMode = static_cast<uint8_t>(std::max<int>(0, std::min<int>(5, doc["rot_mode"] | 0)));
  out.activeRot = static_cast<uint8_t>((doc["active_rot"].isNull() ? (out.flip180 ? 2 : 0) : (doc["active_rot"] | 0)) & 3);
  out.quietEnabled = doc["quiet_enabled"].isNull() ? true : (doc["quiet_enabled"] | true);
  if (!doc["buzzer_enabled"].isNull()) {
    out.buzzerEnabled = doc["buzzer_enabled"] | true;
  } else if (!doc["mute_buzzer"].isNull()) {
    out.buzzerEnabled = !(doc["mute_buzzer"] | false);
  } else {
    out.buzzerEnabled = true;
  }
  out.fastSwitch = doc["fast_switch"] | false;
  out.vadAutoStop = doc["vad_auto_stop"] | false;
  if (!doc["lat"].isNull()) out.latDeg = doc["lat"] | 25.0330f;
  if (!doc["lon"].isNull()) out.lonDeg = doc["lon"] | 121.5654f;
  out.apHidden = doc["ap_hidden"] | false;
  snprintf(out.apSsid, sizeof(out.apSsid), "%s", doc["ap_ssid"] | "");
  snprintf(out.apPassword, sizeof(out.apPassword), "%s", doc["ap_password"] | "");
  snprintf(out.noteUrl, sizeof(out.noteUrl), "%s", doc["note_url"] | "");
  snprintf(out.bleSyncUrl, sizeof(out.bleSyncUrl), "%s", doc["ble_sync_url"] | "");
  snprintf(out.noteToken, sizeof(out.noteToken), "%s", doc["note_token"] | "");
  const char* tz = doc["timezone"] | (doc["tz"] | "");
  snprintf(out.timezone, sizeof(out.timezone), "%s", tz);
  const char* loc = doc["locale"] | (doc["lang"] | "");
  snprintf(out.locale, sizeof(out.locale), "%s", loc);
  return true;
}

inline bool saveOta0Preferences(const Ota0Preferences& cfg) {
  JsonDocument doc;
  doc["rotate_sec"] = cfg.rotateSec;
  doc["default_page"] = cfg.defaultPage;
  doc["imu_tap_wake"] = cfg.imuTapWake;
  doc["quiet_start_hour"] = cfg.quietStartHour;
  doc["quiet_end_hour"] = cfg.quietEndHour;
  doc["clock_quiet_pause"] = cfg.clockQuietPause;
  doc["prefs_rev"] = cfg.prefsRev;
  doc["sleep_mode"] = (cfg.sleepMode == 1) ? "image" : "calendar";
  doc["clock_view"] = cfg.clockView;
  doc["clock_scene"] = cfg.clockSceneMode;
  doc["carousel_mode"] = cfg.carouselMode;
  doc["use_12h"] = cfg.use12h;
  doc["temp_unit_f"] = cfg.tempUnitF;
  doc["thermal_comp_c"] = cfg.thermalCompC;
  doc["face_down_sleep"] = cfg.faceDownSleep;
  doc["clock_scrub_min"] = cfg.clockScrubMin;
  doc["low_bat_pct"] = cfg.lowBatCutoffPct;
  doc["day_include_clock"] = cfg.dayIncludeClock;
  doc["power_profile"] = (cfg.powerProfile == 0) ? "eco" : ((cfg.powerProfile == 2) ? "active" : "balanced");
  doc["flip_180"] = (cfg.activeRot == 2u) || cfg.flip180;
  doc["rot_mode"] = cfg.rotMode;
  doc["active_rot"] = cfg.activeRot;
  doc["quiet_enabled"] = cfg.quietEnabled;
  doc["buzzer_enabled"] = cfg.buzzerEnabled;
  doc["mute_buzzer"] = !cfg.buzzerEnabled;
  doc["fast_switch"] = cfg.fastSwitch;
  doc["vad_auto_stop"] = cfg.vadAutoStop;
  doc["lat"] = cfg.latDeg;
  doc["lon"] = cfg.lonDeg;
  doc["ap_hidden"] = cfg.apHidden;
  if (cfg.apSsid[0] != '\0') doc["ap_ssid"] = cfg.apSsid;
  if (cfg.apPassword[0] != '\0') doc["ap_password"] = cfg.apPassword;
  if (cfg.noteUrl[0] != '\0') doc["note_url"] = cfg.noteUrl;
  if (cfg.bleSyncUrl[0] != '\0') doc["ble_sync_url"] = cfg.bleSyncUrl;
  if (cfg.noteToken[0] != '\0') doc["note_token"] = cfg.noteToken;
  if (cfg.timezone[0] != '\0') doc["timezone"] = cfg.timezone;
  if (cfg.locale[0] != '\0') doc["locale"] = cfg.locale;
  std::string out;
  serializeJsonPretty(doc, out);
  return writeTextFile(kOta0ConfigPath, out.c_str(), out.size());
}

inline bool loadMemosList(std::vector<MemoItem>& out, size_t maxCount = 25) {
  out.clear();
  std::string raw;
  if (!readTextFile(kMemosJsonPath, raw, 24576)) return false;
  JsonDocument doc;
  if (deserializeJson(doc, raw) != DeserializationError::Ok) return false;
  JsonArrayConst arr = doc.is<JsonArrayConst>() ? doc.as<JsonArrayConst>() : doc["memos"].as<JsonArrayConst>();
  if (arr.isNull()) return false;
  for (JsonObjectConst obj : arr) {
    if (out.size() >= maxCount) break;
    MemoItem m;
    snprintf(m.id, sizeof(m.id), "%s", obj["id"] | "");
    snprintf(m.ts, sizeof(m.ts), "%s", obj["ts"] | "");
    snprintf(m.title, sizeof(m.title), "%s", obj["title"] | "語音備忘錄");
    snprintf(m.body, sizeof(m.body), "%s", obj["body"] | "");
    snprintf(m.source, sizeof(m.source), "%s", obj["source"] | "ota0");
    m.uploaded = obj["uploaded"] | true;
    if (m.body[0] != '\0' || m.title[0] != '\0') {
      out.push_back(m);
    }
  }
  return !out.empty();
}

inline bool saveMemosList(const std::vector<MemoItem>& items) {
  JsonDocument doc;
  JsonArray arr = doc.to<JsonArray>();
  for (const auto& m : items) {
    JsonObject obj = arr.add<JsonObject>();
    obj["id"] = m.id;
    obj["ts"] = m.ts;
    obj["title"] = m.title;
    obj["body"] = m.body;
    obj["source"] = m.source;
    obj["uploaded"] = m.uploaded;
  }
  std::string jsonOut;
  serializeJson(doc, jsonOut);
  return writeTextFile(kMemosJsonPath, jsonOut.c_str(), jsonOut.size());
}

inline bool updateMemoOnSd(const char* id, const char* title, const char* body) {
  if (!id || id[0] == '\0') return false;
  std::vector<MemoItem> items;
  if (!loadMemosList(items, 25)) return false;
  bool found = false;
  for (auto& m : items) {
    if (strcmp(m.id, id) == 0) {
      if (title) snprintf(m.title, sizeof(m.title), "%s", title);
      if (body) snprintf(m.body, sizeof(m.body), "%s", body);
      found = true;
      break;
    }
  }
  return found && saveMemosList(items);
}

inline bool deleteMemoOnSd(const char* id) {
  if (!id || id[0] == '\0') return false;
  ScopedSdMount sd;
  if (!sd.ok()) return false;
  std::vector<MemoItem> items;
  if (!loadMemosList(items, 25)) return false;
  const size_t before = items.size();
  items.erase(std::remove_if(items.begin(), items.end(),
                             [&](const MemoItem& cur) { return strcmp(cur.id, id) == 0; }),
              items.end());
  if (items.size() == before) return false;
  // Also purge any un-uploaded offline queue audio/metadata for this memo ID
  const std::string qWav = std::string(kNotesQueueDir) + "/" + id + ".wav";
  const std::string qJson = std::string(kNotesQueueDir) + "/" + id + ".json";
  if (SD.exists(qWav.c_str())) SD.remove(qWav.c_str());
  if (SD.exists(qJson.c_str())) SD.remove(qJson.c_str());
  return saveMemosList(items);
}

inline bool prependMemoToSd(const MemoItem& item, const char* monthYm = nullptr, const char* fullTranscript = nullptr) {
  std::vector<MemoItem> items;
  loadMemosList(items, 24);
  // Deduplicate by id if already queued-then-uploaded
  if (item.id[0] != '\0') {
    items.erase(std::remove_if(items.begin(), items.end(),
                               [&](const MemoItem& cur) { return strcmp(cur.id, item.id) == 0; }),
                items.end());
  }
  items.insert(items.begin(), item);
  if (items.size() > 25) items.resize(25);
  const bool okJson = saveMemosList(items);

  if (monthYm && monthYm[0] != '\0') {
    char mdPath[48];
    snprintf(mdPath, sizeof(mdPath), "%s/%.7s.md", kNotesMemosDir, monthYm);
    std::string md = "\n## ";
    md += item.ts;
    md += " | ";
    md += item.title;
    md += "\n\n";
    md += item.body;
    md += "\n";
    if (fullTranscript && fullTranscript[0] != '\0' && strcmp(fullTranscript, item.body) != 0) {
      md += "\n> ";
      md += fullTranscript;
      md += "\n";
    }
    md += "\n---\n";
    appendTextFile(mdPath, md.c_str(), md.size());
  }
  return okJson;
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

inline bool saveWifiProfiles(const std::vector<std::pair<std::string, std::string>>& profiles) {
  JsonDocument doc;
  JsonArray arr = doc.to<JsonArray>();
  for (const auto& kv : profiles) {
    if (kv.first.empty()) continue;
    JsonObject obj = arr.add<JsonObject>();
    obj["ssid"] = kv.first;
    obj["pass"] = kv.second;
  }
  std::string out;
  serializeJsonPretty(doc, out);
  return writeTextFile(kWifiProfilesPath, out.c_str(), out.size());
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

struct SdDirEntry {
  char name[96] = "";
  uint32_t size = 0;
  bool isDir = false;
};

inline bool ensureDirPath(const char* path) {
  if (!path || path[0] != '/') return false;
  ScopedSdMount sd;
  if (!sd.ok()) return false;
  if (SD.exists(path)) return true;
  std::string cur;
  const std::string target(path);
  for (size_t i = 1; i <= target.size(); ++i) {
    if (i == target.size() || target[i] == '/') {
      cur = target.substr(0, i);
      if (!cur.empty() && !SD.exists(cur.c_str())) {
        SD.mkdir(cur.c_str());
      }
    }
  }
  return SD.exists(path);
}

inline bool listDirectory(const char* dirPath, std::vector<SdDirEntry>& out, size_t maxEntries = 80) {
  out.clear();
  if (!dirPath || dirPath[0] != '/' || strstr(dirPath, "..") != nullptr) return false;
  ScopedSdMount sd;
  if (!sd.ok()) return false;
  if (!SD.exists(dirPath)) return true;
  File dir = SD.open(dirPath);
  if (!dir || !dir.isDirectory()) {
    if (dir) dir.close();
    return false;
  }
  while (out.size() < maxEntries) {
    File entry = dir.openNextFile();
    if (!entry) break;
    const char* rawName = entry.name();
    const char* base = rawName ? strrchr(rawName, '/') : nullptr;
    const char* nm = base ? (base + 1) : (rawName ? rawName : "");
    if (nm[0] != '\0' && nm[0] != '.') {
      SdDirEntry item;
      snprintf(item.name, sizeof(item.name), "%s", nm);
      item.isDir = entry.isDirectory();
      item.size = item.isDir ? 0u : static_cast<uint32_t>(entry.size());
      out.push_back(item);
    }
    entry.close();
  }
  dir.close();
  std::sort(out.begin(), out.end(), [](const SdDirEntry& a, const SdDirEntry& b) {
    if (a.isDir != b.isDir) return a.isDir > b.isDir;
    return strcmp(a.name, b.name) < 0;
  });
  return true;
}

inline bool deleteSdPath(const char* path) {
  if (!path || path[0] != '/' || strcmp(path, "/") == 0 || strstr(path, "..") != nullptr) return false;
  ScopedSdMount sd;
  if (!sd.ok()) return false;
  if (!SD.exists(path)) return false;
  File f = SD.open(path);
  const bool isDir = (f && f.isDirectory());
  if (f) f.close();
  return isDir ? SD.rmdir(path) : SD.remove(path);
}

}  // namespace sticky_sd_bridge
