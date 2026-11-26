#include <Arduino.h>
#include <ArduinoJson.h>
#include <BatteryMonitor.h>
#include <BoardConfig.h>
#include <Buzzer.h>
#include <EnvironmentSensor.h>
#include <FreeInkDisplay.h>
#include <HTTPClient.h>
#include <InputManager.h>
#include <Network.h>
#include <NimBLEDevice.h>
#include <PowerManager.h>
#include <Preferences.h>
#include <Rtc.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <Wire.h>
#include <esp_heap_caps.h>
#include <esp_partition.h>
#include <esp_rom_crc.h>
#include <esp_sleep.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <miniz.h>
#include <sys/time.h>
#include <time.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "sticky_board.h"
#include "sticky_fonts.h"
#include "sticky_gfx.h"
#include "sticky_i18n.h"
#include "sticky_imu.h"
#include "sticky_menu.h"
#include "sticky_multiboot.h"
#include "sticky_sd_bridge.h"
#include "sticky_sleep_image.h"
#include "sticky_time.h"

#if __has_include("sticky_wifi_secrets.h")
#include "sticky_wifi_secrets.h"
#endif

#ifndef STICKY_TIMEZONE
#define STICKY_TIMEZONE "Asia/Taipei"
#endif

#ifndef STICKY_LOCALE
#define STICKY_LOCALE "zh-TW"
#endif

#ifndef STICKY_WIFI_SSID_1
#define STICKY_WIFI_SSID_1 ""
#define STICKY_WIFI_PASS_1 ""
#define STICKY_WIFI_PASS_1_ALT ""
#define STICKY_WIFI_SSID_2 ""
#define STICKY_WIFI_PASS_2 ""
#define STICKY_NOTE_URL ""
#define STICKY_NOTE_TOKEN ""
#define STICKY_ROOT_CA ""
#endif

#ifndef STICKY_BLE_SYNC_URL
#define STICKY_BLE_SYNC_URL ""
#endif

SET_LOOP_TASK_STACK_SIZE(32768);

namespace {

constexpr uint32_t kUartBaud = 921600;
constexpr size_t kFrame1BitSize = 48000;   // 800 * 480 / 8
constexpr size_t kFrame4GraySize = 96000;  // 48000 LSB + 48000 MSB
constexpr size_t kMaxPayload = 100000;

constexpr char kServiceUuid[] = "7e570001-6b61-4d42-9c31-535449434b59";
constexpr char kRxCharUuid[] = "7e570002-6b61-4d42-9c31-535449434b59";
constexpr char kTxCharUuid[] = "7e570003-6b61-4d42-9c31-535449434b59";

enum class RunMode : uint8_t {
  BleDashboard = 0,
  UsbDisplay = 1,
};

enum CmdType : uint8_t {
  CMD_PING = 0x01,
  CMD_BW_RAW = 0x02,
  CMD_BW_ZLIB = 0x03,
  CMD_GRAY4_ZLIB = 0x04,
  CMD_CLEAR = 0x05,
  CMD_OPEN_MENU = 0x06,
  CMD_EXIT = 0x07,
  CMD_SET_SLEEP_IMG = 0x08,
  CMD_CLEAR_SLEEP_IMG = 0x09,
};

enum EventType : uint8_t {
  EVT_TOUCH_TAP = 0x01,
  EVT_TOUCH_DOWN = 0x02,
  EVT_TOUCH_UP = 0x03,
  EVT_BTN_PRESS = 0x04,
  EVT_ACK = 0x05,
  EVT_PONG = 0x06,
  EVT_ORIENTATION = 0x07,
};

struct __attribute__((packed)) FrameHdr {
  uint8_t magic[4];  // "STKY"
  uint8_t cmd;
  uint8_t flags;     // bit0=HALF, bit1=FULL (default FAST)
  uint16_t x;
  uint16_t y;
  uint16_t w;
  uint16_t h;
  uint32_t len;
  uint32_t crc32;
};

struct __attribute__((packed)) EventPkt {
  uint8_t magic[4];  // "EVNT"
  uint8_t type;
  uint8_t code;
  uint16_t x;
  uint16_t y;
  uint16_t batPct;
  uint32_t seq;
};

struct StockEntry {
  char code[16];
  char name[48];
  char price[24];
  char change[32];
};

struct StockPageData {
  char title[48];
  char subtitle[64];
  char updatedAt[24];
  StockEntry items[4];
};

freeink::FreeInkDisplay display(
    sticky_board::kPinSpiSck, sticky_board::kPinSpiMosi, sticky_board::kPinEpdCs,
    sticky_board::kPinEpdDc, sticky_board::kPinEpdRst, sticky_board::kPinEpdBusy);
sticky_gfx::Canvas canvas(display);
InputManager input;
BatteryMonitor battery;
freeink::Rtc rtc;
freeink::EnvironmentSensor envSensor;
freeink::Buzzer buzzer;
Preferences prefs;

sticky_menu::SystemMenu sysMenu(0);
sticky_multiboot::OkHoldTracker okTracker;

constexpr uint32_t kRtcMagic = 0x53544B37;
constexpr unsigned long kInteractiveIdleMs = 45000UL;
constexpr unsigned long kMenuIdleMs = 90000UL;
constexpr unsigned long kBleTimerWindowMs = 3500UL;
constexpr unsigned long kBleConnectedMaxMs = 6000UL;
constexpr unsigned long kBlePostSyncLingerMs = 500UL;
constexpr unsigned long kUsbSlowIdleMs = 15000UL;
constexpr unsigned long kUsbStreamTimeoutMs = 30000UL;
constexpr unsigned long kThermalWarmupMs = 180000UL;
constexpr uint64_t kClockSleepUs = 60ULL * 1000000ULL;
constexpr uint64_t kStockSleepUs = 300ULL * 1000000ULL;
constexpr uint64_t kQuietClosedSleepUs = 1800ULL * 1000000ULL;
constexpr uint32_t kBurstSyncIntervalSec = 900U;
constexpr uint32_t kEnvCacheTtlSec = 300U;

struct StickyOta0RtcState {
  uint32_t magic;
  int currentPage;
  int lastRenderedMinute;
  int refreshCounter;
  uint32_t wakeSeq;
  uint32_t lastBleSyncEpoch;
  uint32_t lastWifiSyncEpoch;
  uint32_t lastWifiAttemptEpoch;
  uint8_t wifiFailStreak;
  uint32_t lastSdNoticeSeq;
  uint32_t lastCloseFreezeYmd;
  uint16_t rotateSec;
  uint8_t quietStartHour;
  uint8_t quietEndHour;
  bool imuTapWake;
  bool prefsLoaded;
  float cachedTempC;
  float cachedHumPct;
  uint32_t lastEnvReadEpoch;
  char posixTz[40];
};

RTC_DATA_ATTR StickyOta0RtcState rtcState = {
    0, 0, -1, 0, 0, 0, 0, 0, 0, 0, 0, 20, 22, 7, false, false, NAN, NAN, 0, "CST-8"};

RunMode runMode = RunMode::BleDashboard;
bool timerBleOnlyMode = false;
bool interactiveInited = false;
bool envInited = false;
bool displayInited = false;
bool bleActive = false;
bool gotBleSyncDone = false;
bool forceFullRefreshOnce = false;
bool useHalfRefresh = true;
bool carouselPaused = false;
bool cachedUsbAttached = true;

unsigned long lastActivityMs = 0;
unsigned long bleConnectMs = 0;
unsigned long lastUsbPollMs = 0;
unsigned long lastMarketCheckMs = 0;
unsigned long lastCarouselMs = 0;
unsigned long lastHostFrameMs = 0;
unsigned long lastImuPollMs = 0;
unsigned long thermalStartMs = 0;
bool thermalTimingActive = false;

int currentPage = 0;  // 0=Clock+Notice, 1..3=Stock pages 1..3
int refreshCounter = 0;
bool dirtyScreen = true;
bool bleConnected = false;
char statusHeaderLine[64] = "BLE: 等待樹莓派連線推播";

int lastRenderedMinute = -1;
unsigned long lastTelemetryMs = 0;
unsigned long lastBleSyncMs = 0;
char rtcDateStr[24] = "----/--/--";
char rtcHmStr[12] = "--:--";
char rtcWeekdayStr[16] = "週一";
uint8_t cachedHour = 12;
bool haveBleWallClock = false;

// USB secondary display state
uint8_t* rxPayloadBuf = nullptr;
uint8_t* grayBuf = nullptr;
uint8_t* hostFrameBackup = nullptr;
uint8_t* sdStandbyBackup = nullptr;
bool hasHostFrame = false;
bool hasSdStandby = false;
bool isSlowUsbIdle = false;
bool wasTouchDown = false;
uint16_t lastPanelTouchX = 0;
uint16_t lastPanelTouchY = 0;
uint8_t lastImuOrientation = 0xFF;
uint32_t pktSeq = 0;
unsigned long cornerTapTimes[3] = {0, 0, 0};
uint8_t cornerTapIdx = 0;

char noticeTitle[48] = "最新通知";
char noticeTime[24] = "看板待命";
char noticeBody[320] =
    "平時維持低功耗看板；插上電腦推送封包即自動切換為外接副屏。\n"
    "左右滑動或按 UP / DOWN 切換時鐘與 3 頁持股，\n"
    "短按側鍵 OK 可直通語音對話終端。";

StockPageData stockPages[3];

SemaphoreHandle_t bleMutex = nullptr;
std::string rxAccumulator;
std::vector<std::string> pendingPackets;
NimBLECharacteristic* txChar = nullptr;

bool isNowQuiet() {
  return sticky_board::isQuietHours(cachedHour, rtcState.quietStartHour, rtcState.quietEndHour);
}

void beepShort(uint16_t freqHz, uint16_t durMs) {
  if (!isNowQuiet() && buzzer.present()) {
    buzzer.tone(freqHz, durMs);
  }
}

uint32_t rtcNowEpoch(struct tm* outLocalTm = nullptr) {
  time_t ep = time(nullptr);
  if (ep < sticky_time::kMinValidEpoch) {
#if SOC_I2C_NUM > 1
    Wire1.begin(sticky_board::kPinSensorSda, sticky_board::kPinSensorScl, 400000);
    ep = sticky_time::syncSystemClockFromPcf8563(Wire1);
#else
    Wire.begin(sticky_board::kPinSensorSda, sticky_board::kPinSensorScl, 400000);
    ep = sticky_time::syncSystemClockFromPcf8563(Wire);
#endif
  }
  if (ep < sticky_time::kMinValidEpoch) return 0;
  struct tm loc{};
  if (localtime_r(&ep, &loc)) {
    cachedHour = static_cast<uint8_t>(loc.tm_hour);
    if (outLocalTm) *outLocalTm = loc;
  }
  return static_cast<uint32_t>(ep);
}

void refreshEnvCacheIfDue(bool force = false) {
  const uint32_t nowEp = rtcNowEpoch();
  const bool cacheValid = !isnan(rtcState.cachedTempC) && !isnan(rtcState.cachedHumPct);
  const bool fresh = cacheValid && nowEp > 0 && rtcState.lastEnvReadEpoch > 0 &&
                     nowEp >= rtcState.lastEnvReadEpoch &&
                     (nowEp - rtcState.lastEnvReadEpoch) < kEnvCacheTtlSec;
  if (!force && fresh) return;
  if (!envInited) {
    envSensor.begin();
    envInited = true;
  }
  float t = NAN, h = NAN;
  if (envSensor.present() && envSensor.read(t, h)) {
    rtcState.cachedTempC = t;
    rtcState.cachedHumPct = h;
    if (nowEp > 0) rtcState.lastEnvReadEpoch = nowEp;
  }
}

void ensureUsbBuffers() {
  if (!rxPayloadBuf) {
    rxPayloadBuf = static_cast<uint8_t*>(heap_caps_malloc(kMaxPayload, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  }
  if (!grayBuf) {
    grayBuf = static_cast<uint8_t*>(heap_caps_malloc(kFrame4GraySize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  }
  if (!hostFrameBackup) {
    hostFrameBackup = static_cast<uint8_t*>(heap_caps_malloc(kFrame1BitSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  }
}

void initDefaultWatchlist() {
  const auto& tr = sticky_i18n::trBundle();
  const bool en = sticky_i18n::isEn();
  snprintf(stockPages[0].title, sizeof(stockPages[0].title), "%s", en ? "Market & Core Indices" : "大盤與核心指數");
  snprintf(stockPages[0].subtitle, sizeof(stockPages[0].subtitle), "%s", en ? "TW & US Benchmark Indices" : "台灣與美股主要指數基準");
  snprintf(stockPages[0].updatedAt, sizeof(stockPages[0].updatedAt), "%s", tr.lbl_preset_list);
  stockPages[0].items[0] = {"TWII", "", "--", ""};
  stockPages[0].items[1] = {"0050", "", "--", ""};
  stockPages[0].items[2] = {"SPY", "", "--", ""};
  stockPages[0].items[3] = {"QQQ", "", "--", ""};
  snprintf(stockPages[0].items[0].name, sizeof(stockPages[0].items[0].name), "%s", en ? "TAIEX" : "加權指數");
  snprintf(stockPages[0].items[1].name, sizeof(stockPages[0].items[1].name), "%s", en ? "Yuanta TW50" : "元大台灣50");
  snprintf(stockPages[0].items[2].name, sizeof(stockPages[0].items[2].name), "%s", en ? "S&P 500" : "標普500指數");
  snprintf(stockPages[0].items[3].name, sizeof(stockPages[0].items[3].name), "%s", en ? "Nasdaq 100" : "那斯達克100");

  snprintf(stockPages[1].title, sizeof(stockPages[1].title), "%s", en ? "Large-Cap & Financials" : "大型權值與金融股");
  snprintf(stockPages[1].subtitle, sizeof(stockPages[1].subtitle), "%s", en ? "Leading TW Equities & Financials" : "代表性成分股與金融基準");
  snprintf(stockPages[1].updatedAt, sizeof(stockPages[1].updatedAt), "%s", tr.lbl_preset_list);
  stockPages[1].items[0] = {"2330", "", "--", ""};
  stockPages[1].items[1] = {"2317", "", "--", ""};
  stockPages[1].items[2] = {"2454", "", "--", ""};
  stockPages[1].items[3] = {"2881", "", "--", ""};
  snprintf(stockPages[1].items[0].name, sizeof(stockPages[1].items[0].name), "%s", en ? "TSMC" : "台積電");
  snprintf(stockPages[1].items[1].name, sizeof(stockPages[1].items[1].name), "%s", en ? "Foxconn" : "鴻海");
  snprintf(stockPages[1].items[2].name, sizeof(stockPages[1].items[2].name), "%s", en ? "MediaTek" : "聯發科");
  snprintf(stockPages[1].items[3].name, sizeof(stockPages[1].items[3].name), "%s", en ? "Fubon Fin" : "富邦金");

  snprintf(stockPages[2].title, sizeof(stockPages[2].title), "%s", en ? "Global Tech Leaders" : "全球焦點代表");
  snprintf(stockPages[2].subtitle, sizeof(stockPages[2].subtitle), "%s", en ? "Global Mega-Cap Tech" : "追蹤全球大型科技指標");
  snprintf(stockPages[2].updatedAt, sizeof(stockPages[2].updatedAt), "%s", tr.lbl_preset_list);
  stockPages[2].items[0] = {"NVDA", "", "--", ""};
  stockPages[2].items[1] = {"AAPL", "", "--", ""};
  stockPages[2].items[2] = {"MSFT", "", "--", ""};
  stockPages[2].items[3] = {"TSLA", "", "--", ""};
  snprintf(stockPages[2].items[0].name, sizeof(stockPages[2].items[0].name), "%s", en ? "NVIDIA" : "輝達 AI");
  snprintf(stockPages[2].items[1].name, sizeof(stockPages[2].items[1].name), "%s", en ? "Apple" : "蘋果");
  snprintf(stockPages[2].items[2].name, sizeof(stockPages[2].items[2].name), "%s", en ? "Microsoft" : "微軟");
  snprintf(stockPages[2].items[3].name, sizeof(stockPages[2].items[3].name), "%s", en ? "Tesla" : "特斯拉");

  for (int p = 0; p < 3; ++p) {
    for (int i = 0; i < 4; ++i) {
      snprintf(stockPages[p].items[i].change, sizeof(stockPages[p].items[i].change), "%s", tr.msg_wait_quote);
    }
  }
}

bool applyStockPageJson(JsonObjectConst doc) {
  const int p = doc["p"] | 0;
  if (p < 1 || p > 3) return false;
  StockPageData& dst = stockPages[p - 1];
  if (doc["title"].is<const char*>()) {
    snprintf(dst.title, sizeof(dst.title), "%s", doc["title"].as<const char*>());
  }
  if (doc["note"].is<const char*>()) {
    snprintf(dst.subtitle, sizeof(dst.subtitle), "%s", doc["note"].as<const char*>());
  }
  if (doc["ts"].is<const char*>()) {
    snprintf(dst.updatedAt, sizeof(dst.updatedAt), "%s", doc["ts"].as<const char*>());
  }
  JsonArrayConst items = doc["items"].as<JsonArrayConst>();
  int i = 0;
  for (JsonVariantConst v : items) {
    if (i >= 4) break;
    if (v.is<JsonArrayConst>()) {
      JsonArrayConst row = v.as<JsonArrayConst>();
      snprintf(dst.items[i].code, sizeof(dst.items[i].code), "%s", row[0] | "");
      snprintf(dst.items[i].name, sizeof(dst.items[i].name), "%s", row[1] | "");
      snprintf(dst.items[i].price, sizeof(dst.items[i].price), "%s", row[2] | "--");
      snprintf(dst.items[i].change, sizeof(dst.items[i].change), "%s", row[3] | "--");
    } else if (v.is<JsonObjectConst>()) {
      JsonObjectConst obj = v.as<JsonObjectConst>();
      snprintf(dst.items[i].code, sizeof(dst.items[i].code), "%s", obj["c"] | "");
      snprintf(dst.items[i].name, sizeof(dst.items[i].name), "%s", obj["n"] | "");
      snprintf(dst.items[i].price, sizeof(dst.items[i].price), "%s", obj["z"] | "--");
      snprintf(dst.items[i].change, sizeof(dst.items[i].change), "%s", obj["d"] | "--");
    }
    ++i;
  }
  return true;
}

bool saveJsonString(const char* key, const std::string& val);

bool applyTimeObject(JsonObjectConst doc) {
  const char* pktLang = doc["lang"] | (doc["locale"] | "");
  bool langChanged = false;
  if (!sticky_time::isPlaceholderOrEmpty(pktLang)) {
    const auto prevLoc = sticky_i18n::activeLocale();
    const auto nextLoc = sticky_i18n::parseLocale(pktLang, prevLoc);
    if (nextLoc != prevLoc) {
      sticky_i18n::setActiveLocale(nextLoc, true);
      langChanged = true;
    } else {
      sticky_i18n::saveLocaleToNvs(nextLoc);
    }
  }

  const char* pktTz = doc["tz"] | "";
  if (!sticky_time::isPlaceholderOrEmpty(pktTz)) {
    char newPosix[40] = "";
    sticky_time::applyTimeZone(pktTz, newPosix, sizeof(newPosix), true);
    if (strcmp(rtcState.posixTz, newPosix) != 0) {
      snprintf(rtcState.posixTz, sizeof(rtcState.posixTz), "%s", newPosix);
      saveJsonString("tz", newPosix);
    }
  }

  time_t utcEpoch = static_cast<time_t>(doc["epoch"] | 0LL);
  if (utcEpoch < sticky_time::kMinValidEpoch) {
    const int yr = doc["y"] | 0;
    const int mo = doc["m"] | 1;
    const int dy = doc["d"] | 1;
    const int hr = doc["H"] | 0;
    const int mi = doc["M"] | 0;
    const int sc = doc["S"] | 0;
    if (yr < 2024) return false;
    if (doc["tz_offset_min"].is<int>()) {
      const int offMin = doc["tz_offset_min"].as<int>();
      const time_t localAsUtc = sticky_time::utcFieldsToEpoch(yr, mo, dy, hr, mi, sc);
      if (localAsUtc > 0) utcEpoch = localAsUtc - static_cast<time_t>(offMin) * 60;
    } else {
      struct tm lt{};
      lt.tm_year = yr - 1900;
      lt.tm_mon = mo - 1;
      lt.tm_mday = dy;
      lt.tm_hour = hr;
      lt.tm_min = mi;
      lt.tm_sec = sc;
      lt.tm_isdst = -1;
      utcEpoch = mktime(&lt);
    }
  }
  if (utcEpoch < sticky_time::kMinValidEpoch) return false;

  struct timeval tv{utcEpoch, 0};
  settimeofday(&tv, nullptr);
#if SOC_I2C_NUM > 1
  Wire1.begin(sticky_board::kPinSensorSda, sticky_board::kPinSensorScl, 400000);
  sticky_time::writePcf8563Utc(utcEpoch, Wire1);
#else
  Wire.begin(sticky_board::kPinSensorSda, sticky_board::kPinSensorScl, 400000);
  sticky_time::writePcf8563Utc(utcEpoch, Wire);
#endif

  struct tm loc{};
  if (!localtime_r(&utcEpoch, &loc)) return false;
  cachedHour = static_cast<uint8_t>(loc.tm_hour);

  const auto& tr = sticky_i18n::trBundle();
  char newDate[24];
  snprintf(newDate, sizeof(newDate), "%04d-%02d-%02d", loc.tm_year + 1900, loc.tm_mon + 1, loc.tm_mday);
  const bool clockVisualChanged =
      langChanged || (!haveBleWallClock) || (lastRenderedMinute != loc.tm_min) || (strcmp(rtcDateStr, newDate) != 0);
  snprintf(rtcDateStr, sizeof(rtcDateStr), "%s", newDate);
  snprintf(rtcHmStr, sizeof(rtcHmStr), "%02d:%02d", loc.tm_hour, loc.tm_min);
  snprintf(rtcWeekdayStr, sizeof(rtcWeekdayStr), "%s", tr.weekdays[loc.tm_wday % 7]);
  haveBleWallClock = true;
  if (clockVisualChanged) {
    lastRenderedMinute = loc.tm_min;
    if ((currentPage == 0 || langChanged) && runMode == RunMode::BleDashboard) dirtyScreen = true;
  }
  return true;
}

bool saveJsonString(const char* key, const std::string& val) {
  if (!prefs.begin("sticky_ble", false)) return true;
  const bool changed = (prefs.getString(key, "") != val.c_str());
  if (changed) {
    prefs.putString(key, val.c_str());
  }
  prefs.end();
  return changed;
}

void triggerClosingCleanFreeze() {
  uint32_t twYmd = 0;
  const uint32_t nowEp = rtcNowEpoch();
  if (nowEp > 0) {
    sticky_time::isTwCloseFreezeWindowUtc(static_cast<time_t>(nowEp), &twYmd);
    if (twYmd > 0) rtcState.lastCloseFreezeYmd = twYmd;
  }
  currentPage = 1;
  carouselPaused = true;
  forceFullRefreshOnce = true;
  dirtyScreen = true;
}

bool applyNoticeObject(JsonObjectConst doc, const std::string& rawJson) {
  const auto& tr = sticky_i18n::trBundle();
  snprintf(noticeTitle, sizeof(noticeTitle), "%s", doc["title"] | tr.title_notice_default);
  snprintf(noticeTime, sizeof(noticeTime), "%s", doc["ts"] | "");
  snprintf(noticeBody, sizeof(noticeBody), "%s", doc["body"] | "");
  if (saveJsonString("notice", rawJson)) {
    beepShort(1800, 55);
    if (currentPage == 0 && runMode == RunMode::BleDashboard) dirtyScreen = true;
    return true;
  }
  return false;
}

void loadPersistedData() {
  const auto& tr = sticky_i18n::trBundle();
  initDefaultWatchlist();
  snprintf(noticeTitle, sizeof(noticeTitle), "%s", tr.title_notice_default);
  snprintf(noticeTime, sizeof(noticeTime), "%s", tr.lbl_board_standby);
  snprintf(noticeBody, sizeof(noticeBody), "%s", tr.msg_notice_welcome);
  if (!prefs.begin("sticky_ble", true)) return;
  for (int i = 1; i <= 3; ++i) {
    char key[8];
    snprintf(key, sizeof(key), "sp%d", i);
    String raw = prefs.getString(key, "");
    if (!raw.isEmpty()) {
      JsonDocument doc;
      if (deserializeJson(doc, raw) == DeserializationError::Ok) {
        applyStockPageJson(doc.as<JsonObjectConst>());
      }
    }
  }
  String nRaw = prefs.getString("notice", "");
  if (!nRaw.isEmpty()) {
    JsonDocument doc;
    if (deserializeJson(doc, nRaw) == DeserializationError::Ok) {
      snprintf(noticeTitle, sizeof(noticeTitle), "%s", doc["title"] | tr.title_notice_default);
      snprintf(noticeTime, sizeof(noticeTime), "%s", doc["ts"] | "");
      snprintf(noticeBody, sizeof(noticeBody), "%s", doc["body"] | "");
    }
  }
  String savedTz = prefs.getString("tz", "");
  if (!savedTz.isEmpty() && !sticky_time::isPlaceholderOrEmpty(savedTz.c_str())) {
    sticky_time::applyTimeZone(savedTz.c_str(), rtcState.posixTz, sizeof(rtcState.posixTz), true);
  }
  prefs.end();
}

void loadSdCardSharedState() {
  if (!rtcState.prefsLoaded) {
    sticky_sd_bridge::Ota0Preferences cfg;
    if (sticky_sd_bridge::loadOta0Preferences(cfg)) {
      rtcState.rotateSec = cfg.rotateSec;
      rtcState.imuTapWake = cfg.imuTapWake;
      rtcState.quietStartHour = cfg.quietStartHour;
      rtcState.quietEndHour = cfg.quietEndHour;
      currentPage = cfg.defaultPage;
      if (!sticky_time::isPlaceholderOrEmpty(cfg.timezone)) {
        sticky_time::applyTimeZone(cfg.timezone, rtcState.posixTz, sizeof(rtcState.posixTz), true);
        saveJsonString("tz", rtcState.posixTz);
      }
      if (!sticky_time::isPlaceholderOrEmpty(cfg.locale)) {
        sticky_i18n::setActiveLocale(sticky_i18n::parseLocale(cfg.locale), true);
        loadPersistedData();
      }
    }
    rtcState.prefsLoaded = true;
  }

  char t[48] = "";
  char ts[24] = "";
  char b[320] = "";
  uint32_t seq = 0;
  if (sticky_sd_bridge::readLatestNotice(t, sizeof(t), ts, sizeof(ts), b, sizeof(b), seq) &&
      seq > rtcState.lastSdNoticeSeq && b[0] != '\0') {
    rtcState.lastSdNoticeSeq = seq;
    snprintf(noticeTitle, sizeof(noticeTitle), "%s", t);
    snprintf(noticeTime, sizeof(noticeTime), "%s", ts);
    snprintf(noticeBody, sizeof(noticeBody), "%s", b);

    JsonDocument doc;
    doc["t"] = "notice";
    doc["title"] = noticeTitle;
    doc["ts"] = noticeTime;
    doc["body"] = noticeBody;
    std::string raw;
    serializeJson(doc, raw);
    saveJsonString("notice", raw);
    if (currentPage == 0) dirtyScreen = true;
  }

  if (!sdStandbyBackup) {
    sdStandbyBackup = static_cast<uint8_t*>(
        heap_caps_malloc(kFrame1BitSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  }
  if (sdStandbyBackup &&
      sticky_sd_bridge::readBinaryExact(sticky_sd_bridge::kUsbStandbyPath, sdStandbyBackup, kFrame1BitSize)) {
    hasSdStandby = true;
  }

  // Sync optional custom Deep Sleep artwork (/sticky/sleep_screen.bin -> storage flash cache)
  auto* tmpSleep = static_cast<uint8_t*>(
      heap_caps_malloc(kFrame1BitSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (tmpSleep) {
    if (sticky_sd_bridge::readBinaryExact(sticky_sleep_image::kSdSleepBinPath, tmpSleep, kFrame1BitSize)) {
      sticky_sleep_image::saveToFlash(tmpSleep, sticky_sleep_image::kFlagOriginSd);
    } else if (sticky_board::isSdCardDetectLow()) {
      sticky_sleep_image::Header shdr{};
      if (sticky_sleep_image::readHeader(shdr) && (shdr.flags & sticky_sleep_image::kFlagOriginSd) != 0) {
        sticky_sleep_image::clearFlash();
      }
    }
    free(tmpSleep);
  }
}

bool isUsbAttached() {
  if (sticky_board::isVbusAdcPresent()) return true;
  bool extKnown = false;
  if (battery.isExternalPowerPresent(&extKnown) && extKnown) return true;
  if (battery.isCharging()) return true;
  return false;
}

bool shouldApplyThermalComp() {
  const bool warmSource = cachedUsbAttached || battery.isCharging();
  if (!warmSource) {
    thermalTimingActive = false;
    return false;
  }
  if (!thermalTimingActive) {
    thermalTimingActive = true;
    thermalStartMs = millis();
  }
  return (millis() - thermalStartMs) >= kThermalWarmupMs;
}

void saveRtcState() {
  rtcState.magic = kRtcMagic;
  rtcState.currentPage = currentPage;
  rtcState.lastRenderedMinute = lastRenderedMinute;
  rtcState.refreshCounter = refreshCounter;
}

void stopBleIfActive() {
  if (bleActive || bleConnected || NimBLEDevice::isInitialized()) {
    NimBLEDevice::deinit(false);
    bleActive = false;
    bleConnected = false;
  }
}

[[noreturn]] void enterBoardDeepSleep(bool manualPowerOff = false) {
  saveRtcState();
  stopBleIfActive();
  Serial.flush();

  if (manualPowerOff && displayInited) {
    uint8_t* fb = display.getFrameBuffer();
    if (fb) {
      bool renderedCustom =
          sticky_sd_bridge::readBinaryExact(sticky_sleep_image::kSdSleepBinPath, fb, kFrame1BitSize);
      if (!renderedCustom) {
        renderedCustom = sticky_sleep_image::loadFromFlash(fb, kFrame1BitSize);
      }
      if (renderedCustom) {
        display.displayBuffer(freeink::FreeInkDisplay::FULL_REFRESH);
      } else {
        const auto& tr = sticky_i18n::trBundle();
        sticky_menu::SystemMenu::drawTransitionBox(
            display, canvas, tr.msg_entering_sleep, tr.msg_release_wake_ok);
      }
    }
    sticky_multiboot::waitForWakeButtonsRelease(sticky_multiboot::kWakeMaskOkOnly);
  }

  uint64_t wakeMask = manualPowerOff ? sticky_multiboot::kWakeMaskOkOnly
                                     : sticky_multiboot::kWakeMaskAllButtons;
#if SOC_I2C_NUM > 1
  if (!manualPowerOff && rtcState.imuTapWake) {
    Wire1.begin(sticky_board::kPinSensorSda, sticky_board::kPinSensorScl, 400000);
    if (sticky_imu::armDoubleTapWakeActiveLow(Wire1)) {
      wakeMask |= sticky_multiboot::kWakeMaskImuInt;
    } else {
      sticky_imu::powerDown(Wire1);
    }
  } else {
    Wire1.begin(sticky_board::kPinSensorSda, sticky_board::kPinSensorScl, 400000);
    sticky_imu::powerDown(Wire1);
  }
#else
  if (!manualPowerOff && rtcState.imuTapWake) {
    Wire.begin(sticky_board::kPinSensorSda, sticky_board::kPinSensorScl, 400000);
    if (sticky_imu::armDoubleTapWakeActiveLow(Wire)) {
      wakeMask |= sticky_multiboot::kWakeMaskImuInt;
    } else {
      sticky_imu::powerDown(Wire);
    }
  } else {
    Wire.begin(sticky_board::kPinSensorSda, sticky_board::kPinSensorScl, 400000);
    sticky_imu::powerDown(Wire);
  }
#endif

  if (displayInited) {
    display.deepSleep();
  }
  freeink::PowerManager::powerDownRailsForSleep();

  uint64_t sleepUs = 0ULL;
  if (!manualPowerOff) {
    struct tm loc{};
    const uint32_t nowEp = rtcNowEpoch(&loc);
    if (currentPage == 0) {
      if (nowEp > 0) {
        const int remSec = std::max(5, std::min(65, 61 - loc.tm_sec));
        sleepUs = static_cast<uint64_t>(remSec) * 1000000ULL;
      } else {
        sleepUs = kClockSleepUs;
      }
    } else if (nowEp > 0 && isNowQuiet() && !sticky_time::isTwMarketHoursUtc(static_cast<time_t>(nowEp))) {
      sleepUs = kQuietClosedSleepUs;
    } else {
      sleepUs = kStockSleepUs;
    }
  }
  sticky_multiboot::enterSafeDeepSleep(wakeMask, sleepUs);
}

class ServerCallbacks final : public NimBLEServerCallbacks {
 public:
  void onConnect(NimBLEServer*, NimBLEConnInfo&) override {
    bleConnected = true;
    bleConnectMs = millis();
    lastActivityMs = bleConnectMs;
    snprintf(statusHeaderLine, sizeof(statusHeaderLine), "%s", sticky_i18n::trBundle().msg_ble_connected);
  }
  void onDisconnect(NimBLEServer*, NimBLEConnInfo&, int) override {
    bleConnected = false;
    const auto& tr = sticky_i18n::trBundle();
    snprintf(statusHeaderLine, sizeof(statusHeaderLine), "%s",
             lastBleSyncMs > 0 ? tr.msg_ble_standby : tr.msg_ble_waiting);
    if (!timerBleOnlyMode && bleActive) {
      NimBLEDevice::startAdvertising();
    }
  }
};

class RxCallbacks final : public NimBLECharacteristicCallbacks {
 public:
  void onWrite(NimBLECharacteristic* pChar, NimBLEConnInfo&) override {
    const std::string val = pChar->getValue();
    if (val.empty() || !bleMutex) return;
    if (xSemaphoreTake(bleMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
      rxAccumulator.append(val);
      if (rxAccumulator.size() > 8192) {
        rxAccumulator.clear();
      } else {
        size_t pos = 0;
        while ((pos = rxAccumulator.find('\n')) != std::string::npos) {
          std::string line = rxAccumulator.substr(0, pos);
          rxAccumulator.erase(0, pos + 1);
          if (!line.empty() && line.back() == '\r') line.pop_back();
          if (!line.empty() && pendingPackets.size() < 16) {
            pendingPackets.push_back(std::move(line));
          }
        }
      }
      xSemaphoreGive(bleMutex);
    }
  }
};

ServerCallbacks serverCb;
RxCallbacks rxCb;

void setupBle() {
  if (bleActive) return;
  if (!bleMutex) {
    bleMutex = xSemaphoreCreateMutex();
  }
  NimBLEDevice::init("reTerminal-Sticky");
  NimBLEDevice::setMTU(517);
  NimBLEDevice::setPower(ESP_PWR_LVL_P3);

  NimBLEServer* server = NimBLEDevice::createServer();
  server->setCallbacks(&serverCb);

  NimBLEService* svc = server->createService(kServiceUuid);
  NimBLECharacteristic* rxChar = svc->createCharacteristic(
      kRxCharUuid, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
  rxChar->setCallbacks(&rxCb);

  txChar = svc->createCharacteristic(
      kTxCharUuid, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
  txChar->setValue("{\"ok\":true}");
  server->start();

  NimBLEAdvertisementData advData;
  advData.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
  advData.addServiceUUID(kServiceUuid);

  NimBLEAdvertisementData scanResp;
  scanResp.setName("reTerminal-Sticky");

  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
  adv->setAdvertisementData(advData);
  adv->setScanResponseData(scanResp);
  adv->setMinInterval(320);
  adv->setMaxInterval(480);
  adv->start();
  bleActive = true;
}

void updateRtcStrings() {
  struct tm loc{};
  const uint32_t nowEp = rtcNowEpoch(&loc);
  if (nowEp > 0) {
    const auto& tr = sticky_i18n::trBundle();
    snprintf(rtcDateStr, sizeof(rtcDateStr), "%04d-%02d-%02d", loc.tm_year + 1900, loc.tm_mon + 1, loc.tm_mday);
    snprintf(rtcHmStr, sizeof(rtcHmStr), "%02d:%02d", loc.tm_hour, loc.tm_min);
    const int wd = (loc.tm_wday >= 0 && loc.tm_wday < 7) ? loc.tm_wday : 0;
    snprintf(rtcWeekdayStr, sizeof(rtcWeekdayStr), "%s", tr.weekdays[wd]);

    // 13:38 Asia/Taipei daily clean closing freeze onto Page 1 (physical TWSE exchange clock)
    uint32_t twYmd = 0;
    if (sticky_time::isTwCloseFreezeWindowUtc(static_cast<time_t>(nowEp), &twYmd)) {
      if (twYmd > 0 && rtcState.lastCloseFreezeYmd != twYmd && runMode == RunMode::BleDashboard) {
        triggerClosingCleanFreeze();
      }
    }

    if (lastRenderedMinute != loc.tm_min && currentPage == 0 && !sysMenu.open &&
        runMode == RunMode::BleDashboard) {
      lastRenderedMinute = loc.tm_min;
      dirtyScreen = true;
    } else if (lastRenderedMinute < 0) {
      lastRenderedMinute = loc.tm_min;
    }
  }
}

void processBlePacket(const std::string& line) {
  JsonDocument doc;
  if (deserializeJson(doc, line) != DeserializationError::Ok) return;
  const char* type = doc["t"] | "";
  lastBleSyncMs = millis();

  if (strcmp(type, "time") == 0) {
    if (applyTimeObject(doc.as<JsonObjectConst>())) {
      const uint32_t nowEp = rtcNowEpoch();
      if (nowEp > 0) rtcState.lastBleSyncEpoch = nowEp;
    }
  } else if (strcmp(type, "stock_page") == 0) {
    const int p = doc["p"] | 0;
    if (applyStockPageJson(doc.as<JsonObjectConst>())) {
      char key[8];
      snprintf(key, sizeof(key), "sp%d", p);
      if (saveJsonString(key, line) && currentPage == p && runMode == RunMode::BleDashboard) {
        dirtyScreen = true;
      }
      const uint32_t nowEp = rtcNowEpoch();
      if (nowEp > 0) rtcState.lastBleSyncEpoch = nowEp;
    }
    if (doc["close_freeze"] | false) {
      triggerClosingCleanFreeze();
    }
  } else if (strcmp(type, "notice") == 0) {
    applyNoticeObject(doc.as<JsonObjectConst>(), line);
  } else if (strcmp(type, "page") == 0) {
    const int p = doc["p"] | 0;
    if (p >= 0 && p <= 3 && p != currentPage) {
      currentPage = p;
      dirtyScreen = true;
    }
  } else if (strcmp(type, "close_freeze") == 0) {
    triggerClosingCleanFreeze();
  } else if (strcmp(type, "sync_done") == 0) {
    if (doc["close_freeze"] | false) {
      triggerClosingCleanFreeze();
    }
    gotBleSyncDone = true;
  }
}

// ===== Away-From-Home Market-Hours Burst Wi-Fi Sync =====

std::string resolveBleSyncUrl() {
  if (!sticky_time::isPlaceholderOrEmpty(STICKY_BLE_SYNC_URL)) return std::string(STICKY_BLE_SYNC_URL);
  if (sticky_time::isPlaceholderOrEmpty(STICKY_NOTE_URL)) return "";
  const std::string noteUrl = STICKY_NOTE_URL;
  const size_t pos = noteUrl.rfind("/reading-note");
  if (pos != std::string::npos) return noteUrl.substr(0, pos) + "/sticky-ble-sync";
  return noteUrl + "/sticky-ble-sync";
}

void ensureTlsWallClock() {
  const uint32_t rtcEp = rtcNowEpoch();
  if (rtcEp >= static_cast<uint32_t>(sticky_time::kMinValidEpoch)) return;
  configTzTime(rtcState.posixTz[0] ? rtcState.posixTz : sticky_time::kDefaultPosixTz,
               "pool.ntp.org", "time.google.com");
  const unsigned long deadline = millis() + 2500;
  while (millis() < deadline) {
    const time_t nowT = time(nullptr);
    if (nowT >= sticky_time::kMinValidEpoch) {
#if SOC_I2C_NUM > 1
      Wire1.begin(sticky_board::kPinSensorSda, sticky_board::kPinSensorScl, 400000);
      sticky_time::writePcf8563Utc(nowT, Wire1);
#else
      Wire.begin(sticky_board::kPinSensorSda, sticky_board::kPinSensorScl, 400000);
      sticky_time::writePcf8563Utc(nowT, Wire);
#endif
      return;
    }
    delay(50);
  }
  struct timeval tv{sticky_time::kMinValidEpoch, 0};
  settimeofday(&tv, nullptr);
}

bool tryConnectWifi(const char* ssid, const char* pass, const unsigned long timeoutMs) {
  if (sticky_time::isPlaceholderOrEmpty(ssid)) return false;
  const char* cleanPass = sticky_time::isPlaceholderOrEmpty(pass) ? "" : pass;
  WiFi.disconnect(true, false);
  delay(40);
  WiFi.begin(ssid, cleanPass);
  const unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - start) < timeoutMs) {
    delay(80);
  }
  return WiFi.status() == WL_CONNECTED;
}

bool connectWifiForBurstSync() {
  std::vector<std::pair<std::string, std::string>> cands;
  sticky_sd_bridge::loadWifiProfiles(cands);
  if (!sticky_time::isPlaceholderOrEmpty(STICKY_WIFI_SSID_1)) {
    cands.emplace_back(STICKY_WIFI_SSID_1,
                       sticky_time::isPlaceholderOrEmpty(STICKY_WIFI_PASS_1) ? "" : STICKY_WIFI_PASS_1);
    if (!sticky_time::isPlaceholderOrEmpty(STICKY_WIFI_PASS_1_ALT)) {
      cands.emplace_back(STICKY_WIFI_SSID_1, STICKY_WIFI_PASS_1_ALT);
    }
  }
  if (!sticky_time::isPlaceholderOrEmpty(STICKY_WIFI_SSID_2)) {
    cands.emplace_back(STICKY_WIFI_SSID_2,
                       sticky_time::isPlaceholderOrEmpty(STICKY_WIFI_PASS_2) ? "" : STICKY_WIFI_PASS_2);
  }
  if (cands.empty()) return false;

  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);

  const int found = WiFi.scanNetworks(false, false, false, 120);
  bool connected = false;
  if (found > 0) {
    for (const auto& c : cands) {
      bool visible = false;
      for (int i = 0; i < found; ++i) {
        if (WiFi.SSID(i) == c.first.c_str()) {
          visible = true;
          break;
        }
      }
      if (visible && tryConnectWifi(c.first.c_str(), c.second.c_str(), 7500)) {
        connected = true;
        break;
      }
    }
  }
  WiFi.scanDelete();

  if (!connected) {
    for (const auto& c : cands) {
      if (tryConnectWifi(c.first.c_str(), c.second.c_str(), 5500)) {
        connected = true;
        break;
      }
    }
  }
  if (connected) ensureTlsWallClock();
  return connected;
}

void shutdownWifi() {
  WiFi.disconnect(true, false);
  WiFi.mode(WIFI_OFF);
  delay(20);
}

bool shouldAutoBurstWifiSync() {
  if (resolveBleSyncUrl().empty()) return false;
  const uint32_t nowEp = rtcNowEpoch();
  if (nowEp == 0) return false;
  if (!sticky_time::isTwMarketHoursUtc(static_cast<time_t>(nowEp))) return false;

  uint16_t pct = 100;
  if (!cachedUsbAttached && battery.readPercentageChecked(pct) && pct < sticky_board::kLowBatteryPct) {
    return false;
  }
  if (rtcState.lastBleSyncEpoch > 0 && nowEp >= rtcState.lastBleSyncEpoch &&
      (nowEp - rtcState.lastBleSyncEpoch) < kBurstSyncIntervalSec) {
    return false;
  }
  if (rtcState.lastWifiSyncEpoch > 0 && nowEp >= rtcState.lastWifiSyncEpoch &&
      (nowEp - rtcState.lastWifiSyncEpoch) < kBurstSyncIntervalSec) {
    return false;
  }
  const uint32_t backoffSec = kBurstSyncIntervalSec << std::min<uint8_t>(2, rtcState.wifiFailStreak);
  if (rtcState.lastWifiAttemptEpoch > 0 && nowEp >= rtcState.lastWifiAttemptEpoch &&
      (nowEp - rtcState.lastWifiAttemptEpoch) < backoffSec) {
    return false;
  }
  return true;
}

bool performBurstWifiSync(bool forceManual, bool showFeedback) {
  const auto& tr = sticky_i18n::trBundle();
  const std::string baseUrl = resolveBleSyncUrl();
  if (baseUrl.empty()) {
    snprintf(statusHeaderLine, sizeof(statusHeaderLine), "%s", tr.msg_wifi_no_url);
    return false;
  }

  if (showFeedback && displayInited) {
    canvas.fillRect(64, 352, 352, 72, false);
    canvas.drawRect(64, 352, 352, 72, 2, true);
    canvas.drawCenteredText(kFont20, 240, 374, tr.msg_wifi_syncing, true, true);
    display.displayBuffer(freeink::FreeInkDisplay::FAST_REFRESH);
  }

  stopBleIfActive();
  const uint32_t preEp = rtcNowEpoch();
  if (preEp > 0) rtcState.lastWifiAttemptEpoch = preEp;

  bool ok = false;
  if (connectWifiForBurstSync()) {
    std::string url = baseUrl;
    if (forceManual) {
      url += (url.find('?') == std::string::npos) ? "?force=1" : "&force=1";
    }
    WiFiClientSecure client;
    if (sticky_time::hasValidPemCert(STICKY_ROOT_CA)) client.setCACert(STICKY_ROOT_CA);
    else client.setInsecure();

    HTTPClient http;
    http.setReuse(false);
    http.setTimeout(12000);
    if (http.begin(client, url.c_str())) {
      if (!sticky_time::isPlaceholderOrEmpty(STICKY_NOTE_TOKEN)) {
        http.addHeader("Authorization", String("Bearer ") + STICKY_NOTE_TOKEN);
      }
      const int code = http.GET();
      if (code >= 200 && code < 300) {
        JsonDocument doc;
        if (deserializeJson(doc, http.getString()) == DeserializationError::Ok && (doc["ok"] | false)) {
          if (doc["time"].is<JsonObjectConst>()) applyTimeObject(doc["time"].as<JsonObjectConst>());
          if (doc["pages"].is<JsonArrayConst>()) {
            for (JsonObjectConst pg : doc["pages"].as<JsonArrayConst>()) {
              const int p = pg["p"] | 0;
              if (applyStockPageJson(pg)) {
                std::string raw;
                serializeJson(pg, raw);
                char key[8];
                snprintf(key, sizeof(key), "sp%d", p);
                if (saveJsonString(key, raw) && currentPage == p) dirtyScreen = true;
              }
            }
          }
          if (doc["notice"].is<JsonObjectConst>()) {
            std::string nRaw;
            serializeJson(doc["notice"], nRaw);
            applyNoticeObject(doc["notice"].as<JsonObjectConst>(), nRaw);
          }
          if (doc["close_freeze"] | false) {
            triggerClosingCleanFreeze();
          }
          const uint32_t syncedEp = rtcNowEpoch();
          if (syncedEp > 0) {
            rtcState.lastWifiSyncEpoch = syncedEp;
            rtcState.lastWifiAttemptEpoch = syncedEp;
          }
          rtcState.wifiFailStreak = 0;
          dirtyScreen = true;
          ok = true;
          snprintf(statusHeaderLine, sizeof(statusHeaderLine), sticky_i18n::trBundle().msg_wifi_synced_fmt, rtcHmStr);
        }
      }
      http.end();
    }
  }
  shutdownWifi();

  if (!ok) {
    if (rtcState.wifiFailStreak < 4) rtcState.wifiFailStreak++;
    snprintf(statusHeaderLine, sizeof(statusHeaderLine), "%s", sticky_i18n::trBundle().msg_wifi_failed);
    if (showFeedback) dirtyScreen = true;
  }

  if (!timerBleOnlyMode && runMode == RunMode::BleDashboard) {
    setupBle();
  }
  return ok;
}

// ===== Dashboard Rendering =====

void drawClockPage() {
  const auto& tr = sticky_i18n::trBundle();
  canvas.drawDotsMenuIcon(442, 32, true);

  uint16_t pct = 100;
  const bool hasPct = battery.readPercentageChecked(pct);
  const bool chg = battery.isCharging();
  if (hasPct && pct < sticky_board::kLowBatteryPct && !chg && !cachedUsbAttached) {
    char batWarn[24];
    snprintf(batWarn, sizeof(batWarn), tr.lbl_low_bat_warn_fmt, pct);
    canvas.drawText(kFont20, 24, 22, batWarn, true, true);
  }

  canvas.drawCenteredText(kFont88, 240, 56, rtcHmStr, true, true);

  char dateLine[48];
  snprintf(dateLine, sizeof(dateLine), "%s   %s", rtcDateStr, rtcWeekdayStr);
  canvas.drawCenteredText(kFont26, 240, 174, dateLine, true);

  if (interactiveInited) {
    float liveT = NAN, liveH = NAN;
    if (envSensor.present() && envSensor.read(liveT, liveH)) {
      rtcState.cachedTempC = liveT;
      rtcState.cachedHumPct = liveH;
      const uint32_t ep = rtcNowEpoch();
      if (ep > 0) rtcState.lastEnvReadEpoch = ep;
    }
  }
  if (!isnan(rtcState.cachedTempC) && !isnan(rtcState.cachedHumPct)) {
    const bool comp = shouldApplyThermalComp();
    const float shownTempC = comp ? (rtcState.cachedTempC + sticky_board::kUsbThermalCompC) : rtcState.cachedTempC;
    char envLine[64];
    snprintf(envLine, sizeof(envLine), tr.lbl_indoor_env_fmt,
             shownTempC, comp ? " ⚡" : "", rtcState.cachedHumPct);
    canvas.drawCenteredText(kFont20, 240, 218, envLine, true);
  }

  constexpr int boxX = 24;
  constexpr int boxY = 272;
  constexpr int boxW = 432;
  constexpr int boxH = 492;
  canvas.drawRect(boxX, boxY, boxW, boxH, 2, true);
  canvas.fillRect(boxX, boxY, boxW, 48, true);
  canvas.drawText(kFont26, boxX + 18, boxY + 8, noticeTitle, false, true);
  canvas.drawRightText(kFont20, boxX + boxW - 16, boxY + 11, noticeTime, false);
  canvas.drawWrappedText(kFont26, boxX + 20, boxY + 68, boxW - 40, noticeBody, 11, 8, true);
}

void drawStockPage(int pageIdx) {
  const StockPageData& pg = stockPages[pageIdx];
  canvas.drawText(kFont26, 24, 18, pg.title, true, true);
  char pageTag[48];
  snprintf(pageTag, sizeof(pageTag), "↻ [%d/3] %s", pageIdx + 1, pg.updatedAt);
  canvas.drawRightText(kFont20, 404, 22, pageTag, true);
  canvas.drawDotsMenuIcon(442, 32, true);

  canvas.drawText(kFont20, 24, 58, pg.subtitle, true);
  canvas.drawHLine(24, 92, 432, 2, true);

  for (int i = 0; i < 4; ++i) {
    const StockEntry& s = pg.items[i];
    const int cy = 108 + i * 168;
    constexpr int ch = 152;
    canvas.drawRect(22, cy, 436, ch, 2, true);

    canvas.drawText(kFont20, 40, cy + 16, s.code, true, true);
    canvas.drawText(kFont26, 40, cy + 56, s.name, true, true, 220);
    canvas.drawRightText(kFont26, 438, cy + 20, s.price, true, true);

    const bool isUp = (s.change[0] == '+');
    const bool isDown = (s.change[0] == '-');
    char badgeTxt[40];
    if (isUp) snprintf(badgeTxt, sizeof(badgeTxt), "▲ %s", s.change);
    else if (isDown) snprintf(badgeTxt, sizeof(badgeTxt), "▼ %s", s.change);
    else snprintf(badgeTxt, sizeof(badgeTxt), "%s", s.change);

    constexpr int bw = 186;
    constexpr int bh = 42;
    const int bx = 438 - bw;
    const int by = cy + 88;
    if (isUp) {
      canvas.fillRect(bx, by, bw, bh, true);
      canvas.drawCenteredText(kFont20, bx + bw / 2, by + 8, badgeTxt, false, true);
    } else if (isDown) {
      canvas.drawRect(bx, by, bw, bh, 2, true);
      canvas.drawCenteredText(kFont20, bx + bw / 2, by + 8, badgeTxt, true, true);
    } else {
      canvas.drawRect(bx, by, bw, bh, 1, true);
      canvas.drawCenteredText(kFont20, bx + bw / 2, by + 8, badgeTxt, true, false);
    }
  }
}

void renderDashboardFrame() {
  setCpuFrequencyMhz(240);
  canvas.clear(true);
  if (currentPage == 0) {
    drawClockPage();
  } else {
    drawStockPage(currentPage - 1);
  }
  if (sysMenu.open) {
    sticky_menu::MenuConfig cfg = {0, statusHeaderLine};
    sysMenu.drawOverlay(canvas, battery, cfg);
  }
  ++refreshCounter;
  freeink::FreeInkDisplay::RefreshMode mode = freeink::FreeInkDisplay::FAST_REFRESH;
  if (forceFullRefreshOnce) {
    mode = freeink::FreeInkDisplay::FULL_REFRESH;
    forceFullRefreshOnce = false;
    useHalfRefresh = false;
  } else if (useHalfRefresh || (refreshCounter % 20 == 0)) {
    mode = freeink::FreeInkDisplay::HALF_REFRESH;
    useHalfRefresh = false;
  }
  display.displayBuffer(mode);
  dirtyScreen = false;
  setCpuFrequencyMhz(80);
}

void publishTelemetry() {
  if (!txChar || !bleConnected) return;
  uint16_t pct = 0;
  battery.readPercentageChecked(pct);
  const uint16_t mv = battery.readMillivolts();
  const bool chg = battery.isCharging();
  float t = 0.0f, h = 0.0f;
  const bool hasEnv = envSensor.present() && envSensor.read(t, h);

  char buf[160];
  if (hasEnv) {
    snprintf(buf, sizeof(buf),
             "{\"bat\":%u,\"chg\":%s,\"mv\":%u,\"temp\":%.1f,\"hum\":%.0f,\"page\":%d}",
             pct, chg ? "true" : "false", mv, t, h, currentPage);
  } else {
    snprintf(buf, sizeof(buf),
             "{\"bat\":%u,\"chg\":%s,\"mv\":%u,\"page\":%d}",
             pct, chg ? "true" : "false", mv, currentPage);
  }
  txChar->setValue(reinterpret_cast<const uint8_t*>(buf), strlen(buf));
  txChar->notify();
}

// ===== CH343P 921600 bps USB Secondary Display Engine =====

void wakeUsbFullSpeed() {
  if (isSlowUsbIdle) {
    setCpuFrequencyMhz(240);
    isSlowUsbIdle = false;
  }
}

void sendUsbEvent(EventType type, uint8_t code, uint16_t x = 0, uint16_t y = 0) {
  uint16_t pct = 0;
  battery.readPercentageChecked(pct);
  EventPkt pkt{};
  pkt.magic[0] = 'E';
  pkt.magic[1] = 'V';
  pkt.magic[2] = 'N';
  pkt.magic[3] = 'T';
  pkt.type = type;
  pkt.code = code;
  pkt.x = x;
  pkt.y = y;
  pkt.batPct = pct;
  pkt.seq = ++pktSeq;
  Serial.write(reinterpret_cast<const uint8_t*>(&pkt), sizeof(pkt));
}

freeink::FreeInkDisplay::RefreshMode flagsToRefresh(uint8_t flags) {
  if (flags & 0x02) return freeink::FreeInkDisplay::FULL_REFRESH;
  if (flags & 0x01) return freeink::FreeInkDisplay::HALF_REFRESH;
  return freeink::FreeInkDisplay::FAST_REFRESH;
}

void repaintMenuOverUsbFrame() {
  uint8_t* fb = display.getFrameBuffer();
  if (hasHostFrame && hostFrameBackup && fb) {
    memcpy(fb, hostFrameBackup, kFrame1BitSize);
  } else if (hasSdStandby && sdStandbyBackup && fb) {
    memcpy(fb, sdStandbyBackup, kFrame1BitSize);
    canvas.drawDotsMenuIcon(442, 32, true);
  } else {
    const auto& tr = sticky_i18n::trBundle();
    canvas.clear(true);
    canvas.drawDotsMenuIcon(442, 32, true);
    canvas.drawCenteredText(kFont26, 240, 220, tr.title_usb_display, true, true);
    canvas.drawCenteredText(kFont20, 240, 270, tr.lbl_usb_spec, true);
    canvas.drawCenteredText(kFont20, 240, 320, tr.msg_usb_waiting, true);
  }
  if (sysMenu.open) {
    sticky_menu::MenuConfig cfg = {0, statusHeaderLine};
    sysMenu.drawOverlay(canvas, battery, cfg);
  }
  display.displayBuffer(freeink::FreeInkDisplay::FAST_REFRESH);
}

bool readExactBytes(uint8_t* dst, size_t n, uint32_t timeoutMs) {
  size_t got = 0;
  unsigned long t0 = millis();
  while (got < n) {
    const int avail = Serial.available();
    if (avail > 0) {
      const size_t want = std::min(static_cast<size_t>(avail), n - got);
      const int r = Serial.readBytes(dst + got, want);
      if (r > 0) {
        got += static_cast<size_t>(r);
        t0 = millis();
      }
    } else {
      if (millis() - t0 > timeoutMs) return false;
      delay(1);
    }
  }
  return true;
}

bool syncToMagic() {
  static constexpr uint8_t kMagic[4] = {'S', 'T', 'K', 'Y'};
  uint8_t matched = 0;
  while (Serial.available() > 0) {
    const int b = Serial.read();
    if (b < 0) return false;
    const uint8_t ub = static_cast<uint8_t>(b);
    if (ub == kMagic[matched]) {
      ++matched;
      if (matched == 4) return true;
    } else {
      matched = (ub == kMagic[0]) ? 1 : 0;
    }
  }
  if (matched > 0) {
    const unsigned long t0 = millis();
    while (millis() - t0 < 50) {
      if (Serial.available() > 0) {
        const uint8_t ub = static_cast<uint8_t>(Serial.read());
        if (ub == kMagic[matched]) {
          ++matched;
          if (matched == 4) return true;
        } else {
          return false;
        }
      } else {
        delay(1);
      }
    }
  }
  return false;
}

void enterUsbDisplayMode() {
  if (runMode == RunMode::UsbDisplay) return;
  stopBleIfActive();
  ensureUsbBuffers();
  runMode = RunMode::UsbDisplay;
  isSlowUsbIdle = false;
  setCpuFrequencyMhz(240);
#if SOC_I2C_NUM > 1
  Wire1.begin(sticky_board::kPinSensorSda, sticky_board::kPinSensorScl, 400000);
  sticky_imu::beginOrientationMode(Wire1);
#else
  Wire.begin(sticky_board::kPinSensorSda, sticky_board::kPinSensorScl, 400000);
  sticky_imu::beginOrientationMode(Wire);
#endif
  lastImuOrientation = 0xFF;
  snprintf(statusHeaderLine, sizeof(statusHeaderLine), "%s", sticky_i18n::trBundle().msg_usb_streaming);
}

void exitUsbDisplayModeToDashboard() {
  if (runMode == RunMode::BleDashboard) return;
  runMode = RunMode::BleDashboard;
  hasHostFrame = false;
  wasTouchDown = false;
  isSlowUsbIdle = false;
  setCpuFrequencyMhz(80);
  setupBle();
  snprintf(statusHeaderLine, sizeof(statusHeaderLine), "%s", sticky_i18n::trBundle().msg_ble_restored);
  useHalfRefresh = true;
  dirtyScreen = true;
}

void processSerialFrames() {
  if (Serial.available() < 4) return;
  while (Serial.available() >= 4) {
    if (!syncToMagic()) return;

    FrameHdr hdr{};
    hdr.magic[0] = 'S';
    hdr.magic[1] = 'T';
    hdr.magic[2] = 'K';
    hdr.magic[3] = 'Y';
    if (!readExactBytes(reinterpret_cast<uint8_t*>(&hdr) + 4, sizeof(FrameHdr) - 4, 100)) return;
    if (hdr.len > kMaxPayload) {
      sendUsbEvent(EVT_ACK, 1, 0, 0);
      continue;
    }

    ensureUsbBuffers();
    if (hdr.len > 0) {
      if (!rxPayloadBuf || !readExactBytes(rxPayloadBuf, hdr.len, 1500)) {
        sendUsbEvent(EVT_ACK, 2, 0, 0);
        return;
      }
      const uint32_t actualCrc = esp_rom_crc32_le(0, rxPayloadBuf, hdr.len);
      if (hdr.crc32 != 0 && actualCrc != hdr.crc32) {
        sendUsbEvent(EVT_ACK, 3, 0, 0);
        continue;
      }
    }

    if (hdr.cmd == CMD_EXIT) {
      sendUsbEvent(EVT_ACK, 0, hdr.cmd, 0);
      exitUsbDisplayModeToDashboard();
      return;
    }

    if (hdr.cmd == CMD_SET_SLEEP_IMG) {
      uint8_t statusCode = 1;
      uint8_t* stage = static_cast<uint8_t*>(
          heap_caps_malloc(kFrame1BitSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
      if (!stage) stage = static_cast<uint8_t*>(malloc(kFrame1BitSize));
      if (stage) {
        bool decoded = false;
        if ((hdr.flags & 0x04) && hdr.len > 0) {
          decoded = (tinfl_decompress_mem_to_mem(
                         stage, kFrame1BitSize, rxPayloadBuf, hdr.len, TINFL_FLAG_PARSE_ZLIB_HEADER) ==
                     kFrame1BitSize);
        } else if (hdr.len == kFrame1BitSize) {
          memcpy(stage, rxPayloadBuf, kFrame1BitSize);
          decoded = true;
        }
        if (decoded) {
          const uint16_t originFlag =
              sticky_board::isSdCardDetectLow() ? sticky_sleep_image::kFlagOriginSd : 0u;
          if (sticky_sleep_image::saveToFlash(stage, originFlag)) {
            statusCode = 0;
          }
          if (sticky_board::isSdCardDetectLow()) {
            sticky_sd_bridge::writeBinaryExact(sticky_sleep_image::kSdSleepBinPath, stage, kFrame1BitSize);
          }
          if ((hdr.flags & 0x08) && displayInited) {
            uint8_t* fb = display.getFrameBuffer();
            if (fb) {
              memcpy(fb, stage, kFrame1BitSize);
              display.displayBuffer(freeink::FreeInkDisplay::FULL_REFRESH);
            }
          }
        } else {
          statusCode = 5;
        }
        free(stage);
      }
      sendUsbEvent(EVT_ACK, statusCode, hdr.cmd, 0);
      continue;
    }

    if (hdr.cmd == CMD_CLEAR_SLEEP_IMG) {
      const bool clearedFlash = sticky_sleep_image::clearFlash();
      if (sticky_board::isSdCardDetectLow()) {
        sticky_sd_bridge::removeFileIfExists(sticky_sleep_image::kSdSleepBinPath);
      }
      sendUsbEvent(EVT_ACK, clearedFlash ? 0 : 1, hdr.cmd, 0);
      continue;
    }

    enterUsbDisplayMode();
    wakeUsbFullSpeed();
    lastHostFrameMs = millis();
    lastActivityMs = lastHostFrameMs;

    if (hdr.cmd == CMD_PING) {
      sendUsbEvent(EVT_PONG, 0, 800, 480);
    } else if (hdr.cmd == CMD_OPEN_MENU) {
      sysMenu.toggle(0);
      repaintMenuOverUsbFrame();
      sendUsbEvent(EVT_ACK, 0, hdr.cmd, 0);
    } else if (hdr.cmd == CMD_CLEAR) {
      hasHostFrame = false;
      display.clearScreen(0xFF);
      if (hostFrameBackup) memset(hostFrameBackup, 0xFF, kFrame1BitSize);
      if (sysMenu.open) {
        sticky_menu::MenuConfig cfg = {0, statusHeaderLine};
        sysMenu.drawOverlay(canvas, battery, cfg);
      }
      display.displayBuffer(flagsToRefresh(hdr.flags));
      sendUsbEvent(EVT_ACK, 0, hdr.cmd, 0);
    } else if (hdr.cmd == CMD_BW_RAW && hdr.len == kFrame1BitSize) {
      uint8_t* fb = display.getFrameBuffer();
      if (fb) {
        memcpy(fb, rxPayloadBuf, kFrame1BitSize);
        if (hostFrameBackup) memcpy(hostFrameBackup, rxPayloadBuf, kFrame1BitSize);
        hasHostFrame = true;
        if (sysMenu.open) {
          sticky_menu::MenuConfig cfg = {0, statusHeaderLine};
          sysMenu.drawOverlay(canvas, battery, cfg);
        }
        display.displayBuffer(flagsToRefresh(hdr.flags));
        sendUsbEvent(EVT_ACK, 0, hdr.cmd, 0);
      } else {
        sendUsbEvent(EVT_ACK, 4, hdr.cmd, 0);
      }
    } else if (hdr.cmd == CMD_BW_ZLIB && hdr.len > 0) {
      uint8_t* fb = display.getFrameBuffer();
      const size_t outLen = fb ? tinfl_decompress_mem_to_mem(
                                     fb, kFrame1BitSize, rxPayloadBuf, hdr.len, TINFL_FLAG_PARSE_ZLIB_HEADER)
                               : TINFL_DECOMPRESS_MEM_TO_MEM_FAILED;
      if (outLen == kFrame1BitSize) {
        if (hostFrameBackup) memcpy(hostFrameBackup, fb, kFrame1BitSize);
        hasHostFrame = true;
        if (sysMenu.open) {
          sticky_menu::MenuConfig cfg = {0, statusHeaderLine};
          sysMenu.drawOverlay(canvas, battery, cfg);
        }
        display.displayBuffer(flagsToRefresh(hdr.flags));
        sendUsbEvent(EVT_ACK, 0, hdr.cmd, 0);
      } else {
        sendUsbEvent(EVT_ACK, 5, hdr.cmd, 0);
      }
    } else if (hdr.cmd == CMD_GRAY4_ZLIB && hdr.len > 0 && grayBuf) {
      const size_t outLen = tinfl_decompress_mem_to_mem(
          grayBuf, kFrame4GraySize, rxPayloadBuf, hdr.len, TINFL_FLAG_PARSE_ZLIB_HEADER);
      if (outLen == kFrame4GraySize) {
        hasHostFrame = true;
        if (hostFrameBackup) {
          memcpy(hostFrameBackup, grayBuf + kFrame1BitSize, kFrame1BitSize);
        }
        if (sysMenu.open) {
          repaintMenuOverUsbFrame();
        } else {
          display.displayGrayscaleBase(freeink::GrayscaleMode::Absolute,
                                       freeink::FreeInkDisplay::HALF_REFRESH);
          display.copyGrayscaleBuffers(grayBuf, grayBuf + kFrame1BitSize);
          display.displayGrayBuffer(false, nullptr, true);
        }
        sendUsbEvent(EVT_ACK, 0, hdr.cmd, 0);
      } else {
        sendUsbEvent(EVT_ACK, 6, hdr.cmd, 0);
      }
    } else {
      sendUsbEvent(EVT_ACK, 7, hdr.cmd, 0);
    }
  }
}

bool checkTripleCornerTap(int px, int py) {
  if (px < 375 || py > 95) return false;
  const unsigned long now = millis();
  cornerTapTimes[cornerTapIdx % 3] = now;
  ++cornerTapIdx;
  if (cornerTapIdx >= 3) {
    const unsigned long oldest = cornerTapTimes[(cornerTapIdx - 3) % 3];
    if (now - oldest <= 1200) {
      cornerTapIdx = 0;
      return true;
    }
  }
  return false;
}

void initInteractivePeripherals() {
  if (!displayInited) {
    display.begin();
    displayInited = true;
  }
  if (!interactiveInited) {
    input.begin();
    if (!envInited) {
      envSensor.begin();
      envInited = true;
    }
    refreshEnvCacheIfDue(true);
    buzzer.begin();
    pinMode(sticky_board::kPinBtnOk, INPUT_PULLUP);
    okTracker.reset(digitalRead(sticky_board::kPinBtnOk) == LOW, millis());
    interactiveInited = true;
  }
}

void triggerFastPttToOta1() {
  if (sticky_multiboot::isSlotBootable(ESP_PARTITION_SUBTYPE_APP_OTA_1)) {
    beepShort(800, 40);
    saveRtcState();
    stopBleIfActive();
    sticky_multiboot::switchToSlot(ESP_PARTITION_SUBTYPE_APP_OTA_1,
                                   sticky_multiboot::BootIntent::PttFastStart);
  } else {
    sysMenu.open = true;
    sysMenu.selected = 1;
    snprintf(sysMenu.errorMsg, sizeof(sysMenu.errorMsg), "%s", sticky_i18n::trBundle().msg_ota1_not_ready);
    dirtyScreen = true;
  }
}

void promoteTimerModeFromButton() {
  const bool okLow = digitalRead(sticky_board::kPinBtnOk) == LOW;
  const bool upLow = digitalRead(sticky_board::kPinBtnUp) == LOW;
  const bool downLow = digitalRead(sticky_board::kPinBtnDown) == LOW;

  timerBleOnlyMode = false;
  initInteractivePeripherals();
  lastActivityMs = millis();

  if (upLow) {
    currentPage = (currentPage + 3) % 4;
  } else if (downLow) {
    currentPage = (currentPage + 1) % 4;
  } else if (okLow) {
    const unsigned long holdStart = millis();
    bool longTriggered = false;
    while (digitalRead(sticky_board::kPinBtnOk) == LOW) {
      if ((millis() - holdStart) >= sticky_multiboot::OK_LONG_PRESS_MS) {
        longTriggered = true;
        beepShort(2000, 20);
        break;
      }
      delay(10);
    }
    if (!longTriggered) {
      triggerFastPttToOta1();
      return;
    }
    okTracker.reset(true, millis());
    sysMenu.toggle(0);
  }

  dirtyScreen = true;
  renderDashboardFrame();
  saveRtcState();
}

}  // namespace

void setup() {
  sticky_multiboot::checkBootRecovery();
  BoardConfig::holdPowerRails();
  BoardConfig::releaseSdRail();

  Serial.setRxBufferSize(65536);
  Serial.begin(kUartBaud);
  setCpuFrequencyMhz(80);
  analogReadResolution(12);
#if SOC_I2C_NUM > 1
  Wire1.begin(sticky_board::kPinSensorSda, sticky_board::kPinSensorScl, 400000);
#else
  Wire.begin(sticky_board::kPinSensorSda, sticky_board::kPinSensorScl, 400000);
#endif
  rtc.begin();

  const esp_sleep_wakeup_cause_t wakeCause = esp_sleep_get_wakeup_cause();
  cachedUsbAttached = isUsbAttached();
  if (cachedUsbAttached) {
    thermalTimingActive = true;
    thermalStartMs = millis();
  }

  sticky_i18n::bootInitLocale(STICKY_LOCALE);
  snprintf(statusHeaderLine, sizeof(statusHeaderLine), "%s", sticky_i18n::trBundle().msg_ble_waiting);
  if (rtcState.magic != kRtcMagic) {
    rtcState = {kRtcMagic, 0, -1, 0, 0, 0, 0, 0, 0, 0, 0, 20, 22, 7, false, false, NAN, NAN, 0, ""};
    sticky_time::bootInitTimezone(STICKY_TIMEZONE, rtcState.posixTz, sizeof(rtcState.posixTz));
  } else {
    sticky_time::bootInitTimezone(rtcState.posixTz[0] ? rtcState.posixTz : STICKY_TIMEZONE,
                                  rtcState.posixTz, sizeof(rtcState.posixTz));
  }
#if SOC_I2C_NUM > 1
  sticky_time::syncSystemClockFromPcf8563(Wire1);
#else
  sticky_time::syncSystemClockFromPcf8563(Wire);
#endif

  currentPage = std::max(0, std::min(3, rtcState.currentPage));
  lastRenderedMinute = rtcState.lastRenderedMinute;
  refreshCounter = rtcState.refreshCounter;

  // Fast battery-saving timer wake path: no Touch/SD power-on, skip NimBLE on intermediate clock ticks
  if (!cachedUsbAttached && wakeCause == ESP_SLEEP_WAKEUP_TIMER) {
    rtcState.wakeSeq++;
    const bool dueForBleSync = (currentPage > 0) || ((rtcState.wakeSeq % 3) == 0);

    struct tm loc{};
    const bool hasTime = (rtcNowEpoch(&loc) > 0);
    const bool minuteChanged = hasTime && (loc.tm_min != lastRenderedMinute);
    dirtyScreen = (currentPage == 0 && minuteChanged);

    if (!dueForBleSync && !dirtyScreen) {
      enterBoardDeepSleep(false);
    }

    loadPersistedData();
    updateRtcStrings();

    if (!dueForBleSync && dirtyScreen) {
      refreshEnvCacheIfDue(false);
      display.begin();
      displayInited = true;
      useHalfRefresh = false;
      renderDashboardFrame();
      enterBoardDeepSleep(false);
    }

    timerBleOnlyMode = true;
    pinMode(sticky_board::kPinBtnOk, INPUT_PULLUP);
    pinMode(sticky_board::kPinBtnUp, INPUT_PULLUP);
    pinMode(sticky_board::kPinBtnDown, INPUT_PULLUP);
    lastActivityMs = millis();
    setupBle();
    return;
  }

  // Interactive boot (cold boot, slot switch, EXT1 button/IMU wake, or USB Dock Mode)
  bool wokeByOkShortCandidate = false;
  if (wakeCause == ESP_SLEEP_WAKEUP_EXT1) {
    const uint64_t extMask = esp_sleep_get_ext1_wakeup_status();
    if (extMask & (1ULL << sticky_board::kPinBtnUp)) {
      currentPage = (currentPage + 3) % 4;
    } else if (extMask & (1ULL << sticky_board::kPinBtnDown)) {
      currentPage = (currentPage + 1) % 4;
    } else if (extMask & sticky_multiboot::kWakeMaskImuInt) {
      currentPage = (currentPage + 1) % 4;
    } else if (extMask & (1ULL << sticky_board::kPinBtnOk)) {
      wokeByOkShortCandidate = true;
    }
    rtcState.wakeSeq = 0;
  }

  loadPersistedData();
  if (wakeCause != ESP_SLEEP_WAKEUP_EXT1 || !rtcState.prefsLoaded) {
    loadSdCardSharedState();
  }
  initInteractivePeripherals();
  updateRtcStrings();

  // If woken from deep sleep by a brief OK tap (<600ms already released), honor Fast-PTT optional or wake view:
  // Keep OK wake safe: show current board immediately; a subsequent short OK triggers zero-refresh Fast-PTT.
  (void)wokeByOkShortCandidate;

  setupBle();
  if (cachedUsbAttached) {
    ensureUsbBuffers();
  }

  const unsigned long now = millis();
  lastActivityMs = now;
  lastUsbPollMs = now;
  lastMarketCheckMs = now;
  lastCarouselMs = now;
  dirtyScreen = true;
  renderDashboardFrame();
  publishTelemetry();
  Serial.printf("[OTA0] ready ms=%lu usb=%d\n", millis(), cachedUsbAttached ? 1 : 0);
}

void loop() {
  processSerialFrames();

  // Drain pending BLE JSON messages
  std::vector<std::string> batch;
  if (bleMutex && xSemaphoreTake(bleMutex, pdMS_TO_TICKS(5)) == pdTRUE) {
    batch.swap(pendingPackets);
    xSemaphoreGive(bleMutex);
  }
  for (const auto& msg : batch) {
    processBlePacket(msg);
    lastActivityMs = millis();
  }

  if (timerBleOnlyMode) {
    updateRtcStrings();
    const unsigned long nowMs = millis();

    if (digitalRead(sticky_board::kPinBtnOk) == LOW ||
        digitalRead(sticky_board::kPinBtnUp) == LOW ||
        digitalRead(sticky_board::kPinBtnDown) == LOW) {
      promoteTimerModeFromButton();
      return;
    }

    const bool syncFinished =
        gotBleSyncDone ||
        (lastBleSyncMs > 0 && !bleConnected && (nowMs - lastBleSyncMs) >= kBlePostSyncLingerMs) ||
        (lastBleSyncMs > 0 && (nowMs - lastBleSyncMs) >= 2200UL) ||
        (!bleConnected && nowMs >= kBleTimerWindowMs) ||
        (bleConnected && (nowMs - bleConnectMs) >= kBleConnectedMaxMs);

    if (syncFinished) {
      if (lastBleSyncMs == 0 && !gotBleSyncDone && shouldAutoBurstWifiSync()) {
        performBurstWifiSync(false, false);
      }
      if (dirtyScreen) {
        if (currentPage == 0) refreshEnvCacheIfDue(false);
        if (!displayInited) {
          display.begin();
          displayInited = true;
        }
        useHalfRefresh = false;
        renderDashboardFrame();
      }
      enterBoardDeepSleep(false);
    }
    delay(20);
    return;
  }

  input.update();
  const unsigned long nowMs = millis();

  const bool upPressed = input.wasPressed(InputManager::BTN_UP);
  const bool downPressed = input.wasPressed(InputManager::BTN_DOWN);
  const auto okEvt = okTracker.update(digitalRead(sticky_board::kPinBtnOk) == LOW, nowMs);

  // Unified 2-stage GPIO4 auditory & sleep handling
  if (okEvt == sticky_multiboot::OkHoldEvent::MenuBeep600) {
    lastActivityMs = nowMs;
    beepShort(2000, 20);
  } else if (okEvt == sticky_multiboot::OkHoldEvent::SleepWarn3000) {
    lastActivityMs = nowMs;
    for (int i = 0; i < 3; ++i) {
      if (buzzer.present()) buzzer.tone(2400, 35);
      delay(65);
    }
  } else if (okEvt == sticky_multiboot::OkHoldEvent::SleepCommit3500) {
    sysMenu.open = false;
    const auto& tr = sticky_i18n::trBundle();
    sticky_menu::SystemMenu::drawTransitionBox(
        display, canvas, tr.msg_entering_sleep, tr.msg_release_wake_ok);
    enterBoardDeepSleep(true);
  }

  const bool okShort = (okEvt == sticky_multiboot::OkHoldEvent::ShortRelease);
  const bool okMenuToggle = (okEvt == sticky_multiboot::OkHoldEvent::MenuRelease);

  bool hasSwipeLeft = false;
  bool hasSwipeRight = false;
  float nx0 = 0, ny0 = 0, nx1 = 0, ny1 = 0;
  if (runMode == RunMode::BleDashboard && input.wasSwipe(nx0, ny0, nx1, ny1)) {
    int px0 = 0, py0 = 0, px1 = 0, py1 = 0;
    sticky_gfx::panelNormToPortrait(nx0, ny0, px0, py0);
    sticky_gfx::panelNormToPortrait(nx1, ny1, px1, py1);
    const int dx = px1 - px0;
    const int dy = py1 - py0;
    if (abs(dx) > 55 && abs(dx) > abs(dy)) {
      hasSwipeLeft = (dx < 0);
      hasSwipeRight = (dx > 0);
    }
  }

  float tnx = 0, tny = 0;
  int tapX = 0, tapY = 0;
  const bool hasTap = input.wasTouchTap(tnx, tny);
  if (hasTap) {
    sticky_gfx::panelNormToPortrait(tnx, tny, tapX, tapY);
  }

  if (upPressed || downPressed || okShort || okMenuToggle || hasSwipeLeft || hasSwipeRight || hasTap) {
    lastActivityMs = nowMs;
    if (runMode == RunMode::UsbDisplay) wakeUsbFullSpeed();
  }

  // ===== USB Secondary Display Mode Input & Lifecycle =====
  if (runMode == RunMode::UsbDisplay) {
    if (okMenuToggle) {
      sysMenu.toggle(0);
      repaintMenuOverUsbFrame();
    } else if (sysMenu.open) {
      sticky_menu::MenuConfig cfg = {0, statusHeaderLine};
      if (sysMenu.handleInput(input, display, canvas, cfg, okShort, upPressed, downPressed, hasTap, tapX, tapY)) {
        repaintMenuOverUsbFrame();
      }
    } else if (hasTap && (!hasHostFrame ? (tapX >= 375 && tapY <= 95) : checkTripleCornerTap(tapX, tapY))) {
      sysMenu.toggle(0);
      repaintMenuOverUsbFrame();
    } else {
      if (hasTap) {
        const uint16_t px = static_cast<uint16_t>(std::max(0, std::min(799, static_cast<int>(tnx * 800))));
        const uint16_t py = static_cast<uint16_t>(std::max(0, std::min(479, static_cast<int>(tny * 480))));
        sendUsbEvent(EVT_TOUCH_TAP, 0, px, py);
      }

      float hnx = 0, hny = 0;
      if (input.isTouchHeldAt(hnx, hny)) {
        wakeUsbFullSpeed();
        lastActivityMs = nowMs;
        const uint16_t px = static_cast<uint16_t>(std::max(0, std::min(799, static_cast<int>(hnx * 800))));
        const uint16_t py = static_cast<uint16_t>(std::max(0, std::min(479, static_cast<int>(hny * 480))));
        if (!wasTouchDown || abs(static_cast<int>(px) - static_cast<int>(lastPanelTouchX)) >= 6 ||
            abs(static_cast<int>(py) - static_cast<int>(lastPanelTouchY)) >= 6) {
          wasTouchDown = true;
          lastPanelTouchX = px;
          lastPanelTouchY = py;
          sendUsbEvent(EVT_TOUCH_DOWN, 1, px, py);
        }
      } else if (wasTouchDown) {
        wasTouchDown = false;
        sendUsbEvent(EVT_TOUCH_UP, 0, lastPanelTouchX, lastPanelTouchY);
      }

      if (upPressed) sendUsbEvent(EVT_BTN_PRESS, 1, 0, 0);
      if (downPressed) sendUsbEvent(EVT_BTN_PRESS, 2, 0, 0);
      if (okShort) sendUsbEvent(EVT_BTN_PRESS, 3, 0, 0);

      if (nowMs - lastImuPollMs >= 600UL) {
        lastImuPollMs = nowMs;
#if SOC_I2C_NUM > 1
        const uint8_t ori = sticky_imu::readOrientationCode(Wire1);
#else
        const uint8_t ori = sticky_imu::readOrientationCode(Wire);
#endif
        if (ori != 0xFF && ori != lastImuOrientation) {
          lastImuOrientation = ori;
          static constexpr uint16_t kDeg[4] = {0, 90, 180, 270};
          sendUsbEvent(EVT_ORIENTATION, ori, kDeg[ori & 3], 0);
        }
      }
    }

    if (nowMs - lastUsbPollMs >= 2000UL) {
      lastUsbPollMs = nowMs;
      cachedUsbAttached = isUsbAttached();
    }
    if (!cachedUsbAttached || (!sysMenu.open && (nowMs - lastHostFrameMs) >= kUsbStreamTimeoutMs)) {
      exitUsbDisplayModeToDashboard();
      renderDashboardFrame();
      return;
    }
    if (!sysMenu.open && !wasTouchDown && !isSlowUsbIdle && (nowMs - lastHostFrameMs) >= kUsbSlowIdleMs) {
      display.controllerIdle();
      setCpuFrequencyMhz(80);
      isSlowUsbIdle = true;
    }
    delay(isSlowUsbIdle ? 20 : 4);
    return;
  }

  // ===== BLE Dashboard Mode Input & Lifecycle =====
  if (okMenuToggle) {
    sysMenu.toggle(0);
    dirtyScreen = true;
  } else if (sysMenu.open) {
    sticky_menu::MenuConfig cfg = {0, statusHeaderLine};
    if (sysMenu.handleInput(input, display, canvas, cfg, okShort, upPressed, downPressed, hasTap, tapX, tapY)) {
      dirtyScreen = true;
    }
  } else {
    if (okShort) {
      triggerFastPttToOta1();
      return;
    } else if (hasTap && (tapX >= 375 && tapY <= 95)) {
      sysMenu.toggle(0);
      dirtyScreen = true;
    } else if (hasTap && ((currentPage >= 1 && tapX >= 220 && tapX < 375 && tapY <= 92) ||
                          (currentPage == 0 && tapX >= 280 && tapX <= 456 && tapY >= 272 && tapY <= 320))) {
      beepShort(2000, 35);
      performBurstWifiSync(true, true);
    } else if (hasSwipeLeft || downPressed || (hasTap && tapX > 395 && tapY > 100)) {
      currentPage = (currentPage + 1) % 4;
      lastCarouselMs = nowMs;
      dirtyScreen = true;
    } else if (hasSwipeRight || upPressed || (hasTap && tapX < 85 && tapY > 100)) {
      currentPage = (currentPage + 3) % 4;
      lastCarouselMs = nowMs;
      dirtyScreen = true;
    } else if (hasTap && tapX >= 100 && tapX <= 380 && tapY > 100) {
      if (cachedUsbAttached && currentPage >= 1) {
        carouselPaused = !carouselPaused;
        beepShort(carouselPaused ? 1400 : 1900, 30);
      }
    }
  }

  updateRtcStrings();

  // Dock Mode auto-carousel during physical TW market hours (08:55..13:37 Asia/Taipei)
  if (cachedUsbAttached && !carouselPaused && !sysMenu.open && rtcState.rotateSec >= 10) {
    const uint32_t nowEp = rtcNowEpoch();
    if (nowEp > 0 &&
        sticky_time::isTwMarketHoursUtc(static_cast<time_t>(nowEp)) &&
        !sticky_time::isTwCloseFreezeWindowUtc(static_cast<time_t>(nowEp)) &&
        (nowMs - lastCarouselMs) >= static_cast<unsigned long>(rtcState.rotateSec) * 1000UL) {
      lastCarouselMs = nowMs;
      currentPage = (currentPage <= 0 || currentPage >= 3) ? 1 : (currentPage + 1);
      dirtyScreen = true;
    }
  }

  if (nowMs - lastMarketCheckMs >= 60000UL) {
    lastMarketCheckMs = nowMs;
    if (!bleConnected && !sysMenu.open && shouldAutoBurstWifiSync()) {
      performBurstWifiSync(false, false);
    }
  }

  if (dirtyScreen) {
    renderDashboardFrame();
    publishTelemetry();
    saveRtcState();
  }

  if (nowMs - lastTelemetryMs >= 30000UL) {
    lastTelemetryMs = nowMs;
    publishTelemetry();
  }

  if (nowMs - lastUsbPollMs >= 2000UL) {
    lastUsbPollMs = nowMs;
    cachedUsbAttached = isUsbAttached();
  }

  const unsigned long idleLimit = sysMenu.open ? kMenuIdleMs : kInteractiveIdleMs;
  if (!cachedUsbAttached && (nowMs - lastActivityMs) >= idleLimit) {
    if (sysMenu.open) {
      sysMenu.open = false;
      dirtyScreen = true;
      renderDashboardFrame();
    }
    enterBoardDeepSleep(false);
  }

  delay(20);
}
