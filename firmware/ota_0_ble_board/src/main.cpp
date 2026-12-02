#include <Arduino.h>
#include <ArduinoJson.h>
#include <BatteryMonitor.h>
#include <BoardConfig.h>
#include <Buzzer.h>
#include <EnvironmentSensor.h>
#include <FreeInkDisplay.h>
#include <HTTPClient.h>
#include <I2cBusLock.h>
#include <InputManager.h>
#include <Microphone.h>
#include <Network.h>
#include <NimBLEDevice.h>
#include <PowerManager.h>
#include <Preferences.h>
#include <Rtc.h>
#include <WebServer.h>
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
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "sticky_astro.h"
#include "sticky_battery_care.h"
#include "sticky_board.h"
#include "sticky_fonts.h"
#include "sticky_frame_cache.h"
#include "sticky_gfx.h"
#include "sticky_i18n.h"
#include "sticky_imu.h"
#include "sticky_lunar.h"
#include "sticky_menu.h"
#include "sticky_multiboot.h"
#include "sticky_preferences.h"
#include "sticky_photo_clock.h"
#include "sticky_sd_bridge.h"
#include "sticky_sleep_calendar.h"
#include "sticky_sleep_image.h"
#include "sticky_brand_logo.h"
#include "sticky_time.h"
#include "sticky_voice_note_core.h"
#include "sticky_web_studio.h"
#include "usb_jtag_release.h"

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

#ifndef STICKY_LAT
#define STICKY_LAT 25.0330f
#endif

#ifndef STICKY_LON
#define STICKY_LON 121.5654f
#endif

#ifndef STICKY_VAD_AUTO_STOP
#define STICKY_VAD_AUTO_STOP 0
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
  CMD_SYNC_JSON = 0x0A,
  CMD_GET_STOCKS = 0x0B,
  CMD_GET_CONFIG = 0x0C,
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
  int16_t spark[12];
  uint8_t sparkCount;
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

constexpr uint32_t kRtcMagic = 0x53544B3D;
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
  bool clockQuietPause;
  bool imuTapWake;
  bool prefsLoaded;
  float cachedTempC;
  float cachedHumPct;
  uint32_t lastEnvReadEpoch;
  char posixTz[40];
  uint8_t clockView;
  uint8_t sleepMode;
  bool dayIncludeClock;
  uint8_t powerProfile;
  uint32_t prefsRev;
  uint32_t sleepImgRev;
  bool flip180;
  bool vadAutoStop;
  float latDeg;
  float lonDeg;
  uint8_t rotMode;
  uint8_t rotIdx;
  bool quietEnabled;
  bool buzzerEnabled;
  bool fastSwitch;
  uint8_t lastFullRefreshHour;
  bool nightSaverShown;
  uint32_t wakeTimerCnt;
  uint32_t wakeBtnCnt;
  uint32_t wakeImuCnt;
  uint32_t awakeMsTotal;
  uint32_t epdMsTotal;
  uint32_t epdWindowCnt;
  uint32_t epdFullCnt;
  uint32_t epdSkipCnt;
  uint16_t lastRemMah;
  int16_t lastCurMa;
  bool clockGray4BaseActive;
  uint8_t lastClockHour;
  uint8_t lastClockMin;
  uint8_t clockWindowPartialCnt;
  uint8_t clockSceneMode;
  int8_t lastRenderedPage;
  uint8_t lastClockRot;
  bool wasPageModeB;
  uint8_t defaultPage;
  uint8_t carouselMode;
  bool use12h;
  bool tempUnitF;
  float thermalCompC;
  bool faceDownSleep;
  uint8_t clockScrubMin;
  uint8_t lowBatCutoffPct;
  bool chgPausedByCare;       // GPIO39 HIGH = BQ25616 charging paused at 90%
  bool chgBoost100Once;       // Auto one-time 100% top-up (triggered after portable use <60% or monthly cal)
  bool sawPortableDischarge;  // True once battery dipped <60% while unplugged
  uint32_t lastFull100Epoch;  // Last 100% calibration epoch (monthly gauge calibration)
  uint32_t dockedAt100Epoch;  // When 100% boost finished on dock (auto-return to 90% after 6h)
};

RTC_DATA_ATTR StickyOta0RtcState rtcState = {
    0, 0, -1, 0, 0, 0, 0, 0, 0, 0, 0, 20, 22, 7, false, false, false, NAN, NAN, 0, "CST-8",
    0, 1, false, 1, 0, 0, false, (STICKY_VAD_AUTO_STOP != 0), static_cast<float>(STICKY_LAT),
    static_cast<float>(STICKY_LON), 0, 0, true, true, false, 255, false,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    false, 0, 0, 0, 0, -1, 0, false,
    0, 0, false, false, sticky_board::kUsbThermalCompC, true, 10, 5,
    false, false, false, 0, 0};

void initRtcStateDefaults(uint32_t magicVal = kRtcMagic) {
  rtcState = {
      magicVal, 0, -1, 0, 0, 0, 0, 0, 0, 0, 0, 20, 22, 7, false, false, false, NAN, NAN, 0, "CST-8",
      0, 1, false, 1, 0, 0, false, (STICKY_VAD_AUTO_STOP != 0), static_cast<float>(STICKY_LAT),
      static_cast<float>(STICKY_LON), 0, 0, true, true, false, 255, false,
      0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
      false, 0, 0, 0, 0, -1, 0, false,
      0, 0, false, false, sticky_board::kUsbThermalCompC, true, 10, 5,
      false, false, false, 0, 0};
}

bool frameCacheDirty = false;

struct AgendaEntry {
  char time[16] = "";
  char title[72] = "";
};

std::vector<AgendaEntry> cachedAgenda;
std::vector<sticky_sd_bridge::MemoItem> cachedMemos;
int cachedMemoIdx = 0;
int cachedQueuedCount = 0;
bool pendingWebStudioStart = false;
bool pendingSleepImgSync = false;
bool memoRecordingActive = false;
bool localSettingsOpen = false;
bool localSettingsDirty = false;
bool sleepWarnPillShown = false;
int localSettingsPage = 0;
int localSettingsSel = 0;
uint8_t* menuBackupMsb = nullptr;
uint8_t* menuBackupLsb = nullptr;
bool menuBackupValid = false;
bool menuBackupWasGray4 = false;
int menuBackupMin = -1;
unsigned long menuBackupSyncMs = 0;
bool memoDeleteConfirmOpen = false;
uint8_t autoFlipCandidate = 0xFF;
uint8_t autoFlipHits = 0;
bool imuOrientationReady = false;
sticky_web_studio::WebStudioSession webStudio;

[[noreturn]] void enterBoardDeepSleep(bool manualPowerOff = false);
void closeLocalSettings();
void initInteractivePeripherals();
void ensurePhotoClockState(bool forceReload = false);
extern std::vector<std::string> cachedPhotoList;
float applyThermalOffsetC(float rawC);
float displayTempVal(float tempC);
void formatClockHm(uint8_t hh, uint8_t mm, char* out, size_t outSz);
bool isTodayTaiwanHoliday(const struct tm& loc);
bool isBatteryCriticallyLow();
void updateSmartBatteryCare();

void onMenuRequestLocalSettings() {
  localSettingsOpen = true;
  localSettingsPage = 0;
  localSettingsSel = 0;
}

void onMenuRequestWebStudio() { pendingWebStudioStart = true; }

void onMenuSleepRequest() { enterBoardDeepSleep(true); }

sticky_sleep_calendar::CalendarFooterTelemetry buildOta0CalTelem();
sticky_menu::MenuConfig makeOta0MenuCfg();

RunMode runMode = RunMode::BleDashboard;
bool timerBleOnlyMode = false;
bool interactiveInited = false;
bool envInited = false;
bool displayInited = false;
bool bleActive = false;
bool gotBleSyncDone = false;
bool forceFullRefreshOnce = false;
bool useHalfRefresh = false;
bool carouselPaused = false;
bool cachedUsbAttached = true;

std::atomic<unsigned long> lastActivityMs{0};
std::atomic<unsigned long> bleConnectMs{0};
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
std::atomic<bool> bleConnected{false};
char statusHeaderLine[64] = "BLE: 等待樹莓派連線推播";

sticky_menu::MenuConfig makeOta0MenuCfg() {
  const auto& tr = sticky_i18n::trBundle();
  sticky_menu::MenuConfig cfg{
      0, statusHeaderLine, tr.pill_local_cfg, &onMenuRequestLocalSettings,
      tr.pill_web_short, &onMenuRequestWebStudio, &onMenuSleepRequest};
  cfg.hasCalendarTelem = true;
  cfg.calendarTelem = buildOta0CalTelem();
  return cfg;
}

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
  return rtcState.quietEnabled &&
         sticky_board::isQuietHours(cachedHour, rtcState.quietStartHour, rtcState.quietEndHour);
}

bool isInQuietWindow() {
  return sticky_board::isQuietHours(cachedHour, rtcState.quietStartHour, rtcState.quietEndHour);
}

void beepShort(uint16_t freqHz, uint16_t durMs) {
  if (rtcState.buzzerEnabled && !isNowQuiet() && buzzer.present()) {
    buzzer.tone(freqHz, durMs);
  }
}

void applyRotationIndex(uint8_t rotIdx, bool persistNvs = true) {
  const uint8_t nextRot = static_cast<uint8_t>(rotIdx & 3u);
  if (nextRot != rtcState.rotIdx) {
    rtcState.clockGray4BaseActive = false;
    forceFullRefreshOnce = true;
  }
  rtcState.rotIdx = nextRot;
  rtcState.flip180 = (rtcState.rotIdx == 2u);
  canvas.setRotation(rtcState.rotIdx);
  if (persistNvs) {
    sticky_prefs::setActiveRot(rtcState.rotIdx);
  }
}

bool shouldPollImuRotation() {
  return rtcState.rotMode == static_cast<uint8_t>(sticky_prefs::RotationMode::Auto4Way) ||
         rtcState.rotMode == static_cast<uint8_t>(sticky_prefs::RotationMode::Auto0_180);
}

void seedRetainedFrameIfOwned() {
  if (!displayInited || sticky_prefs::getGlassOwner() != 0u) return;
  auto* tmp = static_cast<uint8_t*>(
      heap_caps_malloc(kFrame1BitSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!tmp) tmp = static_cast<uint8_t*>(malloc(kFrame1BitSize));
  if (tmp) {
    if (sticky_frame_cache::loadLastFrame(tmp, kFrame1BitSize)) {
      display.seedRetainedFrame(tmp, kFrame1BitSize);
      canvas.seedPrevFrame(tmp, kFrame1BitSize);
    }
    free(tmp);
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
  JsonArrayConst sparks = doc["sparks"].as<JsonArrayConst>();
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
      const char* pc = obj["c"] | (obj["code"] | "");
      const char* pn = obj["n"] | (obj["name"] | "");
      const char* pz = obj["z"] | (obj["p"] | (obj["price"] | "--"));
      const char* pd = obj["d"] | (obj["change"] | "--");
      snprintf(dst.items[i].code, sizeof(dst.items[i].code), "%s", pc);
      snprintf(dst.items[i].name, sizeof(dst.items[i].name), "%s", pn);
      snprintf(dst.items[i].price, sizeof(dst.items[i].price), "%s", pz);
      snprintf(dst.items[i].change, sizeof(dst.items[i].change), "%s", pd);
    }
    dst.items[i].sparkCount = 0;
    if (!sparks.isNull() && i < static_cast<int>(sparks.size()) && sparks[i].is<JsonArrayConst>()) {
      int k = 0;
      for (JsonVariantConst pt : sparks[i].as<JsonArrayConst>()) {
        if (k >= 12) break;
        dst.items[i].spark[k++] = static_cast<int16_t>(pt.as<int>());
      }
      dst.items[i].sparkCount = static_cast<uint8_t>(k);
    }
    ++i;
  }
  for (; i < 4; ++i) {
    dst.items[i].code[0] = '\0';
    dst.items[i].name[0] = '\0';
    snprintf(dst.items[i].price, sizeof(dst.items[i].price), "--");
    snprintf(dst.items[i].change, sizeof(dst.items[i].change), "--");
    dst.items[i].sparkCount = 0;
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
  formatClockHm(static_cast<uint8_t>(loc.tm_hour), static_cast<uint8_t>(loc.tm_min), rtcHmStr, sizeof(rtcHmStr));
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

void writeOta0PrefsSnapshotToSd(uint32_t rev) {
  sticky_sd_bridge::ScopedSdMount sd;
  if (!sd.ok()) return;
  sticky_sd_bridge::Ota0Preferences cfg;
  sticky_sd_bridge::loadOta0Preferences(cfg);
  cfg.rotateSec = rtcState.rotateSec;
  cfg.defaultPage = static_cast<uint8_t>(std::max(0, std::min(3, currentPage)));
  cfg.imuTapWake = rtcState.imuTapWake;
  cfg.quietStartHour = rtcState.quietStartHour;
  cfg.quietEndHour = rtcState.quietEndHour;
  cfg.clockQuietPause = rtcState.clockQuietPause;
  cfg.prefsRev = rev;
  cfg.sleepMode = rtcState.sleepMode;
  cfg.clockView = rtcState.clockView;
  cfg.clockSceneMode = rtcState.clockSceneMode;
  cfg.defaultPage = rtcState.defaultPage;
  cfg.carouselMode = rtcState.carouselMode;
  cfg.use12h = rtcState.use12h;
  cfg.tempUnitF = rtcState.tempUnitF;
  cfg.thermalCompC = rtcState.thermalCompC;
  cfg.faceDownSleep = rtcState.faceDownSleep;
  cfg.clockScrubMin = rtcState.clockScrubMin;
  cfg.lowBatCutoffPct = rtcState.lowBatCutoffPct;
  cfg.dayIncludeClock = rtcState.dayIncludeClock;
  cfg.powerProfile = rtcState.powerProfile;
  cfg.flip180 = rtcState.flip180;
  cfg.vadAutoStop = rtcState.vadAutoStop;
  cfg.rotMode = rtcState.rotMode;
  cfg.activeRot = rtcState.rotIdx;
  cfg.quietEnabled = rtcState.quietEnabled;
  cfg.buzzerEnabled = rtcState.buzzerEnabled;
  cfg.fastSwitch = rtcState.fastSwitch;
  cfg.apHidden = sticky_prefs::getApHidden();
  sticky_prefs::getApPassword(cfg.apPassword, sizeof(cfg.apPassword));
  sticky_prefs::getApSsid(cfg.apSsid, sizeof(cfg.apSsid));
  sticky_prefs::getNoteUrl(cfg.noteUrl, sizeof(cfg.noteUrl));
  sticky_prefs::getSyncUrl(cfg.bleSyncUrl, sizeof(cfg.bleSyncUrl));
  sticky_prefs::getNoteToken(cfg.noteToken, sizeof(cfg.noteToken));
  cfg.latDeg = rtcState.latDeg;
  cfg.lonDeg = rtcState.lonDeg;
  snprintf(cfg.locale, sizeof(cfg.locale), "%s",
           sticky_i18n::localeCode(sticky_i18n::activeLocale()));
  sticky_sd_bridge::saveOta0Preferences(cfg);
}

void syncOta0PrefsToSd() {
  rtcState.prefsRev = sticky_prefs::bumpPrefsRev();
  writeOta0PrefsSnapshotToSd(rtcState.prefsRev);
}

void reloadMemosFromSd() {
  sticky_sd_bridge::ScopedSdMount sd;
  if (!sd.ok()) return;
  sticky_sd_bridge::loadMemosList(cachedMemos, 25);
  cachedQueuedCount = sticky_sd_bridge::countQueuedWavs();
  if (cachedMemoIdx >= static_cast<int>(cachedMemos.size()) + 1) {
    cachedMemoIdx = 0;
  }
}

bool applyPrefsObject(JsonObjectConst doc) {
  // Prevent stale Pi control.json from overwriting settings edited locally on the device
  // (AP Web Studio or On-Device Settings) across reboots. Only apply Pi prefs when Pi's
  // prefs_rev actually advances past the last applied Pi revision.
  if (!doc["prefs_rev"].isNull()) {
    const uint32_t inPiRev = doc["prefs_rev"] | 0u;
    const uint32_t lastPiRev = sticky_prefs::getPiPrefsRev();
    if (inPiRev == 0u || inPiRev <= lastPiRev) {
      return false;
    }
    sticky_prefs::setPiPrefsRev(inPiRev);
  }
  bool changed = false;
  if (doc["sleep_mode"].is<const char*>()) {
    const char* sm = doc["sleep_mode"] | "calendar";
    const uint8_t nextSm = (strcmp(sm, "image") == 0 || strcmp(sm, "custom") == 0) ? 1 : 0;
    if (rtcState.sleepMode != nextSm) {
      rtcState.sleepMode = nextSm;
      sticky_prefs::setSleepMode(nextSm == 1 ? sticky_prefs::SleepMode::CustomImage
                                             : sticky_prefs::SleepMode::Calendar);
      changed = true;
    }
  }
  if (!doc["clock_view"].isNull()) {
    const uint8_t nextCv = ((doc["clock_view"] | 0) == 1) ? 1 : 0;
    if (rtcState.clockView != nextCv) {
      rtcState.clockView = nextCv;
      sticky_prefs::setClockViewMode(nextCv == 1 ? sticky_prefs::ClockViewMode::MemoView
                                                 : sticky_prefs::ClockViewMode::PureClock);
      if (currentPage == 0) dirtyScreen = true;
      changed = true;
    }
  }
  if (!doc["day_include_clock"].isNull()) {
    const bool nextDc = doc["day_include_clock"] | false;
    if (rtcState.dayIncludeClock != nextDc) {
      rtcState.dayIncludeClock = nextDc;
      sticky_prefs::setDayIncludeClock(nextDc);
      changed = true;
    }
  }
  if (!doc["rotate_sec"].isNull()) {
    const uint16_t nextRot =
        static_cast<uint16_t>(std::max<int>(10, std::min<int>(600, doc["rotate_sec"] | 20)));
    if (rtcState.rotateSec != nextRot) {
      rtcState.rotateSec = nextRot;
      sticky_prefs::setRotateSec(nextRot);
      changed = true;
    }
  }
  if (doc["power_profile"].is<const char*>()) {
    const uint8_t nextPp = static_cast<uint8_t>(
        sticky_prefs::parsePowerProfile(doc["power_profile"] | "balanced"));
    if (rtcState.powerProfile != nextPp) {
      rtcState.powerProfile = nextPp;
      sticky_prefs::setPowerProfile(static_cast<sticky_prefs::PowerProfile>(nextPp));
      changed = true;
    }
  }
  if (!doc["rot_mode"].isNull()) {
    const int rm = doc["rot_mode"] | 0;
    const uint8_t nextRm = static_cast<uint8_t>((rm >= 0 && rm <= 5) ? rm : 0);
    if (rtcState.rotMode != nextRm) {
      rtcState.rotMode = nextRm;
      sticky_prefs::setRotationMode(static_cast<sticky_prefs::RotationMode>(nextRm));
      if (nextRm >= 2 && nextRm <= 5) {
        applyRotationIndex(static_cast<uint8_t>(nextRm - 2));
      } else if (nextRm == 1 && (rtcState.rotIdx & 1u) != 0) {
        applyRotationIndex(0u);
      }
      dirtyScreen = true;
      changed = true;
    }
  } else if (!doc["flip_180"].isNull()) {
    const bool nextFlip = doc["flip_180"] | false;
    const uint8_t nextIdx = nextFlip ? 2u : 0u;
    if (rtcState.rotIdx != nextIdx) {
      applyRotationIndex(nextIdx);
      dirtyScreen = true;
      changed = true;
    }
  }
  if (doc["clock_scene"].is<int>()) {
    const uint8_t cs = static_cast<uint8_t>(std::max(0, std::min(2, doc["clock_scene"].as<int>())));
    if (rtcState.clockSceneMode != cs) {
      rtcState.clockSceneMode = cs;
      sticky_prefs::setClockSceneMode(cs);
      forceFullRefreshOnce = true;
      dirtyScreen = true;
      changed = true;
    }
  }
  if (doc["carousel_mode"].is<int>()) {
    rtcState.carouselMode = static_cast<uint8_t>(std::max(0, std::min(2, doc["carousel_mode"].as<int>())));
    sticky_prefs::setCarouselMode(rtcState.carouselMode);
    changed = true;
  }
  if (doc["default_page"].is<int>()) {
    rtcState.defaultPage = static_cast<uint8_t>(std::max(0, std::min(3, doc["default_page"].as<int>())));
    sticky_prefs::setDefaultPage(rtcState.defaultPage);
    changed = true;
  }
  if (doc["use_12h"].is<bool>()) { rtcState.use12h = doc["use_12h"].as<bool>(); sticky_prefs::setUse12h(rtcState.use12h); forceFullRefreshOnce = true; dirtyScreen = true; changed = true; }
  if (doc["temp_unit_f"].is<bool>()) { rtcState.tempUnitF = doc["temp_unit_f"].as<bool>(); sticky_prefs::setTempUnitF(rtcState.tempUnitF); forceFullRefreshOnce = true; dirtyScreen = true; changed = true; }
  if (doc["face_down_sleep"].is<bool>()) { rtcState.faceDownSleep = doc["face_down_sleep"].as<bool>(); sticky_prefs::setFaceDownSleep(rtcState.faceDownSleep); changed = true; }
  if (doc["imu_tap_wake"].is<bool>()) { rtcState.imuTapWake = doc["imu_tap_wake"].as<bool>(); sticky_prefs::setImuTapWake(rtcState.imuTapWake); changed = true; }
  if (doc["fast_switch"].is<bool>()) { rtcState.fastSwitch = doc["fast_switch"].as<bool>(); sticky_prefs::setFastSwitch(rtcState.fastSwitch); changed = true; }
  if (!doc["thermal_comp_c"].isNull()) {
    rtcState.thermalCompC = std::max(-5.0f, std::min(2.0f, doc["thermal_comp_c"].as<float>()));
    sticky_prefs::setThermalCompC(rtcState.thermalCompC);
    changed = true;
  }
  if (doc["clock_scrub_min"].is<int>()) {
    const int sm = doc["clock_scrub_min"].as<int>();
    rtcState.clockScrubMin = (sm == 30 || sm == 60) ? static_cast<uint8_t>(sm) : 10u;
    sticky_prefs::setClockScrubMin(rtcState.clockScrubMin);
    changed = true;
  }
  if (doc["low_bat_pct"].is<int>()) {
    const int lb = doc["low_bat_pct"].as<int>();
    rtcState.lowBatCutoffPct = (lb == 10 || lb == 15) ? static_cast<uint8_t>(lb) : 5u;
    sticky_prefs::setLowBatCutoffPct(rtcState.lowBatCutoffPct);
    changed = true;
  }
  if (!doc["lat"].isNull() && !doc["lon"].isNull()) {
    const float la = doc["lat"].as<float>(), lo = doc["lon"].as<float>();
    if (la >= -90.0f && la <= 90.0f && lo >= -180.0f && lo <= 180.0f) {
      rtcState.latDeg = la; rtcState.lonDeg = lo; dirtyScreen = true; changed = true;
    }
  }
  if (!doc["buzzer_enabled"].isNull()) {
    const bool nextBuz = doc["buzzer_enabled"] | true;
    if (rtcState.buzzerEnabled != nextBuz) {
      rtcState.buzzerEnabled = nextBuz;
      sticky_prefs::setBuzzerEnabled(nextBuz);
      changed = true;
    }
  }
  if (!doc["quiet_enabled"].isNull()) {
    const bool nextQuiet = doc["quiet_enabled"] | true;
    if (rtcState.quietEnabled != nextQuiet) {
      rtcState.quietEnabled = nextQuiet;
      sticky_prefs::setQuietEnabled(nextQuiet);
      changed = true;
    }
  }
  if (!doc["clock_quiet_pause"].isNull()) {
    const bool nextPause = doc["clock_quiet_pause"] | false;
    if (rtcState.clockQuietPause != nextPause) {
      rtcState.clockQuietPause = nextPause;
      sticky_prefs::setClockQuietPause(nextPause);
      changed = true;
    }
  }
  if (!doc["quiet_start_hour"].isNull() || !doc["quiet_end_hour"].isNull()) {
    const uint8_t qs = static_cast<uint8_t>((doc["quiet_start_hour"] | rtcState.quietStartHour) % 24);
    const uint8_t qe = static_cast<uint8_t>((doc["quiet_end_hour"] | rtcState.quietEndHour) % 24);
    if (rtcState.quietStartHour != qs || rtcState.quietEndHour != qe) {
      rtcState.quietStartHour = qs;
      rtcState.quietEndHour = qe;
      sticky_prefs::setQuietHours(qs, qe);
      changed = true;
    }
  }
  if (!doc["vad_auto_stop"].isNull()) {
    const bool nextVad = doc["vad_auto_stop"] | false;
    if (rtcState.vadAutoStop != nextVad) {
      rtcState.vadAutoStop = nextVad;
      sticky_prefs::setVadAutoStop(nextVad);
      changed = true;
    }
  }
  if (!doc["home_panel_lock"].isNull()) {
    const bool nextLock = doc["home_panel_lock"] | false;
    if (sticky_prefs::getHomePanelLock() != nextLock) {
      sticky_prefs::setHomePanelLock(nextLock);
      changed = true;
    }
  }
  const uint32_t incImgRev = doc["sleep_img_rev"] | 0u;
  if (incImgRev > 0 && incImgRev != sticky_prefs::getSleepImageRev()) {
    rtcState.sleepImgRev = incImgRev;
    pendingSleepImgSync = true;
  }
  if (changed) {
    syncOta0PrefsToSd();
  }
  return changed;
}

void applyEnvObject(JsonObjectConst doc) {
  if (!doc["lat"].isNull() && !doc["lon"].isNull()) {
    const float lat = doc["lat"] | static_cast<float>(STICKY_LAT);
    const float lon = doc["lon"] | static_cast<float>(STICKY_LON);
    if (lat >= -90.0f && lat <= 90.0f && lon >= -180.0f && lon <= 180.0f) {
      rtcState.latDeg = lat;
      rtcState.lonDeg = lon;
      sticky_prefs::setGeoCoords(lat, lon);
    }
  }
  const uint32_t holYm = doc["holiday_ym"] | 0u;
  if (holYm >= 202401u) {
    const uint32_t holMask = doc["holiday_mask"] | 0u;
    const uint8_t holDay = static_cast<uint8_t>(doc["holiday_day"] | 0);
    const char* holLbl = doc["holiday_label"] | "";
    sticky_prefs::setHolidayCache(holYm, holMask, holDay, holLbl);
  }
  const uint32_t wTs = doc["weather_ts"] | (doc["ts"] | 0u);
  const int wCode = doc["weather_code"] | (doc["code"] | 255);
  if (wTs > 0 && wCode >= 0 && wCode < 255) {
    const float tMinRaw = doc["weather_tmin"] | (doc["tmin"] | 20.0f);
    const float tMaxRaw = doc["weather_tmax"] | (doc["tmax"] | 26.0f);
    const int popRaw = doc["weather_pop"] | (doc["pop"] | 0);
    const int16_t tMin10 = static_cast<int16_t>(std::lround(tMinRaw * 10.0f));
    const int16_t tMax10 = static_cast<int16_t>(std::lround(tMaxRaw * 10.0f));
    const uint8_t pop = static_cast<uint8_t>(std::max(0, std::min(100, popRaw)));
    sticky_prefs::setWeatherCache(wTs, static_cast<uint8_t>(wCode), tMin10, tMax10, pop);

    sticky_prefs::HourlyWeatherSlot slots[3];
    if (doc["weather_slots"].is<JsonArrayConst>()) {
      int si = 0;
      for (JsonObjectConst so : doc["weather_slots"].as<JsonArrayConst>()) {
        if (si >= 3) break;
        const int h = so["h"] | 255;
        const int sc = so["code"] | 255;
        if (h >= 0 && h <= 23 && sc >= 0 && sc < 255) {
          slots[si].hour = static_cast<uint8_t>(h);
          slots[si].wmoCode = static_cast<uint8_t>(sc);
          slots[si].tempC = static_cast<int8_t>(std::max(-50, std::min(60, so["t"] | 20)));
          slots[si].pop = static_cast<uint8_t>(std::max(0, std::min(100, so["pop"] | 0)));
          ++si;
        }
      }
    }
    const int curCode = doc["weather_cur_code"] | wCode;
    const int16_t curTemp10 = doc["weather_cur_temp"].isNull()
                                  ? tMax10
                                  : static_cast<int16_t>(std::lround((doc["weather_cur_temp"] | 22.0f) * 10.0f));
    const uint8_t curPop = doc["weather_cur_pop"].isNull()
                               ? pop
                               : static_cast<uint8_t>(std::max(0, std::min(100, doc["weather_cur_pop"] | 0)));
    sticky_prefs::setWeatherForecastCache(
        wTs, curTemp10, static_cast<uint8_t>((curCode >= 0 && curCode < 255) ? curCode : wCode), curPop, slots);
    if (currentPage == 0) dirtyScreen = true;
  }
}

void applyAgendaArray(JsonArrayConst arr, bool persist = true) {
  std::vector<AgendaEntry> next;
  for (JsonObjectConst obj : arr) {
    if (next.size() >= 5) break;
    AgendaEntry e;
    snprintf(e.time, sizeof(e.time), "%s", obj["t"] | (obj["time"] | ""));
    snprintf(e.title, sizeof(e.title), "%s", obj["s"] | (obj["title"] | ""));
    if (e.title[0] != '\0') next.push_back(e);
  }
  cachedAgenda.swap(next);
  if (persist) {
    JsonDocument doc;
    JsonArray outArr = doc.to<JsonArray>();
    for (const auto& e : cachedAgenda) {
      JsonObject o = outArr.add<JsonObject>();
      o["t"] = e.time;
      o["s"] = e.title;
    }
    std::string raw;
    serializeJson(doc, raw);
    saveJsonString("agenda", raw);
  }
  if (currentPage == 0 && runMode == RunMode::BleDashboard) dirtyScreen = true;
}

void applyMemosArray(JsonArrayConst arr) {
  std::vector<sticky_sd_bridge::MemoItem> merged;
  for (const auto& m : cachedMemos) {
    if (!m.uploaded) merged.push_back(m);
  }
  for (JsonObjectConst obj : arr) {
    if (merged.size() >= 25) break;
    sticky_sd_bridge::MemoItem item;
    snprintf(item.id, sizeof(item.id), "%s", obj["id"] | "");
    snprintf(item.ts, sizeof(item.ts), "%s", obj["ts"] | "");
    snprintf(item.title, sizeof(item.title), "%s", obj["title"] | "語音備忘錄");
    snprintf(item.body, sizeof(item.body), "%s", obj["body"] | "");
    snprintf(item.source, sizeof(item.source), "%s", obj["source"] | "pi");
    item.uploaded = true;
    if (item.title[0] != '\0' || item.body[0] != '\0') {
      merged.push_back(item);
    }
  }
  if (!merged.empty()) {
    cachedMemos.swap(merged);
    if (currentPage == 0 && rtcState.clockView == 1) dirtyScreen = true;
  }
}

void loadPersistedData() {
  const auto& tr = sticky_i18n::trBundle();
  initDefaultWatchlist();
  snprintf(noticeTitle, sizeof(noticeTitle), "%s", tr.title_notice_default);
  snprintf(noticeTime, sizeof(noticeTime), "%s", tr.lbl_board_standby);
  snprintf(noticeBody, sizeof(noticeBody), "%s", tr.msg_notice_welcome);
  rtcState.sleepMode =
      (sticky_prefs::getSleepMode() == sticky_prefs::SleepMode::CustomImage) ? 1 : 0;
  rtcState.clockSceneMode = sticky_prefs::getClockSceneMode();
  rtcState.defaultPage = sticky_prefs::getDefaultPage();
  rtcState.carouselMode = sticky_prefs::getCarouselMode();
  rtcState.use12h = sticky_prefs::getUse12h();
  rtcState.tempUnitF = sticky_prefs::getTempUnitF();
  rtcState.thermalCompC = sticky_prefs::getThermalCompC();
  rtcState.faceDownSleep = sticky_prefs::getFaceDownSleep();
  rtcState.clockScrubMin = sticky_prefs::getClockScrubMin();
  rtcState.lowBatCutoffPct = sticky_prefs::getLowBatCutoffPct();
  rtcState.rotateSec = sticky_prefs::getRotateSec();
  rtcState.imuTapWake = sticky_prefs::getImuTapWake();
  rtcState.clockView =
      (sticky_prefs::getClockViewMode() == sticky_prefs::ClockViewMode::MemoView) ? 1 : 0;
  rtcState.dayIncludeClock = sticky_prefs::getDayIncludeClock();
  rtcState.powerProfile = static_cast<uint8_t>(sticky_prefs::getPowerProfile());
  rtcState.rotMode = static_cast<uint8_t>(sticky_prefs::getRotationMode());
  rtcState.rotIdx = sticky_prefs::resolveInitialRotation(
      static_cast<sticky_prefs::RotationMode>(rtcState.rotMode));
  rtcState.flip180 = (rtcState.rotIdx == 2u);
  rtcState.quietEnabled = sticky_prefs::getQuietEnabled();
  rtcState.clockQuietPause = sticky_prefs::getClockQuietPause();
  sticky_prefs::getQuietHours(rtcState.quietStartHour, rtcState.quietEndHour);
  rtcState.prefsRev = sticky_prefs::getPrefsRev();
  rtcState.buzzerEnabled = sticky_prefs::getBuzzerEnabled();
  rtcState.fastSwitch = sticky_prefs::getFastSwitch();
  rtcState.vadAutoStop = sticky_prefs::getVadAutoStop();
  sticky_prefs::getGeoCoords(rtcState.latDeg, rtcState.lonDeg,
                             static_cast<float>(STICKY_LAT), static_cast<float>(STICKY_LON));
  canvas.setRotation(rtcState.rotIdx);
  rtcState.sleepImgRev = sticky_prefs::getSleepImageRev();

  if (!prefs.begin("sticky_ble", true)) return;
  bool hasNvsStocks = false;
  for (int i = 1; i <= 3; ++i) {
    char key[8];
    snprintf(key, sizeof(key), "sp%d", i);
    String raw = prefs.getString(key, "");
    if (!raw.isEmpty()) {
      JsonDocument doc;
      if (deserializeJson(doc, raw) == DeserializationError::Ok) {
        if (applyStockPageJson(doc.as<JsonObjectConst>())) hasNvsStocks = true;
      }
    }
  }
  if (!hasNvsStocks) {
    std::string sdStocks;
    if (sticky_sd_bridge::readTextFile("/sticky/stocks_override.json", sdStocks, 8192)) {
      JsonDocument sdoc;
      if (deserializeJson(sdoc, sdStocks) == DeserializationError::Ok && sdoc["pages"].is<JsonArrayConst>()) {
        for (JsonObjectConst pg : sdoc["pages"].as<JsonArrayConst>()) {
          applyStockPageJson(pg);
        }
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
  String agRaw = prefs.getString("agenda", "");
  if (!agRaw.isEmpty()) {
    JsonDocument doc;
    if (deserializeJson(doc, agRaw) == DeserializationError::Ok && doc.is<JsonArray>()) {
      applyAgendaArray(doc.as<JsonArrayConst>(), false);
    }
  }
  String savedTz = prefs.getString("tz", "");
  if (!savedTz.isEmpty() && !sticky_time::isPlaceholderOrEmpty(savedTz.c_str())) {
    sticky_time::applyTimeZone(savedTz.c_str(), rtcState.posixTz, sizeof(rtcState.posixTz), true);
  }
  prefs.end();
}

void loadSdCardSharedState() {
  if (!sticky_board::isSdCardDetectLow()) {
    rtcState.prefsLoaded = true;
    return;
  }
  sticky_sd_bridge::ScopedSdMount sd;
  if (!sd.ok()) {
    rtcState.prefsLoaded = true;
    return;
  }
  if (!rtcState.prefsLoaded) {
    const uint32_t nvsRev = sticky_prefs::getPrefsRev();
    sticky_sd_bridge::Ota0Preferences cfg;
    const bool hasSdCfg = sticky_sd_bridge::loadOta0Preferences(cfg);
    if (hasSdCfg && cfg.prefsRev > nvsRev) {
      rtcState.rotateSec = cfg.rotateSec;
      rtcState.imuTapWake = cfg.imuTapWake;
      rtcState.quietStartHour = cfg.quietStartHour;
      rtcState.quietEndHour = cfg.quietEndHour;
      rtcState.clockQuietPause = cfg.clockQuietPause;
      rtcState.sleepMode = cfg.sleepMode;
      rtcState.clockView = cfg.clockView;
      rtcState.clockSceneMode = cfg.clockSceneMode;
      rtcState.defaultPage = std::min<uint8_t>(3u, cfg.defaultPage);
      rtcState.carouselMode = std::min<uint8_t>(2u, cfg.carouselMode);
      rtcState.use12h = cfg.use12h;
      rtcState.tempUnitF = cfg.tempUnitF;
      rtcState.thermalCompC = cfg.thermalCompC;
      rtcState.faceDownSleep = cfg.faceDownSleep;
      rtcState.clockScrubMin = cfg.clockScrubMin;
      rtcState.lowBatCutoffPct = cfg.lowBatCutoffPct;
      sticky_prefs::setClockSceneMode(cfg.clockSceneMode);
      sticky_prefs::setDefaultPage(rtcState.defaultPage);
      sticky_prefs::setCarouselMode(rtcState.carouselMode);
      sticky_prefs::setUse12h(rtcState.use12h);
      sticky_prefs::setTempUnitF(rtcState.tempUnitF);
      sticky_prefs::setThermalCompC(rtcState.thermalCompC);
      sticky_prefs::setFaceDownSleep(rtcState.faceDownSleep);
      sticky_prefs::setClockScrubMin(rtcState.clockScrubMin);
      sticky_prefs::setLowBatCutoffPct(rtcState.lowBatCutoffPct);
      sticky_prefs::setRotateSec(rtcState.rotateSec);
      sticky_prefs::setImuTapWake(rtcState.imuTapWake);
      rtcState.dayIncludeClock = cfg.dayIncludeClock;
      rtcState.powerProfile = cfg.powerProfile;
      rtcState.rotMode = cfg.rotMode;
      rtcState.quietEnabled = cfg.quietEnabled;
      rtcState.buzzerEnabled = cfg.buzzerEnabled;
      rtcState.fastSwitch = cfg.fastSwitch;
      if (cfg.rotMode >= 2 && cfg.rotMode <= 5) {
        rtcState.rotIdx = static_cast<uint8_t>(cfg.rotMode - 2);
      } else {
        rtcState.rotIdx = static_cast<uint8_t>(cfg.activeRot & 3u);
        if (cfg.rotMode == 1 && (rtcState.rotIdx & 1u) != 0) rtcState.rotIdx = 0u;
      }
      rtcState.flip180 = (rtcState.rotIdx == 2u);
      rtcState.vadAutoStop = cfg.vadAutoStop;
      rtcState.latDeg = cfg.latDeg;
      rtcState.lonDeg = cfg.lonDeg;
      sticky_prefs::setRotationMode(static_cast<sticky_prefs::RotationMode>(cfg.rotMode));
      applyRotationIndex(rtcState.rotIdx);
      sticky_prefs::setSleepMode(cfg.sleepMode == 1 ? sticky_prefs::SleepMode::CustomImage
                                                    : sticky_prefs::SleepMode::Calendar);
      sticky_prefs::setClockViewMode(cfg.clockView == 1 ? sticky_prefs::ClockViewMode::MemoView
                                                        : sticky_prefs::ClockViewMode::PureClock);
      sticky_prefs::setDayIncludeClock(cfg.dayIncludeClock);
      sticky_prefs::setPowerProfile(static_cast<sticky_prefs::PowerProfile>(cfg.powerProfile));
      sticky_prefs::setQuietEnabled(cfg.quietEnabled);
      sticky_prefs::setClockQuietPause(cfg.clockQuietPause);
      sticky_prefs::setQuietHours(cfg.quietStartHour, cfg.quietEndHour);
      sticky_prefs::setBuzzerEnabled(cfg.buzzerEnabled);
      sticky_prefs::setFastSwitch(cfg.fastSwitch);
      sticky_prefs::setVadAutoStop(cfg.vadAutoStop);
      sticky_prefs::setGeoCoords(cfg.latDeg, cfg.lonDeg);
      sticky_prefs::setApHidden(cfg.apHidden);
      if (!sticky_time::isPlaceholderOrEmpty(cfg.apSsid)) sticky_prefs::setApSsid(cfg.apSsid);
      if (!sticky_time::isPlaceholderOrEmpty(cfg.apPassword) && strlen(cfg.apPassword) >= 8) {
        sticky_prefs::setApPassword(cfg.apPassword);
      }
      if (!sticky_time::isPlaceholderOrEmpty(cfg.noteUrl)) sticky_prefs::setNoteUrl(cfg.noteUrl);
      if (!sticky_time::isPlaceholderOrEmpty(cfg.bleSyncUrl)) sticky_prefs::setSyncUrl(cfg.bleSyncUrl);
      if (!sticky_time::isPlaceholderOrEmpty(cfg.noteToken)) sticky_prefs::setNoteToken(cfg.noteToken);
      currentPage = cfg.defaultPage;
      if (!sticky_time::isPlaceholderOrEmpty(cfg.timezone)) {
        sticky_time::applyTimeZone(cfg.timezone, rtcState.posixTz, sizeof(rtcState.posixTz), true);
        saveJsonString("tz", rtcState.posixTz);
      }
      if (!sticky_time::isPlaceholderOrEmpty(cfg.locale)) {
        sticky_i18n::setActiveLocale(sticky_i18n::parseLocale(cfg.locale), true);
        loadPersistedData();
      }
      rtcState.prefsRev = cfg.prefsRev;
      sticky_prefs::setPrefsRev(cfg.prefsRev);
    } else if (!hasSdCfg || cfg.prefsRev < nvsRev || (nvsRev == 0u && cfg.prefsRev == 0u)) {
      // NVS is authoritative (newer or legacy v2.5 SD file without revision) -> sync NVS out to SD
      rtcState.prefsRev = (nvsRev == 0u) ? sticky_prefs::bumpPrefsRev() : nvsRev;
      writeOta0PrefsSnapshotToSd(rtcState.prefsRev);
    } else {
      rtcState.prefsRev = nvsRev;
    }
    rtcState.prefsLoaded = true;
  }

  reloadMemosFromSd();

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

bool readBq27220Extras(int16_t& curMa, uint16_t& remMah) {
  const auto& g = BoardConfig::ACTIVE.batteryGauge;
  if (g.gaugeAddr == 0) return false;
  const freeink::I2cBusLock busLock;
#if SOC_I2C_NUM > 1
  TwoWire& w = (g.i2cBus == 1) ? Wire1 : Wire;
#else
  TwoWire& w = Wire;
#endif
  auto rd16 = [&](uint8_t reg, uint16_t& out) -> bool {
    w.beginTransmission(g.gaugeAddr);
    w.write(reg);
    if (w.endTransmission(false) != 0) return false;
    if (w.requestFrom(g.gaugeAddr, static_cast<uint8_t>(2), static_cast<uint8_t>(true)) < 2) return false;
    const uint8_t lo = w.read();
    const uint8_t hi = w.read();
    out = static_cast<uint16_t>(lo) | (static_cast<uint16_t>(hi) << 8);
    return true;
  };
  uint16_t rawCur = 0, rawRem = 0;
  bool ok = false;
  if (rd16(0x0Cu, rawCur)) {
    curMa = static_cast<int16_t>(rawCur);
    ok = true;
  }
  if (rd16(0x10u, rawRem)) {
    remMah = rawRem;
    ok = true;
  }
  return ok;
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

void drawClockPage(bool nightSaverMode = false);

sticky_sleep_calendar::CalendarFooterTelemetry buildOta0CalTelem() {
  sticky_sleep_calendar::CalendarFooterTelemetry out{};
  if (!isnan(rtcState.cachedTempC)) {
    out.tempC = applyThermalOffsetC(rtcState.cachedTempC);
  }
  if (!isnan(rtcState.cachedHumPct)) out.humPct = rtcState.cachedHumPct;
  uint16_t pct = 0;
  if (battery.readPercentageChecked(pct)) out.batPct = static_cast<int>(pct);
  out.charging = battery.isCharging();
  return out;
}

[[noreturn]] void enterBoardDeepSleep(bool manualPowerOff) {
  closeLocalSettings();
  rtcState.awakeMsTotal += static_cast<uint32_t>(millis());
  saveRtcState();
  stopBleIfActive();
  Serial.flush();

  uint64_t manualSleepUs = 0ULL;
  if (manualPowerOff && displayInited) {
    rtcState.nightSaverShown = false;
    uint8_t* fb = display.getFrameBuffer();
    const bool useCalendarSleep = (sticky_prefs::getSleepMode() == sticky_prefs::SleepMode::Calendar);
    if (fb && useCalendarSleep) {
      struct tm loc{};
      uint32_t nowEp = 0;
#if SOC_I2C_NUM > 1
      const bool hasTm = sticky_sleep_calendar::readCurrentLocalTm(Wire1, loc, &nowEp);
#else
      const bool hasTm = sticky_sleep_calendar::readCurrentLocalTm(Wire, loc, &nowEp);
#endif
      canvas.enableGray4();
      uint8_t* lsb = const_cast<uint8_t*>(canvas.lsbBuffer());
      const auto calTelem = buildOta0CalTelem();
      sticky_sleep_calendar::renderStyle2CalendarGray4(fb, lsb, hasTm ? &loc : nullptr, &calTelem);
      if (canvas.hasGray4()) {
        display.displayGrayscaleBase(freeink::GrayscaleMode::Absolute,
                                     freeink::FreeInkDisplay::HALF_REFRESH, false);
        display.copyGrayscaleLsbBuffers(lsb);
        display.copyGrayscaleMsbBuffers(fb);
        display.displayGrayBuffer(false, nullptr, true);
      } else {
        display.displayBuffer(freeink::FreeInkDisplay::FULL_REFRESH);
      }
      sticky_prefs::setGlassOwner(0u);
      sticky_frame_cache::saveLastFrame(fb, kFrame1BitSize);
      frameCacheDirty = false;
      sticky_prefs::setSleepCalendarActive(true);
      manualSleepUs = sticky_sleep_calendar::computeSleepUsToNextMidnight(nowEp);
    } else if (fb) {
      sticky_prefs::setSleepCalendarActive(false);
      bool renderedCustom = false;
      // Try 96KB 4-Grayscale first (SD or Flash), then fallback to 48KB 1-bit
      if (canvas.hasGray4()) {
        uint8_t* gbuf = static_cast<uint8_t*>(
            heap_caps_malloc(sticky_sleep_image::kGray4Bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (!gbuf) gbuf = static_cast<uint8_t*>(malloc(sticky_sleep_image::kGray4Bytes));
        if (gbuf) {
          size_t got = 0;
          bool hasG4 = sticky_sd_bridge::readBinaryExact(
              sticky_sleep_image::kSdSleepBinPath, gbuf, sticky_sleep_image::kGray4Bytes);
          if (!hasG4) {
            hasG4 = sticky_sleep_image::loadFromFlashEx(gbuf, sticky_sleep_image::kGray4Bytes, &got) &&
                    got == sticky_sleep_image::kGray4Bytes;
          }
          if (hasG4) {
            uint8_t* lsb = const_cast<uint8_t*>(canvas.lsbBuffer());
            memcpy(lsb, gbuf, kFrame1BitSize);
            memcpy(fb, gbuf + kFrame1BitSize, kFrame1BitSize);
            display.displayGrayscaleBase(freeink::GrayscaleMode::Absolute,
                                         freeink::FreeInkDisplay::FULL_REFRESH, false);
            display.copyGrayscaleLsbBuffers(lsb);
            display.copyGrayscaleMsbBuffers(fb);
            display.displayGrayBuffer(false, nullptr, true);
            delay(150);
            sticky_frame_cache::invalidate();
            sticky_prefs::setGlassOwner(0xFEu);
            renderedCustom = true;
          }
          free(gbuf);
        }
      }
      if (!renderedCustom) {
        bool has1B = sticky_sd_bridge::readBinaryExact(sticky_sleep_image::kSdSleepBinPath, fb, kFrame1BitSize);
        if (!has1B) has1B = sticky_sleep_image::loadFromFlash(fb, kFrame1BitSize);
        if (has1B) {
          display.displayBuffer(freeink::FreeInkDisplay::FULL_REFRESH);
          sticky_frame_cache::invalidate();
          sticky_prefs::setGlassOwner(0xFEu);  // Clear artwork cleanly on wake
          renderedCustom = true;
        }
      }
      if (!renderedCustom) {
        canvas.clear(true);
        const int cw = canvas.width();
        const int ch = canvas.height();
        const int logoCy = (ch >= 600) ? (ch / 2 - 58) : (ch / 2 - 36);
        sticky_brand_logo::drawCentered(canvas, cw / 2, logoCy);
        const int titleY = logoCy + (sticky_brand_logo::kHeight / 2) + 28;
        canvas.drawCenteredText(kFont26, cw / 2, titleY, "reTerminal Sticky v2.9", true);
        canvas.drawCenteredText(
            kFont20, cw / 2, titleY + 38,
            sticky_i18n::isEn() ? "Press OK to Wake" : "按 OK 鍵喚醒", true);
        display.displayBuffer(freeink::FreeInkDisplay::FULL_REFRESH);
        sticky_frame_cache::invalidate();
        sticky_prefs::setGlassOwner(0xFEu);
        frameCacheDirty = false;
      }
    }
    sticky_multiboot::waitForWakeButtonsRelease(sticky_multiboot::kWakeMaskOkOnly);
  } else if (!manualPowerOff) {
    sticky_prefs::setSleepCalendarActive(false);
    if (displayInited && !sysMenu.open && frameCacheDirty && display.getFrameBuffer() != nullptr) {
      sticky_frame_cache::saveLastFrame(display.getFrameBuffer(), kFrame1BitSize);
      frameCacheDirty = false;
    }
  }

  uint64_t sleepUs = manualSleepUs;
  if (!manualPowerOff) {
    struct tm loc{};
    const uint32_t nowEp = rtcNowEpoch(&loc);
    const auto pwrProf = static_cast<sticky_prefs::PowerProfile>(rtcState.powerProfile);
    if (currentPage == 0) {
      const bool clockPausedAtNight =
          (nowEp > 0 && isInQuietWindow() && sticky_prefs::ota0QuietSkipClock(pwrProf));
      if (clockPausedAtNight) {
        sleepUs = kQuietClosedSleepUs;
        // Draw anti-mislead Night Saver Moon Aperture once before pausing clock ticks
        if (!rtcState.nightSaverShown && rtcState.clockView == 0) {
          rtcState.nightSaverShown = true;
          if (!displayInited) {
            display.begin();
            displayInited = true;
            canvas.enableGray4();
            seedRetainedFrameIfOwned();
          }
          setCpuFrequencyMhz(240);
          canvas.clear(true);
          drawClockPage(true);
          canvas.present4G();
          sticky_prefs::setGlassOwner(0u);
          sticky_frame_cache::saveLastFrame(display.getFrameBuffer(), kFrame1BitSize);
          setCpuFrequencyMhz(80);
        }
      } else if (nowEp > 0) {
        rtcState.nightSaverShown = false;
        const uint32_t stepSec = sticky_prefs::ota0ClockStepSec(pwrProf);
        const int secOfHour = loc.tm_min * 60 + loc.tm_sec;
        const int remSec = static_cast<int>(stepSec) - (secOfHour % static_cast<int>(stepSec)) + 1;
        sleepUs = static_cast<uint64_t>(std::max(5, remSec)) * 1000000ULL;
      } else {
        rtcState.nightSaverShown = false;
        sleepUs = static_cast<uint64_t>(sticky_prefs::ota0ClockStepSec(pwrProf)) * 1000000ULL;
      }
    } else if (nowEp > 0 && isNowQuiet() && !sticky_time::isTwMarketHoursUtc(static_cast<time_t>(nowEp))) {
      sleepUs = kQuietClosedSleepUs;
    } else {
      sleepUs = kStockSleepUs;
    }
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
  sticky_multiboot::enterSafeDeepSleep(wakeMask, sleepUs);
}

std::atomic<uint32_t> bleActivePasskey{0};
std::atomic<bool> blePasskeyDirty{false};

class ServerCallbacks final : public NimBLEServerCallbacks {
 public:
  uint32_t onPassKeyDisplay() override {
    const uint32_t pin = 100000u + (esp_random() % 900000u);
    bleActivePasskey.store(pin, std::memory_order_relaxed);
    blePasskeyDirty.store(true, std::memory_order_relaxed);
    const unsigned long now = millis();
    bleConnectMs.store(now, std::memory_order_relaxed);
    lastActivityMs.store(now, std::memory_order_relaxed);
    return pin;
  }
  void onAuthenticationComplete(NimBLEConnInfo&) override {
    bleActivePasskey.store(0, std::memory_order_relaxed);
    blePasskeyDirty.store(true, std::memory_order_relaxed);
  }
  void onConnect(NimBLEServer*, NimBLEConnInfo&) override {
    bleConnected.store(true, std::memory_order_relaxed);
    const unsigned long now = millis();
    bleConnectMs.store(now, std::memory_order_relaxed);
    lastActivityMs.store(now, std::memory_order_relaxed);
    if (bleMutex && xSemaphoreTake(bleMutex, pdMS_TO_TICKS(20)) == pdTRUE) {
      snprintf(statusHeaderLine, sizeof(statusHeaderLine), "%s", sticky_i18n::trBundle().msg_ble_connected);
      xSemaphoreGive(bleMutex);
    }
  }
  void onDisconnect(NimBLEServer*, NimBLEConnInfo&, int) override {
    bleConnected.store(false, std::memory_order_relaxed);
    if (bleActivePasskey.exchange(0, std::memory_order_relaxed) != 0) blePasskeyDirty.store(true, std::memory_order_relaxed);
    const auto& tr = sticky_i18n::trBundle();
    if (bleMutex && xSemaphoreTake(bleMutex, pdMS_TO_TICKS(20)) == pdTRUE) {
      snprintf(statusHeaderLine, sizeof(statusHeaderLine), "%s",
               lastBleSyncMs > 0 ? tr.msg_ble_standby : tr.msg_ble_waiting);
      xSemaphoreGive(bleMutex);
    }
    if (!timerBleOnlyMode && bleActive) {
      NimBLEDevice::startAdvertising();
    }
  }
};

class RxCallbacks final : public NimBLECharacteristicCallbacks {
 public:
  void onWrite(NimBLECharacteristic* pChar, NimBLEConnInfo&) override {
    const unsigned long now = millis();
    lastActivityMs.store(now, std::memory_order_relaxed);
    bleConnectMs.store(now, std::memory_order_relaxed);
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
  // Enforce BLE Secure Connections + MITM 6-digit Passkey + Bonding (prevents unauthorized nearby access)
  NimBLEDevice::setSecurityAuth(true, true, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY);

  NimBLEServer* server = NimBLEDevice::createServer();
  server->setCallbacks(&serverCb);

  NimBLEService* svc = server->createService(kServiceUuid);
  NimBLECharacteristic* rxChar = svc->createCharacteristic(
      kRxCharUuid, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_ENC | NIMBLE_PROPERTY::WRITE_AUTHEN);
  rxChar->setCallbacks(&rxCb);

  txChar = svc->createCharacteristic(
      kTxCharUuid, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::READ_ENC | NIMBLE_PROPERTY::READ_AUTHEN | NIMBLE_PROPERTY::NOTIFY);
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
  if (timerBleOnlyMode) {
    adv->setMinInterval(320);
    adv->setMaxInterval(480);
  } else {
    adv->setMinInterval(80);
    adv->setMaxInterval(160);
  }
  adv->start();
  bleActive = true;
}

void updateRtcStrings() {
  struct tm loc{};
  const uint32_t nowEp = rtcNowEpoch(&loc);
  if (nowEp > 0) {
    const auto& tr = sticky_i18n::trBundle();
    snprintf(rtcDateStr, sizeof(rtcDateStr), "%04d-%02d-%02d", loc.tm_year + 1900, loc.tm_mon + 1, loc.tm_mday);
    formatClockHm(static_cast<uint8_t>(loc.tm_hour), static_cast<uint8_t>(loc.tm_min), rtcHmStr, sizeof(rtcHmStr));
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

void buildActiveStocksJson(std::string& out) {
  JsonDocument doc;
  doc["t"] = "stocks";
  JsonArray arr = doc["pages"].to<JsonArray>();
  for (int p = 0; p < 3; ++p) {
    JsonObject pg = arr.add<JsonObject>();
    pg["p"] = p + 1;
    pg["title"] = stockPages[p].title;
    pg["note"] = stockPages[p].subtitle;
    JsonArray items = pg["items"].to<JsonArray>();
    for (int i = 0; i < 4; ++i) {
      JsonObject it = items.add<JsonObject>();
      it["c"] = stockPages[p].items[i].code;
      it["n"] = stockPages[p].items[i].name;
    }
  }
  out.clear();
  serializeJson(doc, out);
}

void processBlePacket(const std::string& line) {
  JsonDocument doc;
  if (deserializeJson(doc, line) != DeserializationError::Ok) return;
  const char* type = doc["t"] | "";
  lastBleSyncMs = millis();

  if (strcmp(type, "keepalive") == 0) {
    const unsigned long now = millis();
    lastActivityMs.store(now, std::memory_order_relaxed);
    bleConnectMs.store(now, std::memory_order_relaxed);
    if (timerBleOnlyMode) {
      timerBleOnlyMode = false;
      initInteractivePeripherals();
    }
    return;
  }

  if (timerBleOnlyMode && (strcmp(type, "get_stocks") == 0 || strcmp(type, "get_config") == 0 ||
                           strcmp(type, "page") == 0 || strcmp(type, "prefs") == 0 || type[0] == '\0')) {
    timerBleOnlyMode = false;
    initInteractivePeripherals();
    lastActivityMs = millis();
  }

  if (strcmp(type, "get_stocks") == 0) {
    if (txChar && bleConnected) {
      std::string out;
      buildActiveStocksJson(out);
      out.push_back('\n');
      size_t off = 0;
      while (off < out.size()) {
        size_t n = std::min<size_t>(160, out.size() - off);
        // Never split in the middle of a multi-byte UTF-8 Chinese character
        while (n > 1 && (off + n) < out.size() &&
               (static_cast<uint8_t>(out[off + n]) & 0xC0u) == 0x80u) {
          --n;
        }
        txChar->setValue(reinterpret_cast<const uint8_t*>(out.data() + off), n);
        txChar->notify();
        off += n;
        delay(15);
      }
    }
    return;
  }

  if (strcmp(type, "get_config") == 0) {
    if (txChar && bleConnected) {
      JsonDocument cfgDoc;
      cfgDoc["t"] = "config";
      cfgDoc["lang"] = sticky_i18n::isEn() ? "en-US" : "zh-TW";
      cfgDoc["sleep_mode"] = (rtcState.sleepMode == 1) ? "image" : "calendar";
      cfgDoc["clock_scene"] = rtcState.clockSceneMode;
      cfgDoc["carousel_mode"] = rtcState.carouselMode;
      cfgDoc["day_include_clock"] = rtcState.dayIncludeClock;
      cfgDoc["default_page"] = rtcState.defaultPage;
      cfgDoc["use_12h"] = rtcState.use12h;
      cfgDoc["temp_unit_f"] = rtcState.tempUnitF;
      cfgDoc["thermal_comp_c"] = rtcState.thermalCompC;
      cfgDoc["face_down_sleep"] = rtcState.faceDownSleep;
      cfgDoc["clock_scrub_min"] = rtcState.clockScrubMin;
      cfgDoc["low_bat_pct"] = rtcState.lowBatCutoffPct;
      cfgDoc["power_profile"] = sticky_prefs::powerProfileCode(
          static_cast<sticky_prefs::PowerProfile>(rtcState.powerProfile));
      cfgDoc["rot_mode"] = rtcState.rotMode;
      cfgDoc["buzzer_enabled"] = rtcState.buzzerEnabled;
      cfgDoc["quiet_enabled"] = rtcState.quietEnabled;
      cfgDoc["quiet_start_hour"] = rtcState.quietStartHour;
      cfgDoc["quiet_end_hour"] = rtcState.quietEndHour;
      cfgDoc["imu_tap_wake"] = rtcState.imuTapWake;
      cfgDoc["lat"] = rtcState.latDeg;
      cfgDoc["lon"] = rtcState.lonDeg;
      cfgDoc["rotate_sec"] = rtcState.rotateSec;
      cfgDoc["fast_switch"] = rtcState.fastSwitch;
      cfgDoc["sd_present"] = sticky_board::isSdCardDetectLow();
      ensurePhotoClockState(false);
      cfgDoc["photo_count"] = static_cast<uint32_t>(cachedPhotoList.size());
      std::string out;
      serializeJson(cfgDoc, out);
      out.push_back('\n');
      size_t off = 0;
      while (off < out.size()) {
        size_t n = std::min<size_t>(160, out.size() - off);
        while (n > 1 && (off + n) < out.size() &&
               (static_cast<uint8_t>(out[off + n]) & 0xC0u) == 0x80u) {
          --n;
        }
        txChar->setValue(reinterpret_cast<const uint8_t*>(out.data() + off), n);
        txChar->notify();
        off += n;
        delay(15);
      }
    }
    return;
  }

  // Support combined envelope JSON (from portable Web Bluetooth / Web Serial / usb_stock_sync.py)
  if (type[0] == '\0') {
    if (doc["time"].is<JsonObjectConst>()) applyTimeObject(doc["time"].as<JsonObjectConst>());
    if (doc["prefs"].is<JsonObjectConst>()) {
      if (applyPrefsObject(doc["prefs"].as<JsonObjectConst>())) {
        syncOta0PrefsToSd();
        forceFullRefreshOnce = true;
        dirtyScreen = true;
      }
    }
    if (doc["env"].is<JsonObjectConst>()) applyEnvObject(doc["env"].as<JsonObjectConst>());
    if (doc["weather"].is<JsonObjectConst>()) applyEnvObject(doc["weather"].as<JsonObjectConst>());
    if (doc["pages"].is<JsonArrayConst>()) {
      bool anyStk = false;
      for (JsonObjectConst pg : doc["pages"].as<JsonArrayConst>()) {
        const int p = pg["p"] | 0;
        if (applyStockPageJson(pg)) {
          anyStk = true;
          std::string raw;
          serializeJson(pg, raw);
          char key[8];
          snprintf(key, sizeof(key), "sp%d", p);
          saveJsonString(key, raw);
          if (currentPage == p && runMode == RunMode::BleDashboard) {
            forceFullRefreshOnce = true;
            dirtyScreen = true;
          }
        }
      }
      if (anyStk) {
        std::string fullStk;
        buildActiveStocksJson(fullStk);
        sticky_sd_bridge::writeTextFile("/sticky/stocks_override.json", fullStk.c_str(), fullStk.size());
      }
    }
    if (doc["notice"].is<JsonObjectConst>()) {
      std::string nRaw;
      serializeJson(doc["notice"], nRaw);
      applyNoticeObject(doc["notice"].as<JsonObjectConst>(), nRaw);
    }
    if (doc["agenda"].is<JsonArrayConst>()) {
      applyAgendaArray(doc["agenda"].as<JsonArrayConst>());
    }
    if (doc["memos"].is<JsonArrayConst>()) {
      applyMemosArray(doc["memos"].as<JsonArrayConst>());
    }
    const uint32_t nowEp = rtcNowEpoch();
    if (nowEp > 0) rtcState.lastBleSyncEpoch = nowEp;
    if (runMode == RunMode::BleDashboard) dirtyScreen = true;
    return;
  }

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
  } else if (strcmp(type, "prefs") == 0) {
    applyPrefsObject(doc.as<JsonObjectConst>());
  } else if (strcmp(type, "env") == 0) {
    applyEnvObject(doc.as<JsonObjectConst>());
  } else if (strcmp(type, "agenda") == 0 && doc["items"].is<JsonArrayConst>()) {
    applyAgendaArray(doc["items"].as<JsonArrayConst>());
  } else if (strcmp(type, "memos") == 0 && doc["items"].is<JsonArrayConst>()) {
    applyMemosArray(doc["items"].as<JsonArrayConst>());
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

// ===== Away-From-Home Market-Hours Burst Wi-Fi Sync & Native Voice Memo =====

std::string resolveNoteUrl() {
  char nvsBuf[192] = "";
  if (sticky_prefs::getNoteUrl(nvsBuf, sizeof(nvsBuf)) && !sticky_time::isPlaceholderOrEmpty(nvsBuf)) {
    return std::string(nvsBuf);
  }
  if (!sticky_time::isPlaceholderOrEmpty(STICKY_NOTE_URL)) return std::string(STICKY_NOTE_URL);
  return "";
}

std::string resolveVoiceCommandUrl() {
  const std::string noteUrl = resolveNoteUrl();
  if (noteUrl.empty()) return "";
  const size_t pos = noteUrl.rfind("/reading-note");
  if (pos != std::string::npos) return noteUrl.substr(0, pos) + "/voice-command";
  return noteUrl + "/voice-command";
}

std::string resolveNoteToken() {
  char nvsBuf[128] = "";
  if (sticky_prefs::getNoteToken(nvsBuf, sizeof(nvsBuf)) && !sticky_time::isPlaceholderOrEmpty(nvsBuf)) {
    return std::string(nvsBuf);
  }
  if (!sticky_time::isPlaceholderOrEmpty(STICKY_NOTE_TOKEN)) return std::string(STICKY_NOTE_TOKEN);
  return "";
}

std::string resolveBleSyncUrl() {
  char nvsBuf[192] = "";
  if (sticky_prefs::getSyncUrl(nvsBuf, sizeof(nvsBuf)) && !sticky_time::isPlaceholderOrEmpty(nvsBuf)) {
    return std::string(nvsBuf);
  }
  if (!sticky_time::isPlaceholderOrEmpty(STICKY_BLE_SYNC_URL)) return std::string(STICKY_BLE_SYNC_URL);
  const std::string noteUrl = resolveNoteUrl();
  if (noteUrl.empty()) return "";
  const size_t pos = noteUrl.rfind("/reading-note");
  if (pos != std::string::npos) return noteUrl.substr(0, pos) + "/sticky-ble-sync";
  return noteUrl + "/sticky-ble-sync";
}

std::string resolveSleepBinUrl() {
  const std::string syncUrl = resolveBleSyncUrl();
  if (syncUrl.empty()) return "";
  const size_t pos = syncUrl.rfind("/sticky-ble-sync");
  if (pos != std::string::npos) return syncUrl.substr(0, pos) + "/sticky-sleep-screen.bin";
  return "";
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
  WiFi.setTxPower(WIFI_POWER_15dBm);  // Reduce RF peak surge on low battery

  // Fast-connect using cached RTC BSSID + channel when available (skips ~2s full-channel scan)
  static RTC_DATA_ATTR uint8_t sFastBssid[6] = {0};
  static RTC_DATA_ATTR int32_t sFastChannel = 0;
  static RTC_DATA_ATTR int8_t sFastCandIdx = -1;
  if (sFastChannel > 0 && sFastCandIdx >= 0 && static_cast<size_t>(sFastCandIdx) < cands.size()) {
    const auto& fc = cands[static_cast<size_t>(sFastCandIdx)];
    WiFi.disconnect(true, false);
    delay(20);
    WiFi.begin(fc.first.c_str(), fc.second.c_str(), sFastChannel, sFastBssid, true);
    const unsigned long t0 = millis();
    while (WiFi.status() != WL_CONNECTED && (millis() - t0) < 1800UL) {
      delay(40);
    }
    if (WiFi.status() == WL_CONNECTED) return true;
    sFastChannel = 0;
    sFastCandIdx = -1;
  }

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

class MultipartNoteStream final : public Stream {
 public:
  std::string prefix;
  std::string suffix;
  const sticky_voice_core::ChunkedWavBuffer* chunkWav = nullptr;
  fs::File* sdFile = nullptr;
  size_t wavSize = 0;
  size_t pos = 0;
  size_t sdFilePos = 0;

  size_t totalLength() const { return prefix.size() + wavSize + suffix.size(); }

  int available() override {
    const size_t total = totalLength();
    if (pos >= total) return 0;
    return static_cast<int>(std::min<size_t>(total - pos, 65536u));
  }

  int read() override {
    uint8_t b = 0;
    return (readBytes(&b, 1) == 1) ? static_cast<int>(b) : -1;
  }

  int peek() override { return -1; }
  size_t write(uint8_t) override { return 0; }

  size_t readBytes(char* dst, size_t length) override {
    return readBytes(reinterpret_cast<uint8_t*>(dst), length);
  }

  size_t readBytes(uint8_t* dst, size_t length) override {
    const size_t total = totalLength();
    if (!dst || pos >= total || length == 0) return 0;
    size_t rem = std::min(length, total - pos);
    size_t written = 0;
    while (rem > 0) {
      if (pos < prefix.size()) {
        const size_t take = std::min(rem, prefix.size() - pos);
        std::memcpy(dst + written, prefix.data() + pos, take);
        pos += take;
        written += take;
        rem -= take;
      } else if (pos < prefix.size() + wavSize) {
        const size_t wavOff = pos - prefix.size();
        const size_t take = std::min(rem, wavSize - wavOff);
        size_t got = 0;
        if (chunkWav) {
          got = chunkWav->readWavSlice(wavOff, dst + written, take);
        } else if (sdFile) {
          if (sdFilePos != wavOff) {
            if (!sdFile->seek(wavOff)) return written;
            sdFilePos = wavOff;
          }
          const int rd = sdFile->read(dst + written, take);
          if (rd > 0) {
            got = static_cast<size_t>(rd);
            sdFilePos += got;
          }
        }
        if (got == 0) return written;
        pos += got;
        written += got;
        rem -= got;
      } else {
        const size_t sufOff = pos - prefix.size() - wavSize;
        if (sufOff >= suffix.size()) break;
        const size_t take = std::min(rem, suffix.size() - sufOff);
        std::memcpy(dst + written, suffix.data() + sufOff, take);
        pos += take;
        written += take;
        rem -= take;
      }
    }
    return written;
  }
};

void buildNoteEnvelope(const std::string& jsonMeta, MultipartNoteStream& stream) {
  static constexpr const char* kBoundary = "----StickyOta0Memo9a4f2c";
  stream.pos = 0;
  stream.sdFilePos = 0;
  stream.prefix.clear();
  stream.prefix.reserve(256 + jsonMeta.size());
  stream.prefix += "--";
  stream.prefix += kBoundary;
  stream.prefix += "\r\nContent-Disposition: form-data; name=\"metadata\"\r\n"
                   "Content-Type: application/json; charset=utf-8\r\n\r\n";
  stream.prefix += jsonMeta;
  stream.prefix += "\r\n--";
  stream.prefix += kBoundary;
  stream.prefix += "\r\nContent-Disposition: form-data; name=\"audio\"; filename=\"note.wav\"\r\n"
                   "Content-Type: audio/wav\r\n\r\n";
  stream.suffix = "\r\n--";
  stream.suffix += kBoundary;
  stream.suffix += "--\r\n";
}

bool uploadNoteMultipart(MultipartNoteStream& stream, std::string& outTitle, std::string& outSummary,
                         std::string& outTranscript, const char* overrideUrl = nullptr,
                         std::string* outIntent = nullptr) {
  const std::string noteUrl =
      (overrideUrl && overrideUrl[0] != '\0') ? std::string(overrideUrl) : resolveNoteUrl();
  if (noteUrl.empty()) return false;
  WiFiClientSecure client;
  if (sticky_time::hasValidPemCert(STICKY_ROOT_CA)) client.setCACert(STICKY_ROOT_CA);
  else client.setInsecure();

  HTTPClient http;
  http.setReuse(false);
  http.setTimeout(25000);
  if (!http.begin(client, noteUrl.c_str())) return false;
  const std::string tok = resolveNoteToken();
  if (!tok.empty()) {
    http.addHeader("Authorization", String("Bearer ") + tok.c_str());
  }
  http.addHeader("Content-Type", "multipart/form-data; boundary=----StickyOta0Memo9a4f2c");
  const int code = http.sendRequest("POST", &stream, stream.totalLength());
  const String body = (code >= 200 && code < 300) ? http.getString() : String();
  http.end();
  if (code < 200 || code >= 300) return false;

  JsonDocument respDoc;
  if (deserializeJson(respDoc, body) == DeserializationError::Ok) {
    outTitle = std::string(respDoc["title"] | "語音備忘錄");
    outSummary = std::string(respDoc["reply"] | (respDoc["summary_short"] | (respDoc["summary"] | "")));
    outTranscript = std::string(respDoc["transcript"] | "");
    if (outSummary.empty()) outSummary = outTranscript;
    if (outIntent) *outIntent = std::string(respDoc["intent"] | "memo");
  }
  return true;
}

int flushQueuedVoiceNotes(int* outRemaining = nullptr, int maxBatch = 5) {
  sticky_sd_bridge::ScopedSdMount outerSd;
  std::vector<std::string> queued;
  const int totalBefore = outerSd.ok() ? sticky_sd_bridge::countQueuedWavs(&queued) : 0;
  if (outRemaining) *outRemaining = totalBefore;
  if (totalBefore <= 0 || resolveNoteUrl().empty()) return 0;

  int flushed = 0;
  for (size_t i = 0; i < queued.size() && flushed < maxBatch; ++i) {
    const std::string& wavName = queued[i];
    const std::string wavPath = std::string(sticky_sd_bridge::kNotesQueueDir) + "/" + wavName;
    const size_t dot = wavName.rfind('.');
    const std::string stem = (dot != std::string::npos) ? wavName.substr(0, dot) : wavName;
    const std::string jsonPath = std::string(sticky_sd_bridge::kNotesQueueDir) + "/" + stem + ".json";

    std::string metaJson;
    if (!sticky_sd_bridge::readTextFile(jsonPath.c_str(), metaJson, 4096) || metaJson.empty()) {
      JsonDocument fallback;
      fallback["id"] = stem;
      fallback["source"] = "ota0";
      fallback["note_type"] = "memo";
      serializeJson(fallback, metaJson);
    }

    std::string outTitle, outSummary, outTx;
    bool okUp = false;
    {
      sticky_sd_bridge::ScopedSdMount sd;
      if (sd.ok()) {
        fs::File f = SD.open(wavPath.c_str(), FILE_READ);
        if (f) {
          MultipartNoteStream stream;
          stream.sdFile = &f;
          stream.wavSize = f.size();
          buildNoteEnvelope(metaJson, stream);
          okUp = (stream.wavSize > sticky_voice_core::kWavHeaderSize) &&
                 uploadNoteMultipart(stream, outTitle, outSummary, outTx);
          f.close();
        }
      }
    }
    if (!okUp) break;

    ++flushed;
    sticky_sd_bridge::archiveQueuePair(wavName);

    JsonDocument mdoc;
    deserializeJson(mdoc, metaJson);
    const char* nt = mdoc["note_type"] | "memo";
    if (strcmp(nt, "memo") == 0) {
      sticky_sd_bridge::MemoItem item;
      snprintf(item.id, sizeof(item.id), "%s", stem.c_str());
      snprintf(item.ts, sizeof(item.ts), "%s", mdoc["created_at"] | rtcDateStr);
      snprintf(item.title, sizeof(item.title), "%s", outTitle.empty() ? "語音備忘錄" : outTitle.c_str());
      snprintf(item.body, sizeof(item.body), "%s", outSummary.empty() ? outTx.c_str() : outSummary.c_str());
      snprintf(item.source, sizeof(item.source), "%s", mdoc["source"] | "ota0");
      item.uploaded = true;
      sticky_sd_bridge::prependMemoToSd(item, item.ts, outTx.c_str());
    }
  }
  const int rem = sticky_sd_bridge::countQueuedWavs();
  cachedQueuedCount = rem;
  if (outRemaining) *outRemaining = rem;
  if (flushed > 0) reloadMemosFromSd();
  return flushed;
}

bool pullCustomSleepImageOverWifi() {
  const std::string binUrl = resolveSleepBinUrl();
  if (binUrl.empty()) return false;
  WiFiClientSecure client;
  if (sticky_time::hasValidPemCert(STICKY_ROOT_CA)) client.setCACert(STICKY_ROOT_CA);
  else client.setInsecure();

  HTTPClient http;
  http.setReuse(false);
  http.setTimeout(15000);
  if (!http.begin(client, binUrl.c_str())) return false;
  const std::string sleepTok = resolveNoteToken();
  if (!sleepTok.empty()) {
    http.addHeader("Authorization", String("Bearer ") + sleepTok.c_str());
  }
  const int code = http.GET();
  bool ok = false;
  const int expectedLen = http.getSize();
  if (code >= 200 && code < 300 &&
      (expectedLen == static_cast<int>(kFrame1BitSize) ||
       expectedLen == static_cast<int>(sticky_sleep_image::kGray4Bytes))) {
    const size_t targetLen = static_cast<size_t>(expectedLen);
    uint8_t* stage = static_cast<uint8_t*>(
        heap_caps_malloc(targetLen, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!stage) stage = static_cast<uint8_t*>(malloc(targetLen));
    if (stage) {
      WiFiClient* strm = http.getStreamPtr();
      size_t got = 0;
      const unsigned long dlStart = millis();
      while (got < targetLen && (millis() - dlStart) < 15000UL) {
        const size_t avail = strm ? strm->available() : 0;
        if (avail > 0) {
          const int rd = strm->read(stage + got, std::min(avail, targetLen - got));
          if (rd > 0) got += static_cast<size_t>(rd);
        } else if (!strm || !strm->connected()) {
          break;
        } else {
          delay(10);
        }
      }
      if (got == targetLen) {
        sticky_sd_bridge::writeBinaryExact(sticky_sleep_image::kSdSleepBinPath, stage, targetLen);
        if (sticky_sleep_image::saveToFlashEx(stage, targetLen, 0u)) {
          sticky_prefs::setSleepImageRev(rtcState.sleepImgRev);
          pendingSleepImgSync = false;
          ok = true;
        }
      }
      free(stage);
    }
  }
  http.end();
  return ok;
}

float applyThermalOffsetC(float rawC) {
  return shouldApplyThermalComp() ? (rawC + rtcState.thermalCompC) : rawC;
}

float displayTempVal(float tempC) {
  return rtcState.tempUnitF ? (tempC * 9.0f / 5.0f + 32.0f) : tempC;
}

void formatClockHm(uint8_t hh, uint8_t mm, char* out, size_t outSz) {
  if (rtcState.use12h) {
    uint8_t h12 = hh % 12u;
    if (h12 == 0u) h12 = 12u;
    snprintf(out, outSz, "%02u:%02u", static_cast<unsigned>(h12), static_cast<unsigned>(mm));
  } else {
    snprintf(out, outSz, "%02u:%02u", static_cast<unsigned>(hh), static_cast<unsigned>(mm));
  }
}

bool isTodayTaiwanHoliday(const struct tm& loc) {
  if (loc.tm_wday == 0 || loc.tm_wday == 6) return true;
  sticky_prefs::HolidayCache hol{};
  const uint32_t curYm = static_cast<uint32_t>((loc.tm_year + 1900) * 100 + (loc.tm_mon + 1));
  if (sticky_prefs::getHolidayCache(hol) && hol.ym == curYm && loc.tm_mday >= 1 && loc.tm_mday <= 31) {
    if ((hol.mask & (1UL << (loc.tm_mday - 1))) != 0UL) return true;
  }
  return false;
}

bool isBatteryCriticallyLow() {
  if (cachedUsbAttached || battery.isCharging()) return false;
  uint16_t pct = 100;
  const bool hasPct = battery.readPercentageChecked(pct);
  const uint16_t mv = battery.readMillivolts();
  const uint16_t cut = (rtcState.lowBatCutoffPct >= 5u && rtcState.lowBatCutoffPct <= 20u) ? rtcState.lowBatCutoffPct : 5u;
  return (hasPct && pct <= cut) || (mv > 2500u && mv < 3400u);
}

// Smart Automatic 90% Desk Battery Care (BQ25616 GPIO39 EN_BAT_CHGn, active LOW = charge, HIGH = pause)
// - Default ON: pauses charging at 90% (resumes at <=82%) so USB Power Path powers ESP32 without 4.2V float stress.
// - Auto Portable Detection: if device was carried out and discharged <60%, next plug-in auto-tops to 100% once.
// - Monthly Calibration: allows one clean 100% charge every 30 days to keep BQ27220 fuel gauge accurate.
// - Thermal Safety: pauses charging if ambient/board temp >= 40C (resumes < 36C).
void updateSmartBatteryCare() {
  uint16_t pct = 100;
  const bool hasPct = battery.readPercentageChecked(pct);
  sticky_battery_care::State st{
      rtcState.chgPausedByCare, rtcState.chgBoost100Once, rtcState.sawPortableDischarge,
      rtcState.lastFull100Epoch, rtcState.dockedAt100Epoch};
  sticky_battery_care::update(st, cachedUsbAttached, hasPct, pct, rtcState.cachedTempC, rtcNowEpoch());
  rtcState.chgPausedByCare = st.chgPausedByCare;
  rtcState.chgBoost100Once = st.chgBoost100Once;
  rtcState.sawPortableDischarge = st.sawPortableDischarge;
  rtcState.lastFull100Epoch = st.lastFull100Epoch;
  rtcState.dockedAt100Epoch = st.dockedAt100Epoch;
}

bool performBurstWifiSync(bool forceManual, bool showFeedback) {
  if (isBatteryCriticallyLow()) {
    snprintf(statusHeaderLine, sizeof(statusHeaderLine), "%s",
             sticky_i18n::isEn() ? "Low battery (<=5%) - sync paused" : "電量過低(<=5%) 已暫停同步保護電池");
    if (showFeedback) dirtyScreen = true;
    return false;
  }
  const auto& tr = sticky_i18n::trBundle();
  const std::string baseUrl = resolveBleSyncUrl();
  if (baseUrl.empty()) {
    snprintf(statusHeaderLine, sizeof(statusHeaderLine), "%s", tr.msg_wifi_no_url);
    return false;
  }

  if (showFeedback && displayInited) {
    const int bx = (canvas.width() - 352) / 2;
    const int by = (canvas.height() - 72) / 2;
    canvas.fillRect(bx, by, 352, 72, false);
    canvas.drawRect(bx, by, 352, 72, 2, true);
    canvas.drawCenteredText(kFont20, canvas.width() / 2, by + 22, tr.msg_wifi_syncing, true, true);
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
      const std::string syncTok = resolveNoteToken();
      if (!syncTok.empty()) {
        http.addHeader("Authorization", String("Bearer ") + syncTok.c_str());
      }
      const int code = http.GET();
      if (code >= 200 && code < 300) {
        JsonDocument doc;
        if (deserializeJson(doc, http.getString()) == DeserializationError::Ok && (doc["ok"] | false)) {
          if (doc["time"].is<JsonObjectConst>()) applyTimeObject(doc["time"].as<JsonObjectConst>());
          if (doc["prefs"].is<JsonObjectConst>()) applyPrefsObject(doc["prefs"].as<JsonObjectConst>());
          if (doc["env"].is<JsonObjectConst>()) applyEnvObject(doc["env"].as<JsonObjectConst>());
          if (doc["agenda"].is<JsonArrayConst>()) applyAgendaArray(doc["agenda"].as<JsonArrayConst>());
          if (doc["memos"].is<JsonArrayConst>()) applyMemosArray(doc["memos"].as<JsonArrayConst>());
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
    if (pendingSleepImgSync) {
      pullCustomSleepImageOverWifi();
    }
    if (sticky_sd_bridge::countQueuedWavs() > 0) {
      flushQueuedVoiceNotes();
    }
  }
  shutdownWifi();

  if (!ok) {
    if (rtcState.wifiFailStreak < 4) rtcState.wifiFailStreak++;
    snprintf(statusHeaderLine, sizeof(statusHeaderLine), "%s", sticky_i18n::trBundle().msg_wifi_failed);
  }
  if (showFeedback && displayInited) {
    canvas.invalidatePrevFrame();
    forceFullRefreshOnce = true;
    dirtyScreen = true;
  }

  if (!timerBleOnlyMode && runMode == RunMode::BleDashboard) {
    setupBle();
  }
  return ok;
}

void drawMemoOverlayCard(const char* title, const char* msg, const char* btnLabel = nullptr) {
  canvas.clear(true);
  const int cw = canvas.width();
  const int ch = canvas.height();
  const int bw = std::min(cw - 44, 580);
  const int bx = (cw - bw) / 2;
  const int by = (ch - 320) / 2 - 20;
  canvas.drawRect(bx, by, bw, 300, 2, true);
  canvas.fillRect(bx, by, bw, 56, true);
  canvas.drawText(kFont26, bx + 16, by + 14, title, false, true);
  canvas.drawWrappedText(kFont20, bx + 18, by + 84, bw - 36, msg, 6, 10, true);
  if (btnLabel && btnLabel[0] != '\0') {
    canvas.fillRect(bx + 20, by + 320, bw - 40, 72, true);
    canvas.drawCenteredText(kFont26, cw / 2, by + 340, btnLabel, false, true);
  }
  canvas.presentFast();
}

void drawClockPage(bool nightSaverMode);

void recordAndSaveVoiceMemo(bool startedFromPureClock = false) {
  const auto& tr = sticky_i18n::trBundle();
  stopBleIfActive();
  release_usb_jtag_pins();

  sticky_voice_core::ChunkedWavBuffer wavBuf;
  if (!wavBuf.reserveForRecording()) {
    drawMemoOverlayCard(tr.title_memo_rec, tr.msg_oom);
    delay(1200);
    if (runMode == RunMode::BleDashboard) setupBle();
    dirtyScreen = true;
    return;
  }

  // Paint in-place recording state (buttons transform to [■ REC · Save] + [× Cancel])
  // BEFORE starting PDM mic so SPI2 remains 100% idle during audio capture.
  const uint8_t prevClockView = rtcState.clockView;
  rtcState.clockView = 1;
  memoRecordingActive = true;
  beepShort(1800, 35);
  canvas.clear(true);
  drawClockPage();
  canvas.presentFast();

  pinMode(sticky_board::kPinPdmEn, OUTPUT);
  digitalWrite(sticky_board::kPinPdmEn, LOW);
  delay(80);
  digitalWrite(sticky_board::kPinPdmEn, HIGH);
  delay(20);

  freeink::Microphone gMic;
  if (!gMic.begin(sticky_voice_core::kSampleRate)) {
    memoRecordingActive = false;
    rtcState.clockView = prevClockView;
    wavBuf.clear();
    digitalWrite(sticky_board::kPinPdmEn, LOW);
    drawMemoOverlayCard(tr.title_memo_rec, tr.msg_mic_fail);
    delay(1200);
    if (runMode == RunMode::BleDashboard) setupBle();
    dirtyScreen = true;
    return;
  }

  int16_t rxBlock[512];
  sticky_voice_core::SilenceAutoStopTracker vadTracker(rtcState.vadAutoStop);
  bool prevOkDown = (digitalRead(sticky_board::kPinBtnOk) == LOW);
  const unsigned long recStartMs = millis();
  bool cancelled = false;

  while (wavBuf.pcmSamples() < sticky_voice_core::kMaxPcmSamples) {
    const int got = gMic.read(rxBlock, 512, 40);
    if (got > 0) {
      if (!wavBuf.appendSamples(rxBlock, static_cast<size_t>(got))) break;
      if (vadTracker.feed(rxBlock, static_cast<size_t>(got))) break;
    }

    input.update();
    const bool okDown = (digitalRead(sticky_board::kPinBtnOk) == LOW);
    const bool okPressedEdge = (okDown && !prevOkDown && (millis() - recStartMs) > 350UL);
    prevOkDown = okDown;

    float tnx = 0, tny = 0;
    bool stopTap = false;
    bool cancelTap = false;
    if (input.wasTouchTap(tnx, tny)) {
      int tx = 0, ty = 0;
      sticky_gfx::panelNormToLogical(tnx, tny, tx, ty, canvas.rotation());
      if (canvas.isLandscape()) {
        if (ty >= 390 && ty <= 478 && tx >= 20 && tx <= 780) {
          if (tx <= 480) stopTap = true;
          else cancelTap = true;
        }
      } else if (ty >= 712 && ty <= 798) {
        if (tx >= 16 && tx <= 296) stopTap = true;
        else if (tx >= 297 && tx <= 464) cancelTap = true;
      }
    }
    const bool cancelBtn = (rtcState.rotIdx == 1 || rtcState.rotIdx == 2)
                               ? input.wasPressed(InputManager::BTN_DOWN)
                               : input.wasPressed(InputManager::BTN_UP);
    if (cancelTap || cancelBtn) {
      cancelled = true;
      break;
    }
    if (okPressedEdge || stopTap) {
      break;
    }
  }

  gMic.end();
  pinMode(sticky_board::kPinPdmEn, OUTPUT);
  digitalWrite(sticky_board::kPinPdmEn, LOW);
  memoRecordingActive = false;

  if (cancelled) {
    wavBuf.clear();
    beepShort(900, 60);
    if (startedFromPureClock) {
      rtcState.clockView = 0;
    }
    snprintf(statusHeaderLine, sizeof(statusHeaderLine), "%s", tr.msg_memo_cancelled);
    if (runMode == RunMode::BleDashboard) setupBle();
    dirtyScreen = true;
    return;
  }

  beepShort(1400, 35);

  if (wavBuf.pcmSamples() < 2400) {
    wavBuf.clear();
    if (startedFromPureClock) rtcState.clockView = 0;
    drawMemoOverlayCard(tr.title_memo_rec, tr.msg_rec_too_short);
    delay(900);
    if (runMode == RunMode::BleDashboard) setupBle();
    dirtyScreen = true;
    return;
  }

  // Lightweight VAD silence trim (keeps 250ms padding before/after speech)
  wavBuf.trimSilence();
  wavBuf.shrinkToFit();

  struct tm loc{};
  const uint32_t nowEp = rtcNowEpoch(&loc);
  char noteId[40];
  char createdTs[24];
  char monthYm[16] = "2026-01";
  if (nowEp > 0) {
    snprintf(noteId, sizeof(noteId), "memo_%04d%02d%02d_%02d%02d%02d", loc.tm_year + 1900,
             loc.tm_mon + 1, loc.tm_mday, loc.tm_hour, loc.tm_min, loc.tm_sec);
    snprintf(createdTs, sizeof(createdTs), "%04d-%02d-%02d %02d:%02d", loc.tm_year + 1900,
             loc.tm_mon + 1, loc.tm_mday, loc.tm_hour, loc.tm_min);
    snprintf(monthYm, sizeof(monthYm), "%04d-%02d", loc.tm_year + 1900, loc.tm_mon + 1);
  } else {
    snprintf(noteId, sizeof(noteId), "memo_%lu", static_cast<unsigned long>(millis()));
    snprintf(createdTs, sizeof(createdTs), "--:--");
  }

  JsonDocument mdoc;
  mdoc["id"] = noteId;
  mdoc["created_at"] = createdTs;
  mdoc["source"] = "ota0";
  mdoc["note_type"] = "memo";
  mdoc["locale"] = sticky_i18n::localeCode(sticky_i18n::activeLocale());
  mdoc["duration_sec"] = static_cast<float>(wavBuf.pcmSamples()) / sticky_voice_core::kSampleRate;
  if (!isnan(rtcState.cachedTempC)) mdoc["in_temp"] = rtcState.cachedTempC;
  if (!isnan(rtcState.cachedHumPct)) mdoc["in_hum"] = rtcState.cachedHumPct;
  std::string metaJson;
  serializeJson(mdoc, metaJson);

  const std::string wavName = std::string(noteId) + ".wav";
  const std::string wavPath = std::string(sticky_sd_bridge::kNotesQueueDir) + "/" + wavName;
  const std::string jsonPath = std::string(sticky_sd_bridge::kNotesQueueDir) + "/" + noteId + ".json";
  {
    sticky_sd_bridge::ScopedSdMount sdSave;
    if (sdSave.ok()) {
      sticky_sd_bridge::writeChunkedWavToSd(wavPath.c_str(), wavBuf);
      sticky_sd_bridge::writeTextFile(jsonPath.c_str(), metaJson.c_str(), metaJson.size());
    }
  }

  bool uploaded = false;
  std::string aiTitle, aiSummary, aiTx, aiIntent = "memo";
  const std::string voiceUrl = resolveVoiceCommandUrl();
  if (!voiceUrl.empty()) {
    drawMemoOverlayCard(tr.title_memo_rec, tr.msg_memo_uploading);
    if (connectWifiForBurstSync()) {
      MultipartNoteStream stream;
      stream.chunkWav = &wavBuf;
      stream.wavSize = wavBuf.totalWavBytes();
      buildNoteEnvelope(metaJson, stream);
      uploaded = uploadNoteMultipart(stream, aiTitle, aiSummary, aiTx, voiceUrl.c_str(), &aiIntent);
      if (!uploaded && !resolveNoteUrl().empty()) {
        // Backward-compatible fallback if backend doesn't have /voice-command
        uploaded = uploadNoteMultipart(stream, aiTitle, aiSummary, aiTx);
        aiIntent = "memo";
      }
      if (uploaded) {
        sticky_sd_bridge::archiveQueuePair(wavName);
        if (sticky_sd_bridge::countQueuedWavs() > 0) {
          flushQueuedVoiceNotes();
        }
      }
    }
    shutdownWifi();
  }
  wavBuf.clear();

  if (uploaded && (aiIntent == "home_control" || aiIntent == "qa")) {
    const char* cardHdr = (aiIntent == "home_control") ? tr.msg_voice_home_ok : tr.msg_voice_exec_done;
    const std::string showTitle = aiTitle.empty() ? std::string(cardHdr) : aiTitle;
    const std::string showBody = aiSummary.empty() ? aiTx : aiSummary;
    snprintf(noticeTitle, sizeof(noticeTitle), "%s", showTitle.c_str());
    snprintf(noticeTime, sizeof(noticeTime), "%s", createdTs);
    snprintf(noticeBody, sizeof(noticeBody), "%s", showBody.c_str());
    drawMemoOverlayCard(showTitle.c_str(), showBody.c_str());
    delay(aiIntent == "qa" ? 2400 : 1000);
    rtcState.clockView = prevClockView;
  } else {
    sticky_sd_bridge::MemoItem item;
    snprintf(item.id, sizeof(item.id), "%s", noteId);
    snprintf(item.ts, sizeof(item.ts), "%s", createdTs);
    snprintf(item.source, sizeof(item.source), "%s", "ota0");
    item.uploaded = uploaded;
    if (uploaded) {
      snprintf(item.title, sizeof(item.title), "%s", aiTitle.empty() ? "語音備忘錄" : aiTitle.c_str());
      snprintf(item.body, sizeof(item.body), "%s", aiSummary.empty() ? aiTx.c_str() : aiSummary.c_str());
      sticky_sd_bridge::prependMemoToSd(item, monthYm, aiTx.c_str());
      drawMemoOverlayCard(tr.title_memo_rec, tr.msg_memo_saved);
    } else {
      snprintf(item.title, sizeof(item.title), "%s", "語音備忘錄 (待AI轉錄)");
      snprintf(item.body, sizeof(item.body), "%s — %s", createdTs, tr.msg_memo_queued);
      sticky_sd_bridge::prependMemoToSd(item, monthYm, nullptr);
      drawMemoOverlayCard(tr.title_memo_rec, tr.msg_memo_queued);
    }
    reloadMemosFromSd();
    rtcState.clockView = prevClockView;
    cachedMemoIdx = 0;
    delay(850);
  }
  if (runMode == RunMode::BleDashboard) setupBle();
  dirtyScreen = true;
}

// ===== Dashboard Rendering =====

// ===== On-Device Local Settings Panel (Zero-Recompile Direct Toggles) =====
constexpr int kLocalSettingsTotal = 18;
constexpr int kLocalSettingsPage0Count = 9;

int localSettingsCountOnPage(int page) {
  return (page == 0) ? kLocalSettingsPage0Count : (kLocalSettingsTotal - kLocalSettingsPage0Count);
}

int localSettingsGlobalIdx(int page, int row) {
  return (page == 0) ? row : (kLocalSettingsPage0Count + row);
}

void formatLocalSettingRow(int idx, bool en, char* lbl, size_t lblSz, char* val, size_t valSz) {
  switch (idx) {
    // Page 1 (0..8): Appearance, Clock & Carousel
    case 0:
      snprintf(lbl, lblSz, "%s", en ? "Clock Theme" : "時鐘主題");
      if (rtcState.clockSceneMode == 2) snprintf(val, valSz, "%s", en ? "Photo Watch" : "相框腕錶");
      else if (rtcState.clockSceneMode == 1) snprintf(val, valSz, "%s", en ? "SD Scene" : "SD 自訂插畫");
      else snprintf(val, valSz, "%s", en ? "Nordic Cabin" : "北歐木屋");
      break;
    case 1:
      snprintf(lbl, lblSz, "%s", en ? "Clock View" : "時鐘預設");
      snprintf(val, valSz, "%s", rtcState.clockView == 1 ? (en ? "Memos" : "備忘錄") : (en ? "Pure Clock" : "純時鐘"));
      break;
    case 2:
      snprintf(lbl, lblSz, "%s", en ? "Sleep Screen" : "休眠畫面");
      snprintf(val, valSz, "%s", rtcState.sleepMode == 1 ? (en ? "Custom Img" : "自訂圖片") : (en ? "Calendar" : "萬年日曆"));
      break;
    case 3:
      snprintf(lbl, lblSz, "%s", en ? "Rotation" : "螢幕翻轉");
      switch (rtcState.rotMode) {
        case 0: snprintf(val, valSz, "%s", en ? "Auto 4-Way" : "自動四向"); break;
        case 1: snprintf(val, valSz, "%s", en ? "Auto 0/180" : "自動直立"); break;
        case 2: snprintf(val, valSz, "%s", en ? "Lock 0°" : "鎖定 0°"); break;
        case 3: snprintf(val, valSz, "%s", en ? "Lock 90°" : "鎖定 90°"); break;
        case 4: snprintf(val, valSz, "%s", en ? "Lock 180°" : "鎖定 180°"); break;
        default: snprintf(val, valSz, "%s", en ? "Lock 270°" : "鎖定 270°"); break;
      }
      break;
    case 4:
      snprintf(lbl, lblSz, "%s", en ? "Carousel" : "輪播規則");
      if (rtcState.carouselMode == 1) snprintf(val, valSz, "%s", en ? "24h Plugged" : "全天候");
      else if (rtcState.carouselMode == 2) snprintf(val, valSz, "%s", en ? "OFF (Fixed)" : "關閉固定");
      else snprintf(val, valSz, "%s", en ? "Market Only" : "開盤輪播");
      break;
    case 5:
      snprintf(lbl, lblSz, "%s", en ? "Rotate Sec" : "輪播間隔");
      snprintf(val, valSz, "%us", static_cast<unsigned>(rtcState.rotateSec));
      break;
    case 6:
      snprintf(lbl, lblSz, "%s", en ? "Time Format" : "時鐘時制");
      snprintf(val, valSz, "%s", rtcState.use12h ? (en ? "12H" : "12小時") : (en ? "24H" : "24小時"));
      break;
    case 7:
      snprintf(lbl, lblSz, "%s", en ? "Transitions" : "系統轉場");
      snprintf(val, valSz, "%s", !rtcState.fastSwitch ? (en ? "ON" : "開") : (en ? "OFF" : "關"));
      break;
    case 8:
      snprintf(lbl, lblSz, "%s", en ? "UI Language" : "介面語系");
      snprintf(val, valSz, "%s", en ? "English" : "繁體中文");
      break;
    // Page 2 (9..17): Power, Audio, Gestures & Hotspot
    case 9:
      snprintf(lbl, lblSz, "%s", en ? "Power Mode" : "省電模式");
      if (rtcState.powerProfile == 0) snprintf(val, valSz, "%s", en ? "Eco" : "省電");
      else if (rtcState.powerProfile == 2) snprintf(val, valSz, "%s", en ? "Active" : "高響應");
      else snprintf(val, valSz, "%s", en ? "Balanced" : "標準");
      break;
    case 10:
      snprintf(lbl, lblSz, "%s", en ? "Night Clock" : "夜間停鐘");
      snprintf(val, valSz, "%s", rtcState.clockQuietPause ? (en ? "Pause" : "休眠停鐘") : (en ? "24h Tick" : "全時跳分"));
      break;
    case 11:
      snprintf(lbl, lblSz, "%s", en ? "Quiet Hours" : "停鐘時段");
      snprintf(val, valSz, "%02u:00-%02u:00", static_cast<unsigned>(rtcState.quietStartHour),
               static_cast<unsigned>(rtcState.quietEndHour));
      break;
    case 12:
      snprintf(lbl, lblSz, "%s", en ? "Night Mute" : "夜間靜音");
      snprintf(val, valSz, "%s", rtcState.quietEnabled ? (en ? "ON" : "開") : (en ? "OFF" : "關"));
      break;
    case 13:
      snprintf(lbl, lblSz, "%s", en ? "Key Sound" : "按鍵音效");
      snprintf(val, valSz, "%s", rtcState.buzzerEnabled ? (en ? "ON" : "開") : (en ? "Mute" : "靜音"));
      break;
    case 14:
      snprintf(lbl, lblSz, "%s", en ? "Tap Flip" : "雙擊翻頁");
      snprintf(val, valSz, "%s", rtcState.imuTapWake ? (en ? "ON" : "開") : (en ? "OFF" : "關"));
      break;
    case 15:
      snprintf(lbl, lblSz, "%s", en ? "Face-Down" : "翻面休眠");
      snprintf(val, valSz, "%s", rtcState.faceDownSleep ? (en ? "ON" : "開") : (en ? "OFF" : "關"));
      break;
    case 16:
      snprintf(lbl, lblSz, "%s", en ? "VAD Stop" : "靜音停錄");
      snprintf(val, valSz, "%s", rtcState.vadAutoStop ? (en ? "ON" : "開") : (en ? "OFF" : "關"));
      break;
    default:
      snprintf(lbl, lblSz, "%s", en ? "Hide AP" : "隱藏熱點");
      snprintf(val, valSz, "%s", sticky_prefs::getApHidden() ? (en ? "Hidden" : "隱藏") : (en ? "Visible" : "公開"));
      break;
  }
}

void cycleLocalSetting(int idx, int dir = 1) {
  const int step = (dir < 0) ? -1 : 1;
  switch (idx) {
    case 0:
      rtcState.clockSceneMode = static_cast<uint8_t>((rtcState.clockSceneMode + 3 + step) % 3);
      sticky_prefs::setClockSceneMode(rtcState.clockSceneMode);
      forceFullRefreshOnce = true;
      break;
    case 1:
      rtcState.clockView = (rtcState.clockView == 0) ? 1 : 0;
      sticky_prefs::setClockViewMode(rtcState.clockView == 1 ? sticky_prefs::ClockViewMode::MemoView
                                                             : sticky_prefs::ClockViewMode::PureClock);
      break;
    case 2:
      rtcState.sleepMode = (rtcState.sleepMode == 0) ? 1 : 0;
      sticky_prefs::setSleepMode(rtcState.sleepMode == 1 ? sticky_prefs::SleepMode::CustomImage
                                                         : sticky_prefs::SleepMode::Calendar);
      break;
    case 3:
      rtcState.rotMode = static_cast<uint8_t>((rtcState.rotMode + 6 + step) % 6);
      sticky_prefs::setRotationMode(static_cast<sticky_prefs::RotationMode>(rtcState.rotMode));
      if (rtcState.rotMode >= 2 && rtcState.rotMode <= 5) {
        applyRotationIndex(static_cast<uint8_t>(rtcState.rotMode - 2));
      } else {
        if (rtcState.rotMode == 1 && (rtcState.rotIdx & 1u) != 0) applyRotationIndex(0u);
        autoFlipCandidate = 0xFF;
        autoFlipHits = 0;
#if SOC_I2C_NUM > 1
        imuOrientationReady = sticky_imu::beginOrientationMode(Wire1);
#else
        imuOrientationReady = sticky_imu::beginOrientationMode(Wire);
#endif
      }
      break;
    case 4:
      rtcState.carouselMode = static_cast<uint8_t>((rtcState.carouselMode + 3 + step) % 3);
      sticky_prefs::setCarouselMode(rtcState.carouselMode);
      break;
    case 5: {
      static constexpr uint16_t kSteps[4] = {10, 20, 30, 60};
      int nextIdx = 0;
      for (int i = 0; i < 4; ++i) {
        if (rtcState.rotateSec == kSteps[i]) { nextIdx = (i + 4 + step) % 4; break; }
      }
      rtcState.rotateSec = kSteps[nextIdx];
      sticky_prefs::setRotateSec(rtcState.rotateSec);
      break;
    }
    case 6:
      rtcState.use12h = !rtcState.use12h;
      sticky_prefs::setUse12h(rtcState.use12h);
      forceFullRefreshOnce = true;
      break;
    case 7:
      rtcState.fastSwitch = !rtcState.fastSwitch;
      sticky_prefs::setFastSwitch(rtcState.fastSwitch);
      break;
    case 8: {
      const auto nextLoc = sticky_i18n::isEn() ? sticky_i18n::Locale::ZhTw : sticky_i18n::Locale::EnUs;
      sticky_i18n::setActiveLocale(nextLoc, true);
      loadPersistedData();
      updateRtcStrings();
      break;
    }
    case 9:
      rtcState.powerProfile = static_cast<uint8_t>((rtcState.powerProfile + 3 + step) % 3);
      sticky_prefs::setPowerProfile(static_cast<sticky_prefs::PowerProfile>(rtcState.powerProfile));
      break;
    case 10:
      rtcState.clockQuietPause = !rtcState.clockQuietPause;
      sticky_prefs::setClockQuietPause(rtcState.clockQuietPause);
      break;
    case 11: {
      static constexpr uint8_t kStarts[4] = {22, 23, 0, 21};
      static constexpr uint8_t kEnds[4] = {7, 6, 7, 7};
      int nextIdx = 0;
      for (int i = 0; i < 4; ++i) {
        if (rtcState.quietStartHour == kStarts[i] && rtcState.quietEndHour == kEnds[i]) {
          nextIdx = (i + 4 + step) % 4; break;
        }
      }
      rtcState.quietStartHour = kStarts[nextIdx];
      rtcState.quietEndHour = kEnds[nextIdx];
      sticky_prefs::setQuietHours(rtcState.quietStartHour, rtcState.quietEndHour);
      break;
    }
    case 12:
      rtcState.quietEnabled = !rtcState.quietEnabled;
      sticky_prefs::setQuietEnabled(rtcState.quietEnabled);
      break;
    case 13:
      rtcState.buzzerEnabled = !rtcState.buzzerEnabled;
      sticky_prefs::setBuzzerEnabled(rtcState.buzzerEnabled);
      break;
    case 14:
      rtcState.imuTapWake = !rtcState.imuTapWake;
      sticky_prefs::setImuTapWake(rtcState.imuTapWake);
      break;
    case 15:
      rtcState.faceDownSleep = !rtcState.faceDownSleep;
      sticky_prefs::setFaceDownSleep(rtcState.faceDownSleep);
      break;
    case 16:
      rtcState.vadAutoStop = !rtcState.vadAutoStop;
      sticky_prefs::setVadAutoStop(rtcState.vadAutoStop);
      break;
    default:
      sticky_prefs::setApHidden(!sticky_prefs::getApHidden());
      break;
  }
  rtcState.prefsRev = sticky_prefs::bumpPrefsRev();
  localSettingsDirty = true;  // Flush once to SD when closing settings menu (saves 100-300ms per tap)
  beepShort(1850, 25);
  dirtyScreen = true;
}

void closeLocalSettings() {
  if (localSettingsOpen) localSettingsOpen = false;
  if (localSettingsDirty) {
    localSettingsDirty = false;
    syncOta0PrefsToSd();
  }
}

void drawLocalSettingsPage() {
  const auto& tr = sticky_i18n::trBundle();
  const bool en = sticky_i18n::isEn();
  const int cw = canvas.width();
  const bool land = canvas.isLandscape();
  char lsTitle[48];
  snprintf(lsTitle, sizeof(lsTitle), "%s (%d/2)", tr.title_local_settings, localSettingsPage + 1);
  canvas.drawTextColor(kFont26, 24, 16, lsTitle, sticky_ui_theme::G3, true);
  canvas.drawPageDots(cw - 28, 28, localSettingsPage, 2);
  canvas.drawHLineColor(24, 58, cw - 48, 1, sticky_ui_theme::G3);

  const int count = localSettingsCountOnPage(localSettingsPage);
  if (!land) {
    // Minimalist hairline-divided list (fits up to 9+ items cleanly above bottom bar)
    constexpr int rowStep = 64;
    for (int i = 0; i < count; ++i) {
      const int gIdx = localSettingsGlobalIdx(localSettingsPage, i);
      const int ry = 68 + i * rowStep;
      const bool sel = (localSettingsSel == i);
      char lbl[40] = "";
      char val[32] = "";
      formatLocalSettingRow(gIdx, en, lbl, sizeof(lbl), val, sizeof(val));
      if (sel) {
        char valHint[44];
        snprintf(valHint, sizeof(valHint), "< %s >", val);
        canvas.fillRoundRectColor(20, ry + 2, 440, rowStep - 5, 8, sticky_ui_theme::G3);
        canvas.drawTextColor(kFont20, 32, ry + 20, lbl, sticky_ui_theme::G0, true, 220);
        canvas.drawRightTextColor(kFont20, 448, ry + 20, valHint, sticky_ui_theme::G0, true);
      } else {
        canvas.drawTextColor(kFont20, 32, ry + 20, lbl, sticky_ui_theme::G3, false, 240);
        canvas.drawRightTextColor(kFont20, 448, ry + 20, val, sticky_ui_theme::G3, true);
        canvas.drawHLineColor(24, ry + rowStep - 1, 432, 1, sticky_ui_theme::G1);
      }
    }
    constexpr int py = 718;
    constexpr int ph = 64;
    canvas.drawHLineColor(24, 704, 432, 1, sticky_ui_theme::G2);
    const bool focusPage = (localSettingsSel == count);
    const bool focusDone = (localSettingsSel == count + 1);
    if (focusPage) {
      canvas.fillRoundRectColor(20, py, 212, ph, 10, sticky_ui_theme::G3);
    } else {
      canvas.drawRoundRectColor(20, py, 212, ph, 10, 1, sticky_ui_theme::G3);
    }
    canvas.fillRoundRectColor(248, py, 212, ph, 10, sticky_ui_theme::G3);
    if (focusDone) {
      canvas.drawRoundRectColor(244, py - 4, 220, ph + 8, 12, 2, sticky_ui_theme::G3);
    }
    canvas.drawCenteredTextColor(kFont20, 126, py + 21,
                                 localSettingsPage == 0 ? tr.btn_next_page : tr.btn_prev_page,
                                 focusPage ? sticky_ui_theme::G0 : sticky_ui_theme::G3, true);
    canvas.drawCenteredTextColor(kFont20, 354, py + 21, tr.btn_settings_done,
                                 sticky_ui_theme::G0, true);
  } else {
    // Landscape minimalist 2-column hairline grid (5 rows x 2 cols = up to 10 items/page)
    constexpr int rowStep = 62;
    for (int i = 0; i < count; ++i) {
      const int gIdx = localSettingsGlobalIdx(localSettingsPage, i);
      const int col = (i < 5) ? 0 : 1;
      const int row = (i < 5) ? i : (i - 5);
      const int rx = (col == 0) ? 20 : 412;
      const int rw = 368;
      const int ry = 66 + row * rowStep;
      const bool sel = (localSettingsSel == i);
      char lbl[40] = "";
      char val[32] = "";
      formatLocalSettingRow(gIdx, en, lbl, sizeof(lbl), val, sizeof(val));
      if (sel) {
        char valHint[44];
        snprintf(valHint, sizeof(valHint), "< %s >", val);
        canvas.fillRoundRectColor(rx, ry + 2, rw, rowStep - 5, 8, sticky_ui_theme::G3);
        canvas.drawTextColor(kFont20, rx + 12, ry + 19, lbl, sticky_ui_theme::G0, true, 176);
        canvas.drawRightTextColor(kFont20, rx + rw - 12, ry + 19, valHint, sticky_ui_theme::G0, true);
      } else {
        canvas.drawTextColor(kFont20, rx + 12, ry + 19, lbl, sticky_ui_theme::G3, false, 196);
        canvas.drawRightTextColor(kFont20, rx + rw - 12, ry + 19, val, sticky_ui_theme::G3, true);
        canvas.drawHLineColor(rx + 4, ry + rowStep - 1, rw - 8, 1, sticky_ui_theme::G1);
      }
    }
    constexpr int py = 404;
    constexpr int ph = 60;
    canvas.drawHLineColor(24, 392, 752, 1, sticky_ui_theme::G2);
    const bool focusPage = (localSettingsSel == count);
    const bool focusDone = (localSettingsSel == count + 1);
    if (focusPage) {
      canvas.fillRoundRectColor(20, py, 372, ph, 10, sticky_ui_theme::G3);
    } else {
      canvas.drawRoundRectColor(20, py, 372, ph, 10, 1, sticky_ui_theme::G3);
    }
    canvas.fillRoundRectColor(408, py, 372, ph, 10, sticky_ui_theme::G3);
    if (focusDone) {
      canvas.drawRoundRectColor(404, py - 4, 380, ph + 8, 12, 2, sticky_ui_theme::G3);
    }
    canvas.drawCenteredTextColor(kFont20, 206, py + 19,
                                 localSettingsPage == 0 ? tr.btn_next_page : tr.btn_prev_page,
                                 focusPage ? sticky_ui_theme::G0 : sticky_ui_theme::G3, true);
    canvas.drawCenteredTextColor(kFont20, 594, py + 19, tr.btn_settings_done,
                                 sticky_ui_theme::G0, true);
  }
}

bool handleLocalSettingsInput(bool okShort, bool upPressed, bool downPressed,
                              bool hasSwipeLeft, bool hasSwipeRight,
                              bool hasTap, int tapX, int tapY) {
  const int count = localSettingsCountOnPage(localSettingsPage);
  const bool land = canvas.isLandscape();
  if (hasSwipeLeft || hasSwipeRight) {
    localSettingsPage = (localSettingsPage + 1) % 2;
    localSettingsSel = 0;
    beepShort(1700, 20);
    dirtyScreen = true;
    return true;
  }
  const int totalFocus = count + 2;  // 0..count-1 rows, count=Next/Prev page, count+1=Done
  if (upPressed) {
    localSettingsSel = (localSettingsSel + totalFocus - 1) % totalFocus;
    dirtyScreen = true;
    return true;
  }
  if (downPressed) {
    localSettingsSel = (localSettingsSel + 1) % totalFocus;
    dirtyScreen = true;
    return true;
  }
  if (okShort) {
    if (localSettingsSel == count) {
      localSettingsPage = (localSettingsPage + 1) % 2;
      localSettingsSel = 0;
      beepShort(1700, 20);
      dirtyScreen = true;
    } else if (localSettingsSel >= count + 1) {
      closeLocalSettings();
      beepShort(1600, 25);
      dirtyScreen = true;
    } else {
      cycleLocalSetting(localSettingsGlobalIdx(localSettingsPage, localSettingsSel));
    }
    return true;
  }
  if (hasTap) {
    if (!land) {
      if (tapY >= 706) {
        if (tapX <= 240) {
          localSettingsPage = (localSettingsPage + 1) % 2;
          localSettingsSel = 0;
          beepShort(1700, 20);
          dirtyScreen = true;
        } else {
          closeLocalSettings();
          beepShort(1600, 25);
          dirtyScreen = true;
        }
        return true;
      }
      if (tapY >= 66 && tapY < 68 + count * 64 && tapX >= 16 && tapX <= 464) {
        const int row = (tapY - 68) / 64;
        if (row >= 0 && row < count) {
          localSettingsSel = row;
          const int dir = (tapX < 200) ? -1 : 1;
          cycleLocalSetting(localSettingsGlobalIdx(localSettingsPage, row), dir);
          return true;
        }
      }
    } else {
      if (tapY >= 394) {
        if (tapX <= 400) {
          localSettingsPage = (localSettingsPage + 1) % 2;
          localSettingsSel = 0;
          beepShort(1700, 20);
          dirtyScreen = true;
        } else {
          closeLocalSettings();
          beepShort(1600, 25);
          dirtyScreen = true;
        }
        return true;
      }
      if (tapY >= 64 && tapY < 66 + 5 * 62) {
        const int col = (tapX < 400) ? 0 : 1;
        const int row = (tapY - 66) / 62;
        const int idx = col * 5 + row;
        if (row >= 0 && row < 5 && idx >= 0 && idx < count) {
          localSettingsSel = idx;
          const int colMid = (col == 0) ? 204 : 596;
          const int dir = (tapX < colMid) ? -1 : 1;
          cycleLocalSetting(localSettingsGlobalIdx(localSettingsPage, idx), dir);
          return true;
        }
      }
    }
  }
  return false;
}

// Horology-inspired mechanical watch Day/Night, Lunar Phase & Integrated Weather State aperture.
// Supports Mode A (1-bit ordered dither, daytime zero-flash) and Mode B (4G Night Saver).
void drawSkyArchWindow(const sticky_astro::AstroSnapshot& astro, bool isEn,
                       int cx, int hy, int outerR, bool modeA, uint8_t wmoCode) {
  (void)isEn;
  (void)modeA;
  const int innerR = outerR - 4;
  const int innerR2 = innerR * innerR;

  auto inDome = [&](int px, int py) -> bool {
    if (py >= hy) return false;
    const int dx = px - cx;
    const int dy = py - hy;
    return (dx * dx + dy * dy) <= innerR2;
  };
  auto setDomePx = [&](int px, int py, uint8_t col) {
    if (inDome(px, py)) canvas.setPixelColor(px, py, col);
  };
  auto fillDomeCircle = [&](int ox, int oy, int rad, uint8_t col) {
    const int r2 = rad * rad;
    for (int dy = -rad; dy <= rad; ++dy) {
      const int py = oy + dy;
      if (py >= hy) continue;
      for (int dx = -rad; dx <= rad; ++dx) {
        if (dx * dx + dy * dy <= r2) setDomePx(ox + dx, py, col);
      }
    }
  };
  auto drawDomeLine = [&](int x0, int y0, int x1, int y1, int thick, uint8_t col) {
    const int steps = std::max(1, std::max(std::abs(x1 - x0), std::abs(y1 - y0)));
    for (int sIdx = 0; sIdx <= steps; ++sIdx) {
      const int px = x0 + ((x1 - x0) * sIdx) / steps;
      const int py = y0 + ((y1 - y0) * sIdx) / steps;
      if (thick <= 1) {
        setDomePx(px, py, col);
      } else {
        setDomePx(px, py, col);
        setDomePx(px + 1, py, col);
        setDomePx(px, py + 1, col);
      }
    }
  };

  // Determine real twilight window (+/-35 min around sunrise or sunset)
  constexpr int kTwilightMin = 35;
  const int dRise = astro.nowMin - astro.sunriseMin;
  const int dSet = astro.nowMin - astro.sunsetMin;
  const bool isDawn = (std::abs(dRise) <= kTwilightMin);
  const bool isDusk = (std::abs(dSet) <= kTwilightMin);
  const bool isTwilight = isDawn || isDusk;
  const bool darkSky = (!astro.isDay && !isTwilight);

  // Smooth 4x4 Bayer-dithered 4-Grayscale Dome Sky Backdrop (zero hard banding stripes!)
  static constexpr uint8_t kBayer4[4][4] = {
      {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
  auto ditheredGray = [&](int px, int py, float darkness01) -> uint8_t {
    // darkness01 in [0..1] maps smoothly across G0(0.0) -> G1(0.33) -> G2(0.67) -> G3(1.0)
    const float scaled = std::max(0.0f, std::min(1.0f, darkness01)) * 3.0f;
    const int lo = static_cast<int>(std::floor(scaled));
    const float frac = scaled - static_cast<float>(lo);
    const float thr = (static_cast<float>(kBayer4[py & 3][px & 3]) + 0.5f) / 16.0f;
    const int lvl = std::min(3, lo + ((frac > thr) ? 1 : 0));
    static constexpr uint8_t kLut[4] = {
        sticky_ui_theme::G0, sticky_ui_theme::G1, sticky_ui_theme::G2, sticky_ui_theme::G3};
    return kLut[lvl];
  };
  for (int dy = -innerR; dy < 0; ++dy) {
    const int span = static_cast<int>(std::sqrt(static_cast<float>(innerR2 - dy * dy)));
    const int py = hy + dy;
    const float hFrac = static_cast<float>(-dy) / static_cast<float>(innerR);  // 0=horizon, 1=zenith
    if (darkSky) {
      canvas.drawHLineColor(cx - span, py, span * 2 + 1, 1, sticky_ui_theme::G3);
    } else if (isTwilight) {
      // Smooth twilight gradient: bright horizon glow (0.04) feathering gently to deep dusk zenith (0.68)
      const float darkVal = 0.04f + std::pow(hFrac, 1.15f) * 0.64f;
      for (int px = cx - span; px <= cx + span; ++px) {
        const uint8_t c = ditheredGray(px, py, darkVal);
        if (c != sticky_ui_theme::G0) canvas.setPixelColor(px, py, c);
      }
    } else {
      // Crisp daytime white dome with whisper-soft upper sky tone
      if (hFrac > 0.72f) {
        const float darkVal = ((hFrac - 0.72f) / 0.28f) * 0.22f;
        for (int px = cx - span; px <= cx + span; ++px) {
          const uint8_t c = ditheredGray(px, py, darkVal);
          if (c != sticky_ui_theme::G0) canvas.setPixelColor(px, py, c);
        }
      }
    }
  }

  // Compute continuous physical Solar angle (0 deg = east horizon sunrise, 90 = noon, 180 = west horizon sunset)
  float sunDeg = 90.0f;
  if (astro.isDay) {
    sunDeg = std::max(0.0f, std::min(1.0f, astro.arcPos)) * 180.0f;
  } else if (isDawn) {
    // Smoothly straddle east horizon (-6..0 deg) so half-sun emerges gracefully
    sunDeg = (static_cast<float>(dRise) / static_cast<float>(kTwilightMin)) * 6.0f;
  } else if (isDusk) {
    // Smoothly straddle west horizon (180..186 deg) so half-sun sets gracefully
    sunDeg = 180.0f + (static_cast<float>(dSet) / static_cast<float>(kTwilightMin)) * 6.0f;
  } else {
    sunDeg = 180.0f + std::max(0.0f, std::min(1.0f, astro.arcPos)) * 180.0f;
  }

  // Compute real Lunar orbital angle relative to Sun using synodic moonPhase
  // (0.25 First Quarter trails Sun by 90 deg -> visible afternoon/dusk; 0.75 Last Quarter leads by 90 deg -> dawn/morning)
  float moonDeg = std::fmod(sunDeg - astro.moonPhase * 360.0f + 720.0f, 360.0f);
  const float orbitR = static_cast<float>(outerR) * 0.72f;

  auto drawMoonAt = [&](int mx, int my, int mr, bool onDarkBg) {
    const float ph = astro.moonPhase;
    const float cosTerm = std::cos(2.0f * 3.14159265f * ph);
    const bool waxing = (ph < 0.5f);
    const uint8_t litCol = onDarkBg ? sticky_ui_theme::G0 : sticky_ui_theme::G0;
    const uint8_t shadowCol = onDarkBg ? sticky_ui_theme::G2 : sticky_ui_theme::G1;
    const uint8_t rimCol = onDarkBg ? sticky_ui_theme::G0 : sticky_ui_theme::G2;
    for (int dy = -mr; dy <= mr; ++dy) {
      const float halfW = std::sqrt(std::max(0.0f, static_cast<float>(mr * mr - dy * dy)));
      const int xLim = static_cast<int>(std::floor(halfW));
      const float termX = halfW * cosTerm;
      for (int dx = -xLim; dx <= xLim; ++dx) {
        const bool lit = waxing ? (static_cast<float>(dx) >= termX) : (static_cast<float>(dx) <= -termX);
        setDomePx(mx + dx, my + dy, lit ? litCol : shadowCol);
      }
    }
    // Crisp clipped rim outline
    for (int a = 0; a < 72; ++a) {
      const float r = static_cast<float>(a) * 0.08726646f;
      const int rx = mx + static_cast<int>(std::lround(std::cos(r) * static_cast<float>(mr)));
      const int ry = my + static_cast<int>(std::lround(std::sin(r) * static_cast<float>(mr)));
      setDomePx(rx, ry, rimCol);
    }
  };

  // Subtle stars in night sky and upper twilight sky
  if (darkSky || isTwilight) {
    static constexpr int8_t kStars[][2] = {
        {-76, -34}, {-52, -72}, {-14, -84}, {26, -78}, {60, -56}, {82, -26}, {-84, -14}, {44, -36}};
    for (size_t si = 0; si < 8; ++si) {
      const int sx = cx + (kStars[si][0] * outerR) / 116;
      const int sy = hy + (kStars[si][1] * outerR) / 116;
      if (isTwilight && sy > hy - (innerR * 60) / 100) continue;  // Only high zenith stars during twilight
      const uint8_t stCol = darkSky ? sticky_ui_theme::G0 : sticky_ui_theme::G0;
      if (darkSky) {
        drawDomeLine(sx - 4, sy, sx + 4, sy, 1, stCol);
        drawDomeLine(sx, sy - 4, sx, sy + 4, 1, stCol);
      } else {
        setDomePx(sx, sy, stCol);
        setDomePx(sx + 1, sy, stCol);
        setDomePx(sx, sy + 1, stCol);
      }
    }
  }

  // Primary body tracking coordinates for cloud avoidance
  int bx = cx;
  int by = hy - static_cast<int>(orbitR);

  // Draw Sun whenever above or straddling the horizon (-10..190 deg -> true clipped half-sun at sunrise/sunset!)
  const bool showSun = (sunDeg >= -10.0f && sunDeg <= 190.0f);
  if (showSun) {
    const float sRad = sunDeg * 0.0174532925f;
    bx = cx - static_cast<int>(std::lround(std::cos(sRad) * orbitR));
    by = hy - static_cast<int>(std::lround(std::sin(sRad) * orbitR));
    const int sunR = (outerR >= 124) ? 18 : 15;
    // Soft luminous 4-gray solar corona + crisp watchmaker sun disc clipped cleanly at horizon hy
    fillDomeCircle(bx, by, sunR + 8, sticky_ui_theme::G0);
    fillDomeCircle(bx, by, sunR + 5, sticky_ui_theme::G1);
    fillDomeCircle(bx, by, sunR, sticky_ui_theme::G3);
    fillDomeCircle(bx, by, std::max(6, sunR - 3), sticky_ui_theme::G0);
    fillDomeCircle(bx, by, std::max(4, sunR - 7), isTwilight ? sticky_ui_theme::G1 : sticky_ui_theme::G2);
    for (int k = 0; k < 8; ++k) {
      const float a = static_cast<float>(k) * 0.78539816f;
      const int x0 = bx + static_cast<int>(std::lround(std::cos(a) * static_cast<float>(sunR + 4)));
      const int y0 = by + static_cast<int>(std::lround(std::sin(a) * static_cast<float>(sunR + 4)));
      const int x1 = bx + static_cast<int>(std::lround(std::cos(a) * static_cast<float>(sunR + 10)));
      const int y1 = by + static_cast<int>(std::lround(std::sin(a) * static_cast<float>(sunR + 10)));
      drawDomeLine(x0, y0, x1, y1, 2, sticky_ui_theme::G3);
    }
  }

  // Draw Moon:
  // - At night: always visible (along real moonDeg if above horizon, else along night arcPos)
  // - Daytime / Twilight: true physical Sun+Moon co-visibility when Moon is above horizon (10..170 deg) & separated from Sun
  const float angSep = std::fabs(moonDeg - sunDeg);
  const bool moonAboveHorizon = (moonDeg >= 10.0f && moonDeg <= 170.0f);
  const bool showCoMoon = showSun && moonAboveHorizon && (angSep >= 24.0f) && (astro.moonIllumPct >= 10);
  if (darkSky || showCoMoon) {
    const float effMoonDeg = moonAboveHorizon
                                 ? moonDeg
                                 : (18.0f + std::max(0.0f, std::min(1.0f, astro.arcPos)) * 144.0f);
    const float mRad = effMoonDeg * 0.0174532925f;
    const float mOrbitR = showCoMoon ? (orbitR * 0.94f) : orbitR;
    const int mx = cx - static_cast<int>(std::lround(std::cos(mRad) * mOrbitR));
    const int my = hy - static_cast<int>(std::lround(std::sin(mRad) * mOrbitR));
    if (darkSky) {
      bx = mx;
      by = my;
    }
    const int mr = darkSky ? ((outerR >= 124) ? 20 : 17) : ((outerR >= 124) ? 13 : 11);
    drawMoonAt(mx, my, mr, darkSky);
  }

  // Ultra-crisp continuous horology arch bezel (0.25-deg step = zero gaps) + subtle inner hairline
  for (int step = 0; step <= 720; ++step) {
    const float rad = (static_cast<float>(step) * 0.25f) * 0.0174532925f;
    const float cs = std::cos(rad), sn = std::sin(rad);
    for (int dr = 0; dr <= 1; ++dr) {
      const int px = cx - static_cast<int>(std::lround(cs * static_cast<float>(outerR - dr)));
      const int py = hy - static_cast<int>(std::lround(sn * static_cast<float>(outerR - dr)));
      canvas.setPixelColor(px, py, sticky_ui_theme::G3);
    }
    const int ix = cx - static_cast<int>(std::lround(cs * static_cast<float>(innerR + 1)));
    const int iy = hy - static_cast<int>(std::lround(sn * static_cast<float>(innerR + 1)));
    canvas.setPixelColor(ix, iy, sticky_ui_theme::G2);
  }
  for (int deg = 0; deg <= 180; deg += 45) {
    const float rad = static_cast<float>(deg) * 0.0174532925f;
    const int x0 = cx - static_cast<int>(std::lround(std::cos(rad) * static_cast<float>(innerR - 7)));
    const int y0 = hy - static_cast<int>(std::lround(std::sin(rad) * static_cast<float>(innerR - 7)));
    const int x1 = cx - static_cast<int>(std::lround(std::cos(rad) * static_cast<float>(innerR)));
    const int y1 = hy - static_cast<int>(std::lround(std::sin(rad) * static_cast<float>(innerR)));
    canvas.drawThickLineColor(x0, y0, x1, y1, 2, darkSky ? sticky_ui_theme::G0 : sticky_ui_theme::G3);
  }
  // Crisp 320px-class horizon baseline (2px) + subtle zenith index (drawn AFTER sun so half-sun clips razor-sharp!)
  const int horizW = std::max(320, (outerR + 28) * 2);
  canvas.drawHLineColor(cx - horizW / 2, hy, horizW, 2, sticky_ui_theme::G3);
  canvas.drawVLineColor(cx - 1, hy - outerR - 6, 6, 2, sticky_ui_theme::G3);
  const int vKind = (wmoCode != 255u) ? sticky_ui_theme::weatherVisualKind(wmoCode) : 0;

  // Lower-middle horizon weather layer: strictly separated from upper celestial center (never overlaps orb!)
  if (vKind >= 1) {
    // Shift cloud to lower-right (or lower-left if orb itself sits right-low) near horizon
    const int cCx = (bx > cx + outerR / 6 && by > hy - outerR / 2)
                        ? (cx - (outerR * 30) / 100)
                        : (cx + (outerR * 30) / 100);
    const int cCy = hy - (outerR >= 124 ? 25 : 22);
    const int rL = (outerR >= 124) ? 10 : 8;
    const int rM = (outerR >= 124) ? 14 : 12;
    const int rR = (outerR >= 124) ? 10 : 8;
    const int clW = (outerR >= 124) ? 46 : 38;
    const int lx = cCx - clW / 2 + rL;
    const int rx = cCx + clW / 2 - rR;
    // Bold 3px black cloud silhouette carved clean white inside
    canvas.fillCircleColor(lx, cCy + 2, rL + 3, sticky_ui_theme::G3);
    canvas.fillCircleColor(cCx - 2, cCy - 5, rM + 3, sticky_ui_theme::G3);
    canvas.fillCircleColor(rx, cCy + 3, rR + 3, sticky_ui_theme::G3);
    canvas.fillRectColor(lx, cCy - 2, rx - lx + 1, rL + 8, sticky_ui_theme::G3);

    canvas.fillCircleColor(lx, cCy + 2, rL, sticky_ui_theme::G0);
    canvas.fillCircleColor(cCx - 2, cCy - 5, rM, sticky_ui_theme::G0);
    canvas.fillCircleColor(rx, cCy + 3, rR, sticky_ui_theme::G0);
    canvas.fillRectColor(lx, cCy, rx - lx + 1, rL + 3, sticky_ui_theme::G0);

    if (vKind == 3) {
      const uint8_t dropClr = astro.isDay ? sticky_ui_theme::G3 : sticky_ui_theme::G0;
      const int ry0 = cCy + rL + 7;
      const int ry1 = std::min(hy - 2, ry0 + 9);
      for (int d = -1; d <= 1; ++d) {
        const int rx0 = cCx + d * 10;
        canvas.drawThickLineColor(rx0, ry0, rx0 - 4, ry1, 2, dropClr);
      }
    } else if (vKind == 4) {
      const uint8_t boltClr = astro.isDay ? sticky_ui_theme::G3 : sticky_ui_theme::G0;
      const int ly = cCy + rL + 6;
      const int lyBot = std::min(hy - 2, ly + 11);
      const int lyMid = (ly + lyBot) / 2;
      canvas.drawThickLineColor(cCx + 2, ly, cCx - 4, lyMid, 2, boltClr);
      canvas.drawThickLineColor(cCx - 4, lyMid, cCx + 3, lyMid, 2, boltClr);
      canvas.drawThickLineColor(cCx + 3, lyMid, cCx - 3, lyBot, 2, boltClr);
    }
  }

  // Zero Chinese captions! Keep only minimalist monospaced sunrise / sunset horizon times
  char upTxt[16], dnTxt[16];
  snprintf(upTxt, sizeof(upTxt), "↑%02d:%02d", astro.sunriseMin / 60, astro.sunriseMin % 60);
  snprintf(dnTxt, sizeof(dnTxt), "↓%02d:%02d", astro.sunsetMin / 60, astro.sunsetMin % 60);
  canvas.drawTextColor(kFont20, cx - outerR - 6, hy + 6, upTxt, sticky_ui_theme::G3, false);
  canvas.drawRightTextColor(kFont20, cx + outerR + 6, hy + 6, dnTxt, sticky_ui_theme::G3, false);
}

void drawMinimalBatteryHeader(int x, int y, uint16_t pct, bool hasPct, bool chg, bool usb) {
  // Pure horizontal battery shell: NO % text in 21..100% normal mode
  canvas.drawRectColor(x, y, 30, 14, 2, sticky_ui_theme::G3);
  canvas.fillRectColor(x + 30, y + 4, 3, 6, sticky_ui_theme::G3);
  const int effPct = hasPct ? static_cast<int>(pct) : 0;
  if (hasPct) {
    const int fillW = std::max(0, std::min(24, (effPct * 24) / 100));
    if (fillW > 0) canvas.fillRectColor(x + 3, y + 3, fillW, 8, sticky_ui_theme::G3);
  }
  if (usb || chg) {
    // Overlay crisp lightning bolt inside battery with 1px white halo for contrast over filled bar
    const int bx = x + 7;
    const int by = y - 1;
    for (int r = 0; r < 16; ++r) {
      const uint16_t row = sticky_ui_theme::kIconBolt16.rows[r];
      for (int c = 0; c < 16; ++c) {
        if (row & (0x8000u >> c)) {
          for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
              canvas.setPixelColor(bx + c + dx, by + r + dy, sticky_ui_theme::G0);
            }
          }
        }
      }
    }
    canvas.drawIcon16(sticky_ui_theme::kIconBolt16, bx, by, sticky_ui_theme::G3);
  } else if (hasPct && effPct <= 20) {
    char warn[12];
    snprintf(warn, sizeof(warn), "! %u%%", pct);
    canvas.drawTextColor(kFont20, x + 38, y - 5, warn, sticky_ui_theme::G3, true);
  }
}

void drawMinimalistDateRow(int centerX, int rowY, const struct tm& loc, bool hasTime,
                           const sticky_lunar::LunarDate& lunar, bool isEn) {
  static constexpr const char* kWkZh[7] = {"日", "一", "二", "三", "四", "五", "六"};
  static constexpr const char* kWkEn[7] = {"S", "M", "T", "W", "T", "F", "S"};
  char mmdd[12];
  char wk[8];
  char lun[20] = "";
  if (hasTime) {
    snprintf(mmdd, sizeof(mmdd), "%02d/%02d", loc.tm_mon + 1, loc.tm_mday);
    const int wd = std::max(0, std::min(6, loc.tm_wday));
    snprintf(wk, sizeof(wk), "%s", isEn ? kWkEn[wd] : kWkZh[wd]);
    if (lunar.valid) {
      snprintf(lun, sizeof(lun), lunar.isLeap ? "農 閏%u/%u" : "農 %u/%u",
               static_cast<unsigned>(lunar.month), static_cast<unsigned>(lunar.day));
    }
  } else {
    snprintf(mmdd, sizeof(mmdd), "%s", rtcDateStr);
    snprintf(wk, sizeof(wk), "--");
  }
  const bool isWeekend = hasTime && (loc.tm_wday == 0 || loc.tm_wday == 6);
  const int mmddW = canvas.measureText(kFont26, mmdd);
  constexpr int pillW = 36;
  constexpr int pillH = 36;  // kFont26 CJK ink height=24px -> 6px top/bottom pad (>=5px)
  const char* ampm = (rtcState.use12h && hasTime) ? ((loc.tm_hour >= 12) ? "PM" : "AM") : "";
  const int ampmW = ampm[0] ? canvas.measureText(kFont20, ampm) : 0;
  const int lunW = lun[0] ? canvas.measureText(kFont26, lun) : 0;
  constexpr int gap = 12;
  const int totalW = mmddW + gap + pillW + (lunW > 0 ? (gap + lunW) : 0) + (ampmW > 0 ? (gap + ampmW + 10) : 0);
  int x = centerX - totalW / 2;

  canvas.drawTextCenteredInBox(kFont26, x, rowY, mmddW, pillH, mmdd, sticky_ui_theme::G3, false);
  x += mmddW + gap;
  (void)isWeekend;
  canvas.fillRoundRectColor(x, rowY, pillW, pillH, 10, sticky_ui_theme::G3);
  canvas.drawTextCenteredInBox(kFont26, x, rowY, pillW, pillH, wk, sticky_ui_theme::G0, true);
  x += pillW;
  if (lunW > 0) {
    x += gap;
    canvas.drawTextCenteredInBox(kFont26, x, rowY, lunW, pillH, lun, sticky_ui_theme::G3, false);
    x += lunW;
  }
  if (ampmW > 0) {
    x += gap;
    canvas.drawRoundRectColor(x, rowY + 4, ampmW + 10, pillH - 8, 6, 1, sticky_ui_theme::G2);
    canvas.drawTextCenteredInBox(kFont20, x, rowY + 4, ampmW + 10, pillH - 8, ampm, sticky_ui_theme::G2, true);
  }
}

void drawNordicHouseWeather(int x, int peakY, int groundY, int totalW,
                            bool hasEnv, float inTempC, float inHumPct,
                            bool hasWeather, int outTMin, int outTMax, uint8_t outPop) {
  static bool sSdSceneChecked = false;
  static bool sSdSceneValid = false;
  static uint8_t sSdSceneLastMode = 255;
  static uint8_t* sSdSceneBuf = nullptr;
  constexpr size_t kSceneBytes = 8u + 432u * 152u;

  if (sSdSceneLastMode != rtcState.clockSceneMode) {
    sSdSceneChecked = false;
    sSdSceneLastMode = rtcState.clockSceneMode;
  }
  if (rtcState.clockSceneMode == 1 && !sSdSceneChecked) {
    sSdSceneChecked = true;
    sSdSceneValid = false;
    if (!sSdSceneBuf) {
      sSdSceneBuf = static_cast<uint8_t*>(
          heap_caps_malloc(kSceneBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    }
    if (sSdSceneBuf && sticky_sd_bridge::readBinaryExact("/sticky/clock_scene.bin", sSdSceneBuf, kSceneBytes)) {
      if (sSdSceneBuf[0] == 'S' && sSdSceneBuf[1] == 'T' && sSdSceneBuf[2] == 'K' && sSdSceneBuf[3] == 'S') {
        sSdSceneValid = true;
      }
    }
  }

  char inTStr[16] = "--°";
  char inHStr[12] = "--%";
  if (hasEnv) {
    snprintf(inTStr, sizeof(inTStr), "%.1f°", displayTempVal(inTempC));
    snprintf(inHStr, sizeof(inHStr), "%.0f%%", inHumPct);
  }
  char rngStr[20] = "--°–--°";
  if (hasWeather) {
    snprintf(rngStr, sizeof(rngStr), "%.0f°–%.0f°", displayTempVal(static_cast<float>(outTMin)), displayTempVal(static_cast<float>(outTMax)));
  }

  if (rtcState.clockSceneMode == 1 && sSdSceneValid && sSdSceneBuf) {
    const int copyW = std::min(totalW, 432);
    const int copyH = std::min(groundY - peakY, 152);
    const int dstX = x + (totalW - copyW) / 2;
    const int dstY = groundY - copyH;
    for (int py = 0; py < copyH; ++py) {
      for (int px = 0; px < copyW; ++px) {
        const uint8_t gv = sSdSceneBuf[8 + py * 432 + px] & 3u;
        canvas.setPixelColor(dstX + px, dstY + py, gv);
      }
    }
    canvas.drawHLineColor(x, groundY, totalW, 2, sticky_ui_theme::G3);
    canvas.fillRoundRectColor(x + 12, dstY + 12, 170, 88, 12, sticky_ui_theme::G0);
    canvas.drawRoundRectColor(x + 12, dstY + 12, 170, 88, 12, 2, sticky_ui_theme::G3);
    canvas.drawCenteredTextColor(kFont36, x + 97, dstY + 20, inTStr, sticky_ui_theme::G3, false);
    canvas.drawCenteredTextColor(kFont26, x + 97, dstY + 62, inHStr, sticky_ui_theme::G3, false);

    canvas.fillRoundRectColor(x + totalW - 168, dstY + 18, 156, 56, 12, sticky_ui_theme::G0);
    canvas.drawRoundRectColor(x + totalW - 168, dstY + 18, 156, 56, 12, 2, sticky_ui_theme::G3);
    canvas.drawCenteredTextColor(kFont30, x + totalW - 90, dstY + 31, rngStr, sticky_ui_theme::G3, false);
    return;
  }

  // Refined Nordic Cabin + Layered Evergreen Pine Grove (Zero SD I/O, zero text labels)
  const bool wide = (totalW >= 400);
  const int houseW = wide ? 186 : 154;
  const int houseX = x + 14;
  const int eavePad = 12;
  const int roofPeakX = houseX + houseW / 2;
  const int eaveY = peakY + (wide ? 48 : 42);

  // Soft G1 distant hill silhouette behind grove
  const int treeCx = x + totalW - 22;
  const int bgTreeCx = treeCx - 32;
  for (int dy = 0; dy < 18; ++dy) {
    const float t = static_cast<float>(dy) / 18.0f;
    const int hw = static_cast<int>(54.0f * std::sqrt(std::max(0.0f, 1.0f - t * t)));
    canvas.drawHLineColor(treeCx - 16 - hw, groundY - dy, hw * 2, 1, sticky_ui_theme::G1);
  }

  // Slender chimney on right slope + delicate G2->G1 rising smoke puffs
  const int chimX = roofPeakX + houseW / 4 - 2;
  const int chimTopY = peakY + 4;
  const int chimBotY = peakY + 34;
  canvas.fillRectColor(chimX, chimTopY, 13, chimBotY - chimTopY, sticky_ui_theme::G2);
  canvas.drawRectColor(chimX, chimTopY, 13, chimBotY - chimTopY, 1, sticky_ui_theme::G3);
  canvas.fillRectColor(chimX - 2, chimTopY - 3, 17, 4, sticky_ui_theme::G3);
  canvas.fillCircleColor(chimX + 11, chimTopY - 10, 3, sticky_ui_theme::G2);
  canvas.fillCircleColor(chimX + 18, chimTopY - 17, 4, sticky_ui_theme::G1);
  canvas.fillCircleColor(chimX + 26, chimTopY - 22, 3, sticky_ui_theme::G1);

  // Crisp Nordic gable (G1 soft light-gray fill + G2 architectural eave shadow + 2px G3 roofline)
  for (int py = peakY + 2; py <= eaveY; ++py) {
    const float t = static_cast<float>(py - peakY) / static_cast<float>(std::max(1, eaveY - peakY));
    const int halfSpan = static_cast<int>(t * static_cast<float>(houseW / 2));
    canvas.drawHLineColor(roofPeakX - halfSpan, py, halfSpan * 2 + 1, 1, sticky_ui_theme::G1);
  }
  for (int off = 0; off < 4; ++off) {
    canvas.drawThickLineColor(houseX - eavePad, eaveY + off, roofPeakX, peakY + off, 2, sticky_ui_theme::G2);
    canvas.drawThickLineColor(roofPeakX, peakY + off, houseX + houseW + eavePad, eaveY + off, 2, sticky_ui_theme::G2);
  }
  canvas.drawThickLineColor(houseX - eavePad, eaveY, roofPeakX, peakY, 2, sticky_ui_theme::G3);
  canvas.drawThickLineColor(roofPeakX, peakY, houseX + houseW + eavePad, eaveY, 2, sticky_ui_theme::G3);
  // Subtle gable attic round window
  canvas.fillCircleColor(roofPeakX, peakY + (eaveY - peakY) / 2 + 4, 5, sticky_ui_theme::G0);
  canvas.drawCircleColor(roofPeakX, peakY + (eaveY - peakY) / 2 + 4, 5, sticky_ui_theme::G2);

  // Clean G0 cabin walls + refined 2px outline + G2 plinth base
  canvas.fillRectColor(houseX, eaveY + 3, houseW, groundY - (eaveY + 3), sticky_ui_theme::G0);
  canvas.drawVLineColor(houseX, eaveY + 2, groundY - eaveY - 2, 2, sticky_ui_theme::G3);
  canvas.drawVLineColor(houseX + houseW - 2, eaveY + 2, groundY - eaveY - 2, 2, sticky_ui_theme::G3);
  canvas.fillRectColor(houseX - 5, groundY - 4, houseW + 10, 4, sticky_ui_theme::G2);

  // Cozy Nordic mullioned window on left side
  const int winX = houseX + 11;
  const int winY = groundY - 34;
  canvas.fillRectColor(winX, winY, 16, 22, sticky_ui_theme::G1);
  canvas.drawRectColor(winX, winY, 16, 22, 1, sticky_ui_theme::G3);
  canvas.drawHLineColor(winX, winY + 11, 16, 1, sticky_ui_theme::G3);
  canvas.drawVLineColor(winX + 8, winY, 22, 1, sticky_ui_theme::G3);
  canvas.fillRectColor(winX - 2, winY + 22, 20, 2, sticky_ui_theme::G3);

  // Indoor temperature (hero) & humidity cleanly centered inside cabin
  const int inTempY = eaveY + (wide ? 12 : 10);
  canvas.drawCenteredTextColor(kFont42, roofPeakX + 4, inTempY, inTStr, sticky_ui_theme::G3, false);

  const int humW = canvas.measureText(kFont26, inHStr);
  const int humGrpW = 18 + humW;
  const int humX = roofPeakX + 8 - humGrpW / 2;
  const int humY = groundY - 38;
  canvas.drawIcon16(sticky_ui_theme::kIconDroplet16, humX, humY + 8, sticky_ui_theme::G2);
  canvas.drawTextColor(kFont26, humX + 18, humY, inHStr, sticky_ui_theme::G2, false);

  // Tall, slender Scandinavian evergreen pines (far G2 pine + near G3 3-tier pine)
  auto drawFilledTriangle = [&](int tx, int topY, int baseY, int halfW, uint8_t col) {
    const int h = std::max(1, baseY - topY);
    for (int py = topY; py <= baseY; ++py) {
      const int span = ((py - topY) * halfW) / h;
      canvas.drawHLineColor(tx - span, py, span * 2 + 1, 1, col);
    }
  };
  // Far pine (soft G2 dark-gray)
  canvas.fillRectColor(bgTreeCx - 1, groundY - 14, 3, 14, sticky_ui_theme::G2);
  drawFilledTriangle(bgTreeCx, groundY - 38, groundY - 14, 12, sticky_ui_theme::G2);
  drawFilledTriangle(bgTreeCx, groundY - 56, groundY - 30, 9, sticky_ui_theme::G2);

  // Near pine (crisp G3 black, 3 graceful tiers)
  canvas.fillRectColor(treeCx - 2, groundY - 16, 4, 16, sticky_ui_theme::G3);
  drawFilledTriangle(treeCx, groundY - 40, groundY - 15, 16, sticky_ui_theme::G3);
  drawFilledTriangle(treeCx, groundY - 60, groundY - 32, 13, sticky_ui_theme::G3);
  drawFilledTriangle(treeCx, groundY - 78, groundY - 50, 9, sticky_ui_theme::G3);

  canvas.drawHLineColor(x, groundY, totalW, 2, sticky_ui_theme::G3);

  // Outdoor temperature range (clean, zero "室外預報" caption!) + conditional rain %
  const int outLeft = houseX + houseW + 10;
  const int outRight = bgTreeCx - 10;
  const int outW = std::max(84, outRight - outLeft);
  const int outCx = outLeft + outW / 2;
  const StickyFont& rngFont = (canvas.measureText(kFont36, rngStr) <= outW) ? kFont36 : kFont30;
  canvas.drawCenteredTextColor(rngFont, outCx, inTempY + 4, rngStr, sticky_ui_theme::G3, false);

  if (hasWeather && outPop >= 10u) {
    char popStr[16];
    snprintf(popStr, sizeof(popStr), "%u%%", static_cast<unsigned>(outPop));
    const int popW = canvas.measureText(kFont26, popStr);
    const int popGrpW = 18 + popW;
    const int popX = outCx - popGrpW / 2;
    canvas.drawIcon16(sticky_ui_theme::kIconUmbrella16, popX, humY + 8, sticky_ui_theme::G2);
    canvas.drawTextColor(kFont26, popX + 18, humY, popStr, sticky_ui_theme::G2, false);
  }
}

RTC_DATA_ATTR sticky_photo_clock::PhotoClockConfig rtcPhotoCfg{};
RTC_DATA_ATTR bool rtcPhotoCfgValid = false;
RTC_DATA_ATTR bool rtcPhotoAlbumReady = false;

sticky_photo_clock::PhotoClockConfig cachedPhotoCfg;
bool photoCfgLoaded = false;
std::vector<std::string> cachedPhotoList;
std::string cachedPhotoLoadedName;
uint8_t* cachedPhotoBuf = nullptr;
uint8_t lastPhotoRotateHour = 255;
uint8_t lastPhotoRotateDay = 255;

void ensurePhotoClockState(bool forceReload) {
  if (!photoCfgLoaded && rtcPhotoCfgValid && !forceReload) {
    cachedPhotoCfg = rtcPhotoCfg;
    photoCfgLoaded = true;
  }
  if (!photoCfgLoaded || forceReload) {
    if (sticky_photo_clock::loadConfig(cachedPhotoCfg)) {
      rtcPhotoCfg = cachedPhotoCfg;
      rtcPhotoCfgValid = true;
    } else if (rtcPhotoCfgValid) {
      cachedPhotoCfg = rtcPhotoCfg;
    }
    photoCfgLoaded = true;
  }
  if (forceReload || cachedPhotoList.empty()) {
    if (sticky_photo_clock::listPhotos(cachedPhotoList) && !cachedPhotoList.empty()) {
      rtcPhotoAlbumReady = true;
      if (cachedPhotoCfg.photoIdx >= cachedPhotoList.size()) {
        cachedPhotoCfg.photoIdx = 0;
        rtcPhotoCfg.photoIdx = 0;
      }
    } else if (forceReload) {
      rtcPhotoAlbumReady = false;
    }
  }
}

void drawAnalogSubDial(int cx, int cy, int r, const sticky_astro::AstroSnapshot& astro) {
  const int subCx = cx;
  const int subCy = cy + (r * 42) / 100;
  const int subR = std::max(14, (r * 22) / 100);
  if (astro.isDay) {
    canvas.fillCircleColor(subCx, subCy, subR, sticky_ui_theme::G0);
    canvas.drawCircleColor(subCx, subCy, subR, sticky_ui_theme::G3);
    const int sunR = std::max(5, subR / 3);
    canvas.fillCircleColor(subCx, subCy, sunR, sticky_ui_theme::G3);
    for (int k = 0; k < 8; ++k) {
      const float a = static_cast<float>(k) * 0.785398f;
      const int x0 = subCx + static_cast<int>(cosf(a) * (sunR + 2));
      const int y0 = subCy + static_cast<int>(sinf(a) * (sunR + 2));
      const int x1 = subCx + static_cast<int>(cosf(a) * (subR - 3));
      const int y1 = subCy + static_cast<int>(sinf(a) * (subR - 3));
      canvas.drawThickLineColor(x0, y0, x1, y1, 1, sticky_ui_theme::G3);
    }
  } else {
    canvas.fillCircleColor(subCx, subCy, subR, sticky_ui_theme::G3);
    const int moonR = std::max(6, (subR * 52) / 100);
    canvas.fillCircleColor(subCx, subCy, moonR, sticky_ui_theme::G0);
    const float ph = astro.moonPhase;
    const float illum = 0.5f * (1.0f - cosf(ph * 6.2831853f));
    const int shift = static_cast<int>((illum - 0.5f) * 2.0f * static_cast<float>(moonR) * 1.45f);
    if (std::abs(shift) < moonR * 2) {
      canvas.fillCircleColor(subCx + ((ph < 0.5f) ? -shift : shift), subCy, moonR, sticky_ui_theme::G3);
    }
  }
}

void drawAnalogHandsOnly(int cx, int cy, int r, uint8_t hh, uint8_t mm) {
  const float minAng = (static_cast<float>(mm) * 6.0f - 90.0f) * 0.01745329f;
  const float hrAng = (static_cast<float>(hh % 12) * 30.0f + static_cast<float>(mm) * 0.5f - 90.0f) * 0.01745329f;
  const int hrLen = (r * 48) / 100;
  const int minLen = std::max(28, std::min(r - 20, (r * 74) / 100));
  const int hx = cx + static_cast<int>(cosf(hrAng) * static_cast<float>(hrLen));
  const int hy = cy + static_cast<int>(sinf(hrAng) * static_cast<float>(hrLen));
  const int mx = cx + static_cast<int>(cosf(minAng) * static_cast<float>(minLen));
  const int my = cy + static_cast<int>(sinf(minAng) * static_cast<float>(minLen));
  canvas.drawThickLineColor(cx, cy, hx, hy, (r >= 96) ? 5 : 4, sticky_ui_theme::G3);
  canvas.drawThickLineColor(cx, cy, mx, my, (r >= 96) ? 3 : 2, sticky_ui_theme::G3);
  canvas.fillCircleColor(cx, cy, 4, sticky_ui_theme::G3);
  canvas.fillCircleColor(cx, cy, 1, sticky_ui_theme::G0);
}

void drawAnalogInnerExtras(const sticky_photo_clock::PhotoLayout& lo,
                           const sticky_astro::AstroSnapshot& astro,
                           const struct tm& loc, bool hasEp,
                           bool hasEnv, float tempC) {
  if (cachedPhotoCfg.showAstro) {
    drawAnalogSubDial(lo.cx, lo.cy, lo.radius, astro);
  }
  if (lo.radius >= 90 && (cachedPhotoCfg.showDate || (cachedPhotoCfg.showEnv && hasEnv))) {
    char topTxt[24] = "";
    if (cachedPhotoCfg.showDate && cachedPhotoCfg.showEnv && hasEnv && hasEp) {
      snprintf(topTxt, sizeof(topTxt), "%02d/%02d %.0f°", loc.tm_mon + 1, loc.tm_mday, displayTempVal(tempC));
    } else if (cachedPhotoCfg.showDate && hasEp) {
      snprintf(topTxt, sizeof(topTxt), "%02d/%02d", loc.tm_mon + 1, loc.tm_mday);
    } else if (cachedPhotoCfg.showEnv && hasEnv) {
      snprintf(topTxt, sizeof(topTxt), "%.1f°", displayTempVal(tempC));
    }
    if (topTxt[0] != '\0') {
      canvas.drawCenteredTextColor(kFont20, lo.cx, lo.cy - (lo.radius * 46) / 100, topTxt,
                                   sticky_ui_theme::G3, false);
    }
  }
}

bool drawPhotoClockPage(const sticky_astro::AstroSnapshot& astro, const struct tm& loc, bool hasEp,
                        const sticky_lunar::LunarDate& lunar, bool isEn,
                        bool hasEnv, float tempC, float humPct, uint8_t hh, uint8_t mm) {
  ensurePhotoClockState(false);
  if (cachedPhotoList.empty()) {
    snprintf(statusHeaderLine, sizeof(statusHeaderLine), "%s",
             isEn ? "Photo Watch: No photos on SD (using Cabin)"
                  : "相框腕錶尚無相片，暫顯北歐木屋");
    Serial.println("[CLOCK] clock_scene=2 but 0 photos in /sticky/clock_photos/ -> fallback to Cabin");
    return false;
  }

  const size_t idx = static_cast<size_t>(cachedPhotoCfg.photoIdx) % cachedPhotoList.size();
  const std::string& targetName = cachedPhotoList[idx];
  if (!cachedPhotoBuf) {
    cachedPhotoBuf = static_cast<uint8_t*>(
        heap_caps_malloc(sticky_photo_clock::kPhotoBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!cachedPhotoBuf) cachedPhotoBuf = static_cast<uint8_t*>(malloc(sticky_photo_clock::kPhotoBytes));
  }
  if (!cachedPhotoBuf) return false;
  if (cachedPhotoLoadedName != targetName) {
    if (!sticky_photo_clock::loadPhoto4G(targetName.c_str(), cachedPhotoBuf)) return false;
    cachedPhotoLoadedName = targetName;
  }

  uint8_t* lsb = const_cast<uint8_t*>(canvas.lsbBuffer());
  uint8_t* msb = display.getFrameBuffer();
  if (!lsb || !msb) return false;
  memcpy(lsb, cachedPhotoBuf, kFrame1BitSize);
  memcpy(msb, cachedPhotoBuf + kFrame1BitSize, kFrame1BitSize);

  const bool land = canvas.isLandscape();
  const int cw = canvas.width();
  const int ch = canvas.height();
  const auto lo = sticky_photo_clock::computeLayout(cachedPhotoCfg, land, cw, ch);

  if (lo.style == 0) {
    canvas.fillCircleColor(lo.cx, lo.cy, lo.radius, sticky_ui_theme::G0);
    canvas.drawCircleColor(lo.cx, lo.cy, lo.radius, sticky_ui_theme::G3);
    canvas.drawCircleColor(lo.cx, lo.cy, lo.radius - 1, sticky_ui_theme::G3);
    for (int i = 0; i < 12; ++i) {
      const float a = (static_cast<float>(i) * 30.0f - 90.0f) * 0.01745329f;
      const bool major = (i % 3 == 0);
      const int rOut = lo.radius - 4;
      const int rIn = lo.radius - (major ? 14 : 9);
      const int x0 = lo.cx + static_cast<int>(cosf(a) * static_cast<float>(rIn));
      const int y0 = lo.cy + static_cast<int>(sinf(a) * static_cast<float>(rIn));
      const int x1 = lo.cx + static_cast<int>(cosf(a) * static_cast<float>(rOut));
      const int y1 = lo.cy + static_cast<int>(sinf(a) * static_cast<float>(rOut));
      canvas.drawThickLineColor(x0, y0, x1, y1, major ? 3 : 2, sticky_ui_theme::G3);
    }
    drawAnalogInnerExtras(lo, astro, loc, hasEp, hasEnv, tempC);
    drawAnalogHandsOnly(lo.cx, lo.cy, lo.radius, hh, mm);
  } else {
    canvas.fillRoundRectColor(lo.cardX - 2, lo.cardY - 2, lo.cardW + 4, lo.cardH + 4, 14, sticky_ui_theme::G0);
    canvas.fillRoundRectColor(lo.cardX, lo.cardY, lo.cardW, lo.cardH, 12, sticky_ui_theme::G0);
    canvas.drawRoundRectColor(lo.cardX, lo.cardY, lo.cardW, lo.cardH, 12, 2, sticky_ui_theme::G3);
    if (cachedPhotoCfg.showAstro || cachedPhotoCfg.showEnv) {
      char topMeta[32] = "";
      if (cachedPhotoCfg.showAstro && cachedPhotoCfg.showEnv && hasEnv) {
        snprintf(topMeta, sizeof(topMeta), "%s  %.1f° %.0f%%", astro.isDay ? "☀" : "☾", displayTempVal(tempC), humPct);
      } else if (cachedPhotoCfg.showEnv && hasEnv) {
        snprintf(topMeta, sizeof(topMeta), "%.1f°  %.0f%%", displayTempVal(tempC), humPct);
      } else if (cachedPhotoCfg.showAstro) {
        snprintf(topMeta, sizeof(topMeta), "%s %02d:%02d/%02d:%02d", astro.isDay ? "☀" : "☾",
                 astro.sunriseMin / 60, astro.sunriseMin % 60, astro.sunsetMin / 60, astro.sunsetMin % 60);
      }
      if (topMeta[0] != '\0') {
        canvas.drawCenteredTextColor(kFont20, lo.cx, lo.cardY + 8, topMeta, sticky_ui_theme::G3, false);
      }
    }
    char hm[8];
    formatClockHm(hh, mm, hm, sizeof(hm));
    canvas.drawCenteredTextColor(lo.largeFont ? kFont120 : kFont88, lo.cx, lo.digitY, hm, sticky_ui_theme::G3, false);
    if (cachedPhotoCfg.showDate || cachedPhotoCfg.showLunar || rtcState.use12h) {
      char botMeta[56] = "";
      if (cachedPhotoCfg.showLunar && hasEp) {
        char lbuf[24] = "";
        if (isEn) sticky_lunar::formatLunarEn(lunar, lbuf, sizeof(lbuf));
        else sticky_lunar::formatLunarZh(lunar, lbuf, sizeof(lbuf));
        if (cachedPhotoCfg.showDate) snprintf(botMeta, sizeof(botMeta), "%s %s %s", rtcDateStr, rtcWeekdayStr, lbuf);
        else snprintf(botMeta, sizeof(botMeta), "%s", lbuf);
      } else if (cachedPhotoCfg.showDate) {
        snprintf(botMeta, sizeof(botMeta), "%s  %s", rtcDateStr, rtcWeekdayStr);
      }
      if (rtcState.use12h) {
        const char* ap = (hh >= 12) ? "PM" : "AM";
        if (botMeta[0] != '\0') {
          const size_t bl = strlen(botMeta);
          snprintf(botMeta + bl, sizeof(botMeta) - bl, " · %s", ap);
        } else {
          snprintf(botMeta, sizeof(botMeta), "%s", ap);
        }
      }
      if (botMeta[0] != '\0') {
        const int botY = (cachedPhotoCfg.showDate || cachedPhotoCfg.showLunar)
                             ? (lo.cardY + lo.cardH - 28)
                             : (lo.cardY + lo.cardH + 4);
        canvas.drawCenteredTextColor(kFont20, lo.cx, botY, botMeta, sticky_ui_theme::G3, false);
      }
    }
  }
  canvas.fillRoundRectColor(cw - 48, 8, 40, 32, 8, sticky_ui_theme::G0);
  canvas.drawHamburgerMenuIcon(cw - 28, land ? 20 : 23, true);
  canvas.drawPageCapsule(cw / 2, land ? 462 : 780, 0, 4);
  return true;
}

void drawClockPage(bool nightSaverMode) {
  const auto& tr = sticky_i18n::trBundle();
  const bool isEn = (sticky_i18n::activeLocale() == sticky_i18n::Locale::EnUs);
  const bool land = canvas.isLandscape();
  const int cw = canvas.width();
  canvas.drawHamburgerMenuIcon(cw - 28, land ? 20 : 23, true);

  uint16_t pct = 100;
  const bool hasPct = battery.readPercentageChecked(pct);
  const bool chg = battery.isCharging();
  if (rtcState.clockView == 0) {
    drawMinimalBatteryHeader(20, land ? 12 : 16, pct, hasPct, chg, cachedUsbAttached);
  }

  if (interactiveInited) {
    float liveT = NAN, liveH = NAN;
    if (envSensor.present() && envSensor.read(liveT, liveH)) {
      rtcState.cachedTempC = liveT;
      rtcState.cachedHumPct = liveH;
      const uint32_t ep = rtcNowEpoch();
      if (ep > 0) rtcState.lastEnvReadEpoch = ep;
    }
  }

  struct tm loc{};
  const uint32_t nowEp = rtcNowEpoch(&loc);
  const sticky_lunar::LunarDate lunar =
      (nowEp > 0) ? sticky_lunar::gregorianToLunar(loc.tm_year + 1900, loc.tm_mon + 1, loc.tm_mday)
                  : sticky_lunar::LunarDate{};

  char dateLine[64];
  if (nowEp > 0) {
    char lbuf[28] = "";
    if (isEn) sticky_lunar::formatLunarEn(lunar, lbuf, sizeof(lbuf));
    else sticky_lunar::formatLunarZh(lunar, lbuf, sizeof(lbuf));
    if (lbuf[0] != '\0') snprintf(dateLine, sizeof(dateLine), "%s %s · %s", rtcDateStr, rtcWeekdayStr, lbuf);
    else snprintf(dateLine, sizeof(dateLine), "%s   %s", rtcDateStr, rtcWeekdayStr);
  } else {
    snprintf(dateLine, sizeof(dateLine), "%s   %s", rtcDateStr, rtcWeekdayStr);
  }

  if (rtcState.clockView == 0) {
    sticky_astro::AstroSnapshot astro = (nowEp > 0)
                                            ? sticky_astro::computeAstro(static_cast<time_t>(nowEp), loc,
                                                                         rtcState.latDeg, rtcState.lonDeg)
                                            : sticky_astro::AstroSnapshot{};
    if (!astro.valid) {
      astro.valid = true;
      astro.isDay = (loc.tm_hour >= 6 && loc.tm_hour < 18) || (nowEp == 0);
      astro.sunriseMin = 360;
      astro.sunsetMin = 1080;
      astro.arcPos = 0.45f;
      astro.moonPhase = 0.25f;
    }

    const bool hasEnv = (!isnan(rtcState.cachedTempC) && !isnan(rtcState.cachedHumPct));
    const float shownTempC = hasEnv
                                 ? (applyThermalOffsetC(rtcState.cachedTempC))
                                 : NAN;
    sticky_prefs::WeatherCache wth{};
    const bool gotWthCache = (nowEp > 0 && sticky_prefs::getWeatherCache(wth) && wth.ts > 0);
    const bool hasWeather = gotWthCache && nowEp >= wth.ts &&
                            (nowEp - wth.ts) <= sticky_sleep_calendar::kWeatherMaxAgeSec * 4u;
    const uint8_t effWmo = (hasWeather && wth.hasCur && wth.curWmoCode != 255u) ? wth.curWmoCode : wth.wmoCode;
    const int outTMin = hasWeather ? ((wth.tMin10 + (wth.tMin10 >= 0 ? 5 : -5)) / 10) : 0;
    const int outTMax = hasWeather ? ((wth.tMax10 + (wth.tMax10 >= 0 ? 5 : -5)) / 10) : 0;
    const uint8_t outPop = hasWeather ? std::max(wth.hasCur ? wth.curPop : static_cast<uint8_t>(0), wth.pop) : 0u;
    const bool modeA = !nightSaverMode;
    if (!nightSaverMode && rtcState.clockSceneMode == 2) {
      const uint8_t hh = (nowEp > 0) ? static_cast<uint8_t>(loc.tm_hour) : 12;
      const uint8_t mm = (nowEp > 0) ? static_cast<uint8_t>(loc.tm_min) : 0;
      if (drawPhotoClockPage(astro, loc, nowEp > 0, lunar, isEn, hasEnv, shownTempC, rtcState.cachedHumPct, hh, mm)) {
        return;
      }
    }

    auto isNightHour = [&](uint8_t hr) -> bool {
      const int mins = static_cast<int>(hr) * 60 + 30;
      if (astro.sunriseMin > 0 && astro.sunsetMin > astro.sunriseMin) {
        return (mins < astro.sunriseMin) || (mins >= astro.sunsetMin);
      }
      return (hr < 6u || hr >= 18u);
    };

    // Pure white high-contrast 3-slot forecast card (G0 fill + 2px G3 border, 12px radius)
    auto drawUnboxedForecastStrip = [&](int fx, int fy, int fw, int fh, int iconSz) {
      (void)modeA;
      // Soft architectural G1 card backdrop with delicate G2 border & inner dividers (Braun/Muji balance)
      canvas.fillRoundRectColor(fx, fy, fw, fh, 14, sticky_ui_theme::G1);
      canvas.drawRoundRectColor(fx, fy, fw, fh, 14, 1, sticky_ui_theme::G2);
      const int colW = fw / 3;
      for (int i = 0; i < 3; ++i) {
        const int colX = fx + i * colW;
        const int colCx = colX + colW / 2;
        if (i > 0) canvas.drawVLineColor(colX, fy + 18, fh - 36, 1, sticky_ui_theme::G2);
        const auto& sl = wth.slots[i];
        char hrTxt[12];
        if (hasWeather && sl.hour <= 23u && sl.wmoCode != 255u) {
          snprintf(hrTxt, sizeof(hrTxt), "%02u:00", static_cast<unsigned>(sl.hour));
          canvas.drawCenteredTextColor(kFont20, colCx, fy + 10, hrTxt, sticky_ui_theme::G2, false);
          const int vK = sticky_ui_theme::weatherVisualKind(sl.wmoCode);
          canvas.drawWeatherVectorIcon(colCx, fy + 62, iconSz, vK, isNightHour(sl.hour));
          char tTxt[12];
          snprintf(tTxt, sizeof(tTxt), "%.0f°", displayTempVal(static_cast<float>(sl.tempC)));
          const bool hasPop = (sl.pop >= 10u);
          canvas.drawCenteredTextColor(kFont30, colCx, hasPop ? (fy + fh - 66) : (fy + fh - 54), tTxt, sticky_ui_theme::G3, false);
          if (hasPop) {
            char pTxt[12];
            snprintf(pTxt, sizeof(pTxt), "%u%%", static_cast<unsigned>(sl.pop));
            const int pw = canvas.measureText(kFont20, pTxt);
            const int grpW = 18 + pw;
            const int px = colCx - grpW / 2;
            const int py = fy + fh - 32;
            canvas.drawIcon16(sticky_ui_theme::kIconUmbrella16, px, py + 4, sticky_ui_theme::G2);
            canvas.drawTextColor(kFont20, px + 18, py, pTxt, sticky_ui_theme::G2, false);
          }
        } else {
          snprintf(hrTxt, sizeof(hrTxt), "+%dh", (i + 1) * 3);
          canvas.drawCenteredTextColor(kFont20, colCx, fy + 12, hrTxt, sticky_ui_theme::G2, false);
          canvas.drawWeatherVectorIcon(colCx, fy + 66, iconSz, 2, isNightHour(static_cast<uint8_t>((loc.tm_hour + (i + 1) * 3) % 24)));
          canvas.drawCenteredTextColor(kFont30, colCx, fy + fh - 52, "--°", sticky_ui_theme::G3, false);
        }
      }
    };

    if (!land) {
      // Portrait (480 x 800): Balanced 3-band minimalist Time-First composition
      if (nightSaverMode) {
        sticky_astro::AstroSnapshot nightAstro = astro;
        nightAstro.isDay = false;
        drawSkyArchWindow(nightAstro, isEn, 240, 200, 132, false, hasWeather ? effWmo : 255);
        canvas.fillRoundRectColor(80, 254, 320, 48, 12, sticky_ui_theme::G1);
        canvas.drawCenteredTextColor(kFont20, 240, 267, tr.lbl_night_saver, sticky_ui_theme::G3, true);
        drawMinimalistDateRow(240, 344, loc, nowEp > 0, lunar, isEn);
      } else {
        drawSkyArchWindow(astro, isEn, 240, 178, 132, true, hasWeather ? effWmo : 255);
        canvas.drawCenteredTextColor(kFont156, 240, 222, rtcHmStr, sticky_ui_theme::G3, false);
        drawMinimalistDateRow(240, 354, loc, nowEp > 0, lunar, isEn);
      }
      drawNordicHouseWeather(24, 412, 565, 432, hasEnv, shownTempC, rtcState.cachedHumPct,
                             hasWeather, outTMin, outTMax, outPop);
      drawUnboxedForecastStrip(24, 586, 432, 156, 44);
      canvas.drawPageCapsule(240, 780, 0, 4);
      return;
    }

    // Landscape (800 x 480): Time-First Hero Top (~55%) + Aligned Bottom Companion (~45%)
    if (nightSaverMode) {
      sticky_astro::AstroSnapshot nightAstro = astro;
      nightAstro.isDay = false;
      drawSkyArchWindow(nightAstro, isEn, 154, 178, 116, false, hasWeather ? effWmo : 255);
      canvas.fillRoundRectColor(380, 78, 300, 54, 12, sticky_ui_theme::G1);
      canvas.drawCenteredTextColor(kFont26, 530, 92, tr.lbl_night_saver, sticky_ui_theme::G3, true);
      drawMinimalistDateRow(530, 180, loc, nowEp > 0, lunar, isEn);
    } else {
      drawSkyArchWindow(astro, isEn, 154, 178, 116, true, hasWeather ? effWmo : 255);
      canvas.drawCenteredTextColor(kFont168, 538, 48, rtcHmStr, sticky_ui_theme::G3, false);
      drawMinimalistDateRow(538, 196, loc, nowEp > 0, lunar, isEn);
    }
    drawNordicHouseWeather(24, 264, 424, 354, hasEnv, shownTempC, rtcState.cachedHumPct,
                           hasWeather, outTMin, outTMax, outPop);
    drawUnboxedForecastStrip(396, 264, 380, 160, 42);
    canvas.drawPageCapsule(400, 462, 0, 4);
    return;
  }

  // Memo & Agenda View (Mode A 1-bit crisp white card + dithered chrome)
  char memoHm[16];
  if (rtcState.use12h && nowEp > 0) {
    snprintf(memoHm, sizeof(memoHm), "%s %s", rtcHmStr, (loc.tm_hour >= 12) ? "PM" : "AM");
  } else {
    snprintf(memoHm, sizeof(memoHm), "%s", rtcHmStr);
  }
  canvas.drawTextColor(kFont26, 24, 16, memoHm, sticky_ui_theme::G3, true);
  canvas.drawTextColor(kFont20, 24, 50, dateLine, sticky_ui_theme::G3, false, land ? 420 : 340);
  if (!memoRecordingActive) {
    const int vx = land ? (cw - 246) : 216;
    canvas.drawRoundRectColor(vx, 12, 126, 40, 10, 2, sticky_ui_theme::G3);
    canvas.drawCenteredTextColor(kFont20, vx + 63, 21, tr.pill_voice_asst, sticky_ui_theme::G3, true);
  }

  const bool hasAgendaCard = !cachedAgenda.empty();
  const int totalCards = static_cast<int>(cachedMemos.size()) + 1 + (hasAgendaCard ? 1 : 0);
  if (cachedMemoIdx < 0 || cachedMemoIdx >= totalCards) cachedMemoIdx = 0;

  std::string agendaBodyBuf;
  const char* cardTitle = memoRecordingActive ? tr.title_memo_rec : noticeTitle;
  const char* cardTime = memoRecordingActive ? rtcHmStr : noticeTime;
  const char* cardBody = memoRecordingActive ? tr.msg_memo_rec_hint : noticeBody;
  bool cardPending = false;
  if (!memoRecordingActive) {
    if (cachedMemoIdx < static_cast<int>(cachedMemos.size())) {
      const auto& m = cachedMemos[static_cast<size_t>(cachedMemoIdx)];
      cardTitle = m.title;
      cardTime = m.ts;
      cardBody = m.body;
      cardPending = !m.uploaded;
    } else if (hasAgendaCard && cachedMemoIdx == static_cast<int>(cachedMemos.size())) {
      cardTitle = tr.title_agenda;
      cardTime = rtcDateStr;
      for (const auto& a : cachedAgenda) {
        if (!agendaBodyBuf.empty()) agendaBodyBuf += "\n";
        agendaBodyBuf += "● ";
        if (a.time[0] != '\0') {
          agendaBodyBuf += a.time;
          agendaBodyBuf += "  ";
        }
        agendaBodyBuf += a.title;
      }
      cardBody = agendaBodyBuf.c_str();
    }
  }

  const int boxX = 20;
  const int boxY = land ? 84 : 100;
  const int boxW = cw - 40;
  const int boxH = land ? 298 : 604;
  canvas.fillRoundRectColor(boxX, boxY, boxW, boxH, 12, sticky_ui_theme::G0);
  canvas.drawRoundRectColor(boxX, boxY, boxW, boxH, 12, 2, sticky_ui_theme::G3);
  canvas.drawTextColor(kFont26, boxX + 18, boxY + 14, cardTitle, sticky_ui_theme::G3, true, boxW - 120);

  if (!memoRecordingActive) {
    char idxTag[20];
    snprintf(idxTag, sizeof(idxTag), "%d / %d", cachedMemoIdx + 1, totalCards);
    canvas.drawRightTextColor(kFont20, boxX + boxW - 18, boxY + 18, idxTag, sticky_ui_theme::G3);
  }

  char subLine[48];
  snprintf(subLine, sizeof(subLine), "%s%s", cardTime, cardPending ? (isEn ? " · Pending" : " · 待補傳") : "");
  canvas.drawTextColor(kFont20, boxX + 18, boxY + 52, subLine, sticky_ui_theme::G3);
  canvas.drawHLineColor(boxX + 16, boxY + 82, boxW - 32, 1, sticky_ui_theme::G3);
  canvas.drawWrappedTextColor(kFont26, boxX + 18, boxY + 92, boxW - 36, cardBody,
                              land ? 4 : 11, 8, sticky_ui_theme::G3);

  const bool isDeletableMemo = !memoRecordingActive && (cachedMemoIdx < static_cast<int>(cachedMemos.size()));
  if (!memoRecordingActive) {
    const int ctlY = land ? 316 : 640;
    const int ctlH = 56;
    const int ctlW = boxW - 24;
    const int ctlX = boxX + 12;
    char syncLbl[24];
    if (cachedQueuedCount > 0) snprintf(syncLbl, sizeof(syncLbl), isEn ? "Sync(%d)" : "補傳(%d)", cachedQueuedCount);
    else snprintf(syncLbl, sizeof(syncLbl), isEn ? "Sync" : "同步");

    const int nSeg = isDeletableMemo ? 4 : 3;
    const int segW = ctlW / nSeg;
    canvas.fillRoundRectDither1Bit(ctlX, ctlY, ctlW, ctlH, 10, 12);
    canvas.drawRoundRectColor(ctlX, ctlY, ctlW, ctlH, 10, 1, sticky_ui_theme::G3);
    for (int s = 1; s < nSeg; ++s) {
      canvas.drawVLineColor(ctlX + s * segW, ctlY + 6, ctlH - 12, 1, sticky_ui_theme::G3);
    }
    const int ty = ctlY + 17;
    if (isDeletableMemo) {
      canvas.drawCenteredTextColor(kFont20, ctlX + segW / 2, ty, isEn ? "< Prev" : "< 上筆", sticky_ui_theme::G3);
      canvas.drawCenteredTextColor(kFont20, ctlX + segW + segW / 2, ty, syncLbl, sticky_ui_theme::G3, true);
      canvas.drawCenteredTextColor(kFont20, ctlX + 2 * segW + segW / 2, ty, tr.btn_delete_short, sticky_ui_theme::G3, true);
      canvas.drawCenteredTextColor(kFont20, ctlX + 3 * segW + (ctlW - 3 * segW) / 2, ty, isEn ? "Next >" : "下筆 >", sticky_ui_theme::G3);
    } else {
      canvas.drawCenteredTextColor(kFont20, ctlX + segW / 2, ty, isEn ? "< Prev" : "< 上一筆", sticky_ui_theme::G3);
      canvas.drawCenteredTextColor(kFont20, ctlX + segW + segW / 2, ty,
                                   cachedQueuedCount > 0 ? syncLbl : (isEn ? "Sync Now" : "立即同步"),
                                   sticky_ui_theme::G3, true);
      canvas.drawCenteredTextColor(kFont20, ctlX + 2 * segW + (ctlW - 2 * segW) / 2, ty, isEn ? "Next >" : "下一筆 >", sticky_ui_theme::G3);
    }
  }

  const int py = land ? 394 : 716;
  const int ph = land ? 72 : 76;
  const int bw = cw - 32;
  if (memoRecordingActive) {
    const int splitX = 16 + (land ? (bw * 6) / 10 : 280);
    canvas.fillRoundRectColor(16, py, splitX - 20, ph, 12, sticky_ui_theme::G3);
    canvas.fillRoundRectDither1Bit(splitX + 4, py, cw - 20 - splitX, ph, 12, 12);
    canvas.drawRoundRectColor(splitX + 4, py, cw - 20 - splitX, ph, 12, 1, sticky_ui_theme::G3);
    canvas.drawCenteredTextColor(kFont20, (16 + splitX) / 2, py + (ph - 22) / 2, tr.btn_memo_stop_save, sticky_ui_theme::G0, true);
    canvas.drawCenteredTextColor(kFont20, (splitX + cw - 16) / 2, py + (ph - 22) / 2, tr.btn_memo_cancel, sticky_ui_theme::G3, true);
  } else {
    const int splitX = cw / 2;
    canvas.fillRoundRectColor(16, py, splitX - 20, ph, 12, sticky_ui_theme::G3);
    canvas.fillRoundRectDither1Bit(splitX + 4, py, cw - 20 - splitX, ph, 12, 12);
    canvas.drawRoundRectColor(splitX + 4, py, cw - 20 - splitX, ph, 12, 1, sticky_ui_theme::G3);
    canvas.drawCenteredTextColor(kFont20, (16 + splitX) / 2, py + (ph - 22) / 2, tr.pill_rec_memo, sticky_ui_theme::G0, true);
    canvas.drawCenteredTextColor(kFont20, (splitX + cw - 16) / 2, py + (ph - 22) / 2, tr.btn_back_clock, sticky_ui_theme::G3, true);
  }

  if (memoDeleteConfirmOpen && isDeletableMemo) {
    const int dx = (cw - 392) / 2;
    const int dy = land ? 120 : 270;
    canvas.fillRoundRectColor(dx - 6, dy - 6, 404, 236, 16, sticky_ui_theme::G0);
    canvas.fillRoundRectDither1Bit(dx + 4, dy + 4, 392, 224, 14, 25);
    canvas.fillRoundRectColor(dx, dy, 392, 224, 14, sticky_ui_theme::G0);
    canvas.drawRoundRectColor(dx, dy, 392, 224, 14, 2, sticky_ui_theme::G3);
    canvas.drawCenteredTextColor(kFont26, cw / 2, dy + 28, tr.title_del_confirm, sticky_ui_theme::G3, true);
    canvas.drawCenteredTextColor(kFont20, cw / 2, dy + 80, tr.msg_del_confirm, sticky_ui_theme::G3);
    canvas.fillRoundRectColor(dx + 20, dy + 142, 166, 56, 10, sticky_ui_theme::G3);
    canvas.drawCenteredTextColor(kFont20, dx + 103, dy + 158, tr.btn_confirm_del, sticky_ui_theme::G0, true);
    canvas.fillRoundRectDither1Bit(dx + 206, dy + 142, 166, 56, 10, 12);
    canvas.drawRoundRectColor(dx + 206, dy + 142, 166, 56, 10, 1, sticky_ui_theme::G3);
    canvas.drawCenteredTextColor(kFont20, dx + 289, dy + 158, tr.btn_memo_cancel, sticky_ui_theme::G3, true);
  }
}

bool wasSysMenuOpen = false;

void formatStockDisplayPrice(const StockEntry& s, char* out, size_t outSz) {
  if (strcmp(s.price, "--") == 0 || s.price[0] == '\0') {
    snprintf(out, outSz, "--");
    return;
  }
  const bool isFx = (strchr(s.code, '/') != nullptr);
  const bool isIdx = (strcmp(s.code, "TWII") == 0 || strcmp(s.code, "SPX") == 0 ||
                      strcmp(s.code, "NDX") == 0 || strcmp(s.code, "SOX") == 0);
  if (isFx || isIdx || s.price[0] == '$') {
    snprintf(out, outSz, "%s", s.price);
  } else if (s.code[0] >= '0' && s.code[0] <= '9') {
    snprintf(out, outSz, "NT$%s", s.price);
  } else {
    snprintf(out, outSz, "$%s", s.price);
  }
}

static void formatStockSecondaryMetric(const StockEntry& s, bool isEn, char* out, size_t outSz) {
  out[0] = '\0';
  // Strip commas to parse numeric price & percentage delta
  char cleanP[24];
  size_t pi = 0;
  for (size_t i = 0; s.price[i] && pi + 1 < sizeof(cleanP); ++i) {
    if ((s.price[i] >= '0' && s.price[i] <= '9') || s.price[i] == '.') cleanP[pi++] = s.price[i];
  }
  cleanP[pi] = '\0';
  const char* cp = s.change;
  const char* lpar = strchr(s.change, '(');
  if (lpar && strchr(lpar, '%')) cp = lpar + 1;
  while (*cp == ' ' || *cp == '+') ++cp;
  char* endP = nullptr;
  char* endC = nullptr;
  const double px = (pi > 0) ? strtod(cleanP, &endP) : 0.0;
  const double pct = strtod(cp, &endC);
  if (px > 0.0 && endC != cp && std::isfinite(pct) && (1.0 + pct / 100.0) > 0.1) {
    const double prev = px / (1.0 + pct / 100.0);
    const double diff = px - prev;
    const int dec = (px >= 1000.0) ? 0 : ((px >= 100.0) ? 1 : 2);
    snprintf(out, outSz, isEn ? "Prev %.*f (%+.*f)" : "昨收 %.*f (%+.*f)", dec, prev, dec, diff);
  } else {
    snprintf(out, outSz, "%s", s.code);
  }
}

void drawStockPage(int pageIdx) {
  const bool isEn = sticky_i18n::isEn();
  const StockPageData& pg = stockPages[pageIdx];
  const int cw = canvas.width();
  const bool land = canvas.isLandscape();

  // Compact icon-only Refresh button (40x36) safely outside 76x64 top-right menu hitbox
  const int refW = 40;
  const int refH = 36;
  const int refX = cw - 122;
  canvas.drawTextColor(kFont26, 24, 14, pg.title, sticky_ui_theme::G3, true, refX - 32);
  canvas.drawRoundRectColor(refX, 8, refW, refH, 8, 2, sticky_ui_theme::G3);
  canvas.drawIcon16(sticky_ui_theme::kIconRefresh16, refX + 12, 18, sticky_ui_theme::G3);
  canvas.drawHamburgerMenuIcon(cw - 28, land ? 20 : 23, true);

  char subBuf[96];
  if (pg.subtitle[0] != '\0') snprintf(subBuf, sizeof(subBuf), "%s · %s", pg.updatedAt, pg.subtitle);
  else snprintf(subBuf, sizeof(subBuf), "%s", pg.updatedAt);
  canvas.drawTextColor(kFont20, 24, 52, subBuf, sticky_ui_theme::G3, false, cw - 48);
  canvas.drawHLineColor(24, 84, cw - 48, 1, sticky_ui_theme::G3);

  for (int i = 0; i < 4; ++i) {
    const StockEntry& s = pg.items[i];
    const int cx = land ? ((i % 2 == 0) ? 20 : 408) : 20;
    const int cardW = land ? 372 : 440;
    const int cy = land ? (94 + (i / 2) * 172) : (96 + i * 156);
    const int ch = land ? 160 : 144;
    canvas.fillRoundRectColor(cx, cy, cardW, ch, 12, sticky_ui_theme::G1);

    char priceTxt[32];
    formatStockDisplayPrice(s, priceTxt, sizeof(priceTxt));
    const int priceW = canvas.measureText(kFont26, priceTxt);
    const int priceRightX = cx + cardW - 16;
    canvas.drawRightTextColor(kFont26, priceRightX, cy + 14, priceTxt, sticky_ui_theme::G3, true);

    const int codeX = cx + 16;
    const int codeW = canvas.measureText(kFont20, s.code);
    canvas.drawTextColor(kFont20, codeX, cy + 16, s.code, sticky_ui_theme::G3, true);
    char dispName[48];
    snprintf(dispName, sizeof(dispName), "%s", s.name);
    const size_t nlen = strlen(dispName);
    if (nlen >= 2 && strcmp(dispName + nlen - 2, "xT") == 0) dispName[nlen - 2] = '\0';
    const int nameX = codeX + codeW + 10;
    const int nameMaxW = std::max(40, priceRightX - priceW - nameX - 10);
    canvas.drawTextColor(kFont20, nameX, cy + 16, dispName, sticky_ui_theme::G3, false, nameMaxW);

    // Normalize badge to clean percentage only (e.g. "+4.04 (+13.44%)" -> "+13.44%") so pill never clips
    char cleanChg[24];
    const char* lpar = strchr(s.change, '(');
    const char* rpar = lpar ? strchr(lpar + 1, ')') : nullptr;
    if (lpar && rpar && rpar > lpar + 1 && strchr(lpar, '%')) {
      const size_t n = std::min<size_t>(sizeof(cleanChg) - 1, static_cast<size_t>(rpar - (lpar + 1)));
      memcpy(cleanChg, lpar + 1, n);
      cleanChg[n] = '\0';
    } else {
      snprintf(cleanChg, sizeof(cleanChg), "%s", s.change);
    }
    const bool isUp = (cleanChg[0] == '+');
    const bool isDown = (cleanChg[0] == '-' && cleanChg[1] != '-' && cleanChg[1] != '\0');
    char badgeTxt[40];
    if (isUp) {
      snprintf(badgeTxt, sizeof(badgeTxt), "▲ %s", cleanChg);
    } else if (isDown) {
      snprintf(badgeTxt, sizeof(badgeTxt), "▼ -%s", cleanChg + 1);
    } else {
      snprintf(badgeTxt, sizeof(badgeTxt), "%s", cleanChg);
    }

    const int bw = land ? 142 : 154;
    constexpr int bh = 38;
    const int bx = cx + cardW - 16 - bw;
    const int by = cy + ch - 52;

    const int spX = cx + 16;
    const int spY = cy + ch - 54;
    const int spW = std::max(72, bx - spX - 12);
    constexpr int spH = 40;
    if (s.sparkCount >= 2) {
      // 4G Sparkline plot inset only when intraday spark points are available
      canvas.fillRoundRectColor(spX, spY, spW, spH, 8, sticky_ui_theme::G0);
      canvas.drawSparkline4G(spX + 4, spY + 4, spW - 8, spH - 8, s.spark, s.sparkCount);
    } else {
      // No blank placeholder box: display prev close & net delta in G3 Pure Black
      char secLine[48];
      formatStockSecondaryMetric(s, isEn, secLine, sizeof(secLine));
      const std::string cSec = sticky_ui_theme::clipTextUtf8(
          secLine, spW, [&](const char* t) { return canvas.measureText(kFont20, t); });
      canvas.drawTextColor(kFont20, spX, by + 9, cSec.c_str(), sticky_ui_theme::G3, false);
    }

    if (isUp) {
      canvas.fillRoundRectColor(bx, by, bw, bh, 8, sticky_ui_theme::G3);
      canvas.drawCenteredTextColor(kFont20, bx + bw / 2, by + 8, badgeTxt, sticky_ui_theme::G0, true);
    } else if (isDown) {
      canvas.fillRoundRectColor(bx, by, bw, bh, 8, sticky_ui_theme::G0);
      canvas.drawRoundRectColor(bx, by, bw, bh, 8, 2, sticky_ui_theme::G3);
      canvas.drawCenteredTextColor(kFont20, bx + bw / 2, by + 8, badgeTxt, sticky_ui_theme::G3, true);
    } else {
      canvas.fillRoundRectColor(bx, by, bw, bh, 8, sticky_ui_theme::G0);
      canvas.drawRoundRectColor(bx, by, bw, bh, 8, 1, sticky_ui_theme::G3);
      canvas.drawCenteredTextColor(kFont20, bx + bw / 2, by + 8, badgeTxt, sticky_ui_theme::G3, false);
    }
  }

  if (!land) {
    canvas.drawHLineColor(24, 726, cw - 48, 1, sticky_ui_theme::G3);
    char foot[64];
    snprintf(foot, sizeof(foot), isEn ? "%s Updated · UP/DOWN Page" : "%s 已更新 · UP/DOWN 換頁",
             pg.updatedAt[0] ? pg.updatedAt : rtcHmStr);
    canvas.drawCenteredTextColor(kFont20, cw / 2, 738, foot, sticky_ui_theme::G3, false);
  }
  canvas.drawPageCapsule(cw / 2, land ? 462 : 780, pageIdx + 1, 4);
}


// Hybrid 4G-Base + 1-Bit Window Partial Update for ota_0 Clock Page
void getClockWindowLogicalRect(bool land, int& outX, int& outY, int& outW, int& outH) {
  if (rtcState.clockSceneMode == 2) {
    // Use RTC-retained photo watch layout on deep-sleep wake (zero SD I/O needed for Stage B partial updates)
    if (rtcPhotoCfgValid && rtcPhotoAlbumReady) {
      const auto lo = sticky_photo_clock::computeLayout(rtcPhotoCfg, land, canvas.width(), canvas.height());
      outX = lo.winX;
      outY = lo.winY;
      outW = lo.winW;
      outH = lo.winH;
      return;
    }
    ensurePhotoClockState(false);
    if (!cachedPhotoList.empty() || rtcPhotoAlbumReady) {
      const auto lo = sticky_photo_clock::computeLayout(cachedPhotoCfg, land, canvas.width(), canvas.height());
      outX = lo.winX;
      outY = lo.winY;
      outW = lo.winW;
      outH = lo.winH;
      return;
    }
  }
  if (!land) {
    // Portrait: physical X corresponds to logical Y; align Y=216, H=160 (both multiples of 8)
    outX = 24;
    outY = 216;
    outW = 432;
    outH = 160;
  } else {
    // Landscape: physical X corresponds to logical X; align X=320, W=432 (both multiples of 8)
    outX = 320;
    outY = 44;
    outW = 432;
    outH = 168;
  }
}

void drawClockDigitsIntoActiveBuffer(bool land, uint8_t hh, uint8_t mm) {
  if (rtcState.clockSceneMode == 2) {
    const bool useRtcPc = (rtcPhotoCfgValid && rtcPhotoAlbumReady);
    if (!useRtcPc) ensurePhotoClockState(false);
    if (useRtcPc || !cachedPhotoList.empty() || rtcPhotoAlbumReady) {
      const auto& activePcCfg = useRtcPc ? rtcPhotoCfg : cachedPhotoCfg;
      const auto lo = sticky_photo_clock::computeLayout(activePcCfg, land, canvas.width(), canvas.height());
      if (lo.style == 0) {
        struct tm loc{};
        const uint32_t nowEp = rtcNowEpoch(&loc);
        sticky_astro::AstroSnapshot astro = (nowEp > 0)
                                                ? sticky_astro::computeAstro(static_cast<time_t>(nowEp), loc,
                                                                             rtcState.latDeg, rtcState.lonDeg)
                                                : sticky_astro::AstroSnapshot{};
        if (!astro.valid) {
          astro.valid = true;
          astro.isDay = (hh >= 6 && hh < 18);
          astro.moonPhase = 0.25f;
        }
        const bool hasEnv = (!isnan(rtcState.cachedTempC));
        const float shownTempC = hasEnv
                                     ? (applyThermalOffsetC(rtcState.cachedTempC))
                                     : NAN;
        drawAnalogInnerExtras(lo, astro, loc, nowEp > 0, hasEnv, shownTempC);
        drawAnalogHandsOnly(lo.cx, lo.cy, lo.radius, hh, mm);
      } else {
        char hm[8];
        formatClockHm(hh, mm, hm, sizeof(hm));
        canvas.fillRectColor(lo.winX, lo.winY, lo.winW, lo.winH, sticky_ui_theme::G0);
        canvas.drawCenteredTextColor(lo.largeFont ? kFont120 : kFont88, lo.cx, lo.digitY, hm, sticky_ui_theme::G3, false);
      }
      return;
    }
  }
  char hm[8];
  formatClockHm(hh, mm, hm, sizeof(hm));
  int wx = 0, wy = 0, ww = 0, wh = 0;
  getClockWindowLogicalRect(land, wx, wy, ww, wh);
  canvas.fillRectColor(wx, wy, ww, wh, sticky_ui_theme::G0);
  if (!land) {
    canvas.drawCenteredTextColor(kFont156, 240, 222, hm, sticky_ui_theme::G3, false);
  } else {
    canvas.drawCenteredTextColor(kFont168, 538, 48, hm, sticky_ui_theme::G3, false);
  }
}

void renderDashboardFrame() {
  setCpuFrequencyMhz(240);
  if (!canvas.hasGray4()) canvas.enableGray4();

  struct tm locNow{};
  const uint32_t epNow = rtcNowEpoch(&locNow);
  const bool dueHourlyFull = (epNow > 0 && locNow.tm_min == 0 &&
                              rtcState.lastFullRefreshHour != static_cast<uint8_t>(locNow.tm_hour));
  const bool menuJustClosed = (wasSysMenuOpen && !sysMenu.open);
  const bool isPureClockPage = (!localSettingsOpen && !sysMenu.open && !memoRecordingActive &&
                                currentPage == 0 && rtcState.clockView == 0);
  const bool curPageModeB = (!localSettingsOpen && currentPage >= 1);
  const bool drawAsModeB = (!sysMenu.open && curPageModeB);
  const uint8_t scrubStep = (rtcState.clockScrubMin == 30u || rtcState.clockScrubMin == 60u) ? rtcState.clockScrubMin : 10u;
  const bool dueStepRollover =
      isPureClockPage && epNow > 0 && rtcState.clockGray4BaseActive &&
      ((static_cast<uint8_t>(locNow.tm_min) / scrubStep) != (rtcState.lastClockMin / scrubStep) ||
       static_cast<uint8_t>(locNow.tm_hour) != rtcState.lastClockHour);
  const bool scrubDue = isPureClockPage
                            ? (dueStepRollover || (rtcState.clockWindowPartialCnt >= scrubStep) || (rtcState.refreshCounter >= scrubStep))
                            : ((rtcState.refreshCounter >= 12) || (canvas.partialCount() >= 12));
  const bool leftModeB = (!sysMenu.open && rtcState.wasPageModeB && !curPageModeB);
  static uint8_t sLastSkyPhase = 255;
  bool skyPhaseChanged = false;
  if (isPureClockPage && epNow > 0 && rtcState.clockSceneMode != 2) {
    const auto curAstro = sticky_astro::computeAstro(static_cast<time_t>(epNow), locNow, rtcState.latDeg, rtcState.lonDeg);
    uint8_t curSkyPhase = 0;  // 0=Night, 1=Dawn, 2=Day, 3=Dusk
    if (std::abs(curAstro.nowMin - curAstro.sunriseMin) <= 35) curSkyPhase = 1;
    else if (std::abs(curAstro.nowMin - curAstro.sunsetMin) <= 35) curSkyPhase = 3;
    else if (curAstro.isDay) curSkyPhase = 2;
    if (sLastSkyPhase != 255 && sLastSkyPhase != curSkyPhase) {
      skyPhaseChanged = true;
      forceFullRefreshOnce = true;
    }
    sLastSkyPhase = curSkyPhase;
  }
  const bool rotMismatch = (rtcState.lastClockRot != rtcState.rotIdx);
  const bool stageBOnly = isPureClockPage && rtcState.clockGray4BaseActive && epNow > 0 &&
                          !forceFullRefreshOnce && !dueHourlyFull && !leftModeB &&
                          !scrubDue && !useHalfRefresh && !menuJustClosed &&
                          !skyPhaseChanged && !rotMismatch && rtcState.lastRenderedPage == 0;

  if (!stageBOnly) {
    canvas.clear(true);
    if (localSettingsOpen) {
      drawLocalSettingsPage();
    } else if (currentPage == 0) {
      drawClockPage(false);
    } else {
      drawStockPage(currentPage - 1);
    }
    if (sysMenu.open) {
      if (!wasSysMenuOpen && !menuBackupValid) {
        if (!menuBackupMsb) {
          menuBackupMsb = static_cast<uint8_t*>(
              heap_caps_malloc(kFrame1BitSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        }
        if (!menuBackupLsb) {
          menuBackupLsb = static_cast<uint8_t*>(
              heap_caps_malloc(kFrame1BitSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        }
        uint8_t* curMsb = display.getFrameBuffer();
        const uint8_t* curLsb = canvas.lsbBuffer();
        if (menuBackupMsb && curMsb) {
          memcpy(menuBackupMsb, curMsb, kFrame1BitSize);
          if (menuBackupLsb && curLsb) memcpy(menuBackupLsb, curLsb, kFrame1BitSize);
          menuBackupWasGray4 = rtcState.clockGray4BaseActive;
          menuBackupMin = (epNow > 0) ? locNow.tm_min : -1;
          menuBackupSyncMs = lastBleSyncMs;
          menuBackupValid = true;
        }
      }
      sticky_menu::MenuConfig cfg = makeOta0MenuCfg();
      sysMenu.drawOverlay(canvas, battery, cfg);
    }
  }
  ++refreshCounter;

  bool didPanelPush = true;
  const bool menuDataStale =
      ((epNow > 0 && menuBackupMin >= 0 && locNow.tm_min != menuBackupMin) ||
       (lastBleSyncMs != menuBackupSyncMs));
  if (menuJustClosed && menuBackupValid && menuBackupMsb && !menuDataStale && !forceFullRefreshOnce && !rotMismatch &&
      !localSettingsOpen && rtcState.lastRenderedPage == static_cast<int8_t>(currentPage)) {
    // Restore backed-up 4G/1B frame in PSRAM cleanly (present4G(false) preserves full 4-gray without black flash)
    uint8_t* curMsb = display.getFrameBuffer();
    uint8_t* curLsb = const_cast<uint8_t*>(canvas.lsbBuffer());
    if (curMsb) memcpy(curMsb, menuBackupMsb, kFrame1BitSize);
    if (curLsb && menuBackupLsb) memcpy(curLsb, menuBackupLsb, kFrame1BitSize);
    if (menuBackupWasGray4 || drawAsModeB) {
      canvas.present4G(false);
    } else {
      canvas.presentFastSmart(true);
    }
    rtcState.clockGray4BaseActive = menuBackupWasGray4;
    menuBackupValid = false;
  } else if (drawAsModeB && (forceFullRefreshOnce || !rtcState.wasPageModeB || menuJustClosed ||
                      rtcState.lastRenderedPage != static_cast<int8_t>(currentPage) || useHalfRefresh || scrubDue)) {
    const bool needFullClear = forceFullRefreshOnce || !rtcState.wasPageModeB || scrubDue ||
                               (rtcState.lastRenderedPage != static_cast<int8_t>(currentPage));
    canvas.present4G(needFullClear);
    rtcState.clockGray4BaseActive = false;
    forceFullRefreshOnce = false;
    useHalfRefresh = false;
    rtcState.refreshCounter = 0;
    refreshCounter = 0;
  } else if (isPureClockPage &&
             (forceFullRefreshOnce || dueHourlyFull || leftModeB || scrubDue || useHalfRefresh ||
              menuJustClosed || rotMismatch || rtcState.lastRenderedPage != 0 || !rtcState.clockGray4BaseActive)) {
    // Stage A: True 4-Grayscale Clock Base (Sky Arch + Nordic House + Forecast or Photo Watch) + 0xFF Baseline Sync
    if (rtcState.clockSceneMode == 2 && dueHourlyFull && !cachedPhotoList.empty()) {
      const bool shouldRot = (cachedPhotoCfg.rotateMode == 0 && lastPhotoRotateHour != static_cast<uint8_t>(locNow.tm_hour)) ||
                             (cachedPhotoCfg.rotateMode == 1 && lastPhotoRotateDay != static_cast<uint8_t>(locNow.tm_mday));
      if (shouldRot) {
        lastPhotoRotateHour = static_cast<uint8_t>(locNow.tm_hour);
        lastPhotoRotateDay = static_cast<uint8_t>(locNow.tm_mday);
        cachedPhotoCfg.photoIdx = static_cast<uint16_t>((cachedPhotoCfg.photoIdx + 1) % cachedPhotoList.size());
        rtcPhotoCfg = cachedPhotoCfg;
        rtcPhotoCfgValid = true;
        sticky_photo_clock::saveConfig(cachedPhotoCfg);
        cachedPhotoLoadedName.clear();
        drawClockPage(false);
      }
    }
    canvas.present4G(forceFullRefreshOnce || leftModeB || scrubDue || rotMismatch || rtcState.lastRenderedPage != 0);
    forceFullRefreshOnce = false;
    useHalfRefresh = false;
    rtcState.refreshCounter = 0;
    refreshCounter = 0;
    rtcState.clockWindowPartialCnt = 0;
    rtcState.clockGray4BaseActive = true;
    rtcState.lastClockRot = rtcState.rotIdx;
    if (epNow > 0) {
      rtcState.lastClockHour = static_cast<uint8_t>(locNow.tm_hour);
      rtcState.lastClockMin = static_cast<uint8_t>(locNow.tm_min);
      if (dueHourlyFull) rtcState.lastFullRefreshHour = static_cast<uint8_t>(locNow.tm_hour);
    }
  } else if (isPureClockPage && rtcState.clockGray4BaseActive && epNow > 0) {
    // Stage B: 1-bit Windowed Clock Digit Partial Update over 4-Grayscale Base (zero flash, zero 4G corruption)
    const uint8_t curH = static_cast<uint8_t>(locNow.tm_hour);
    const uint8_t curM = static_cast<uint8_t>(locNow.tm_min);
    if (curH == rtcState.lastClockHour && curM == rtcState.lastClockMin) {
      didPanelPush = false;
    } else {
      const bool land = canvas.isLandscape();
      int wx = 0, wy = 0, ww = 0, wh = 0;
      getClockWindowLogicalRect(land, wx, wy, ww, wh);
      // Narrow Stage B window to ONLY changed minute digit(s) when hour matches
      const auto& stageBPcCfg = (rtcPhotoCfgValid && rtcPhotoAlbumReady) ? rtcPhotoCfg : cachedPhotoCfg;
      if (rtcState.lastClockHour == curH &&
          (rtcState.clockSceneMode != 2 || stageBPcCfg.style == 1)) {
        const StickyFont* df = &kFont156;
        int dCx = 240;
        if (rtcState.clockSceneMode == 2 && (!cachedPhotoList.empty() || rtcPhotoAlbumReady)) {
          const auto lo = sticky_photo_clock::computeLayout(stageBPcCfg, land, canvas.width(), canvas.height());
          df = lo.largeFont ? &kFont120 : &kFont88;
          dCx = lo.cx;
        } else if (land) {
          df = &kFont168;
          dCx = 538;
        }
        const int totW = canvas.measureText(*df, "00:00");
        const int preColonW = canvas.measureText(*df, "00:");
        const int preTenW = canvas.measureText(*df, "00:0");
        const int startX = dCx - totW / 2;
        const bool sameTen = (rtcState.lastClockMin / 10) == (curM / 10);
        const int rawX0 = std::max(wx, startX + (sameTen ? preTenW : preColonW) - 4);
        const int rawX1 = std::min(wx + ww, startX + totW + 4);
        if (rawX1 > rawX0) {
          if (land) {
            wx = sticky_photo_clock::align8Down(rawX0);
            ww = std::min(canvas.width() - wx, sticky_photo_clock::align8Up(rawX1) - wx);
          } else {
            wx = rawX0;
            ww = rawX1 - rawX0;
          }
        }
      }
      uint8_t* prevBuf = static_cast<uint8_t*>(
          heap_caps_malloc(kFrame1BitSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
      if (!prevBuf) prevBuf = static_cast<uint8_t*>(malloc(kFrame1BitSize));
      if (prevBuf) {
        uint8_t* fbNow = display.getFrameBuffer();
        canvas.clear(true);
        drawClockDigitsIntoActiveBuffer(land, rtcState.lastClockHour, rtcState.lastClockMin);
        memcpy(prevBuf, fbNow, kFrame1BitSize);
        // Now draw current clock digits into white canvas and run 1-bit windowed partial update
        canvas.clear(true);
        drawClockDigitsIntoActiveBuffer(land, curH, curM);
        canvas.presentWindowOnGray4Base(wx, wy, ww, wh, prevBuf);
        free(prevBuf);
        rtcState.lastClockHour = curH;
        rtcState.lastClockMin = curM;
        ++rtcState.clockWindowPartialCnt;
        ++rtcState.refreshCounter;
      } else {
        canvas.present4G();
        rtcState.lastClockHour = curH;
        rtcState.lastClockMin = curM;
        rtcState.clockWindowPartialCnt = 0;
      }
    }
  } else if (!sysMenu.open && !memoRecordingActive && !curPageModeB &&
             (forceFullRefreshOnce || dueHourlyFull || leftModeB || scrubDue || useHalfRefresh)) {
    canvas.presentFullBW();
    rtcState.clockGray4BaseActive = false;
    forceFullRefreshOnce = false;
    useHalfRefresh = false;
    rtcState.refreshCounter = 0;
    refreshCounter = 0;
    if (epNow > 0 && dueHourlyFull) rtcState.lastFullRefreshHour = static_cast<uint8_t>(locNow.tm_hour);
  } else {
    rtcState.clockGray4BaseActive = false;
    didPanelPush = canvas.presentFastSmart(true);
    if (didPanelPush) {
      ++rtcState.refreshCounter;
    }
  }
  rtcState.epdMsTotal += canvas.consumeEpdMs();
  rtcState.epdWindowCnt += canvas.consumeEpdWindowCnt();
  rtcState.epdFullCnt += canvas.consumeEpdFullCnt();
  rtcState.epdSkipCnt += canvas.consumeEpdSkipCnt();
  if (!sysMenu.open) rtcState.wasPageModeB = curPageModeB;
  rtcState.lastRenderedPage = static_cast<int8_t>(currentPage);
  if (!sysMenu.open) menuBackupValid = false;
  wasSysMenuOpen = sysMenu.open;
  sticky_prefs::setGlassOwner(0u);
  if (didPanelPush && !sysMenu.open) frameCacheDirty = true;
  dirtyScreen = false;
  if (timerBleOnlyMode || (millis() - lastActivityMs) >= 10000UL) {
    setCpuFrequencyMhz(80);
  } else {
    setCpuFrequencyMhz(160);
  }
}

void publishTelemetry() {
  if (!txChar || !bleConnected) return;
  uint16_t pct = 0;
  battery.readPercentageChecked(pct);
  const uint16_t mv = battery.readMillivolts();
  const bool chg = battery.isCharging();
  readBq27220Extras(rtcState.lastCurMa, rtcState.lastRemMah);
  const float t = rtcState.cachedTempC;
  const float h = rtcState.cachedHumPct;
  const bool hasEnv = (!isnan(t) && !isnan(h));

  char buf[240];
  if (hasEnv) {
    snprintf(buf, sizeof(buf),
             "{\"bat\":%u,\"chg\":%s,\"usb\":%d,\"mv\":%u,\"ma\":%d,\"mah\":%u,"
             "\"temp\":%.1f,\"hum\":%.0f,\"page\":%d,"
             "\"wt\":%lu,\"wb\":%lu,\"wi\":%lu,\"aw\":%lu,\"em\":%lu,\"ew\":%lu,\"ef\":%lu,\"es\":%lu}",
             pct, chg ? "true" : "false", cachedUsbAttached ? 1 : 0, mv,
             static_cast<int>(rtcState.lastCurMa), static_cast<unsigned>(rtcState.lastRemMah),
             t, h, currentPage,
             static_cast<unsigned long>(rtcState.wakeTimerCnt),
             static_cast<unsigned long>(rtcState.wakeBtnCnt),
             static_cast<unsigned long>(rtcState.wakeImuCnt),
             static_cast<unsigned long>(rtcState.awakeMsTotal),
             static_cast<unsigned long>(rtcState.epdMsTotal),
             static_cast<unsigned long>(rtcState.epdWindowCnt),
             static_cast<unsigned long>(rtcState.epdFullCnt),
             static_cast<unsigned long>(rtcState.epdSkipCnt));
  } else {
    snprintf(buf, sizeof(buf),
             "{\"bat\":%u,\"chg\":%s,\"usb\":%d,\"mv\":%u,\"ma\":%d,\"mah\":%u,"
             "\"page\":%d,"
             "\"wt\":%lu,\"wb\":%lu,\"wi\":%lu,\"aw\":%lu,\"em\":%lu,\"ew\":%lu,\"ef\":%lu,\"es\":%lu}",
             pct, chg ? "true" : "false", cachedUsbAttached ? 1 : 0, mv,
             static_cast<int>(rtcState.lastCurMa), static_cast<unsigned>(rtcState.lastRemMah),
             currentPage,
             static_cast<unsigned long>(rtcState.wakeTimerCnt),
             static_cast<unsigned long>(rtcState.wakeBtnCnt),
             static_cast<unsigned long>(rtcState.wakeImuCnt),
             static_cast<unsigned long>(rtcState.awakeMsTotal),
             static_cast<unsigned long>(rtcState.epdMsTotal),
             static_cast<unsigned long>(rtcState.epdWindowCnt),
             static_cast<unsigned long>(rtcState.epdFullCnt),
             static_cast<unsigned long>(rtcState.epdSkipCnt));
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
    sticky_menu::MenuConfig cfg = makeOta0MenuCfg();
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
      const size_t maxStage = sticky_sleep_image::kGray4Bytes;
      uint8_t* stage = static_cast<uint8_t*>(
          heap_caps_malloc(maxStage, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
      if (!stage) stage = static_cast<uint8_t*>(malloc(maxStage));
      if (stage) {
        size_t decodedLen = 0;
        if ((hdr.flags & 0x04) && hdr.len > 0) {
          const size_t outSz = tinfl_decompress_mem_to_mem(
              stage, maxStage, rxPayloadBuf, hdr.len, TINFL_FLAG_PARSE_ZLIB_HEADER);
          if (outSz == kFrame1BitSize || outSz == sticky_sleep_image::kGray4Bytes) decodedLen = outSz;
        } else if (hdr.len == kFrame1BitSize || hdr.len == sticky_sleep_image::kGray4Bytes) {
          memcpy(stage, rxPayloadBuf, hdr.len);
          decodedLen = hdr.len;
        }
        if (decodedLen > 0) {
          const uint16_t originFlag =
              sticky_board::isSdCardDetectLow() ? sticky_sleep_image::kFlagOriginSd : 0u;
          if (sticky_sleep_image::saveToFlashEx(stage, decodedLen, originFlag)) {
            statusCode = 0;
            rtcState.sleepMode = 1;
            sticky_prefs::setSleepMode(sticky_prefs::SleepMode::CustomImage);
            syncOta0PrefsToSd();
          }
          if (sticky_board::isSdCardDetectLow()) {
            sticky_sd_bridge::writeBinaryExact(sticky_sleep_image::kSdSleepBinPath, stage, decodedLen);
          }
          if ((hdr.flags & 0x08) && displayInited) {
            uint8_t* fb = display.getFrameBuffer();
            if (fb) {
              if (decodedLen == sticky_sleep_image::kGray4Bytes && canvas.hasGray4()) {
                uint8_t* lsb = const_cast<uint8_t*>(canvas.lsbBuffer());
                memcpy(lsb, stage, kFrame1BitSize);
                memcpy(fb, stage + kFrame1BitSize, kFrame1BitSize);
                display.displayGrayscaleBase(freeink::GrayscaleMode::Absolute,
                                             freeink::FreeInkDisplay::HALF_REFRESH, false);
                display.copyGrayscaleLsbBuffers(lsb);
                display.copyGrayscaleMsbBuffers(fb);
                display.displayGrayBuffer(false, nullptr, true);
              } else {
                memcpy(fb, stage, kFrame1BitSize);
                display.displayBuffer(freeink::FreeInkDisplay::FULL_REFRESH);
              }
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
      rtcState.sleepMode = 0;
      sticky_prefs::setSleepMode(sticky_prefs::SleepMode::Calendar);
      syncOta0PrefsToSd();
      sendUsbEvent(EVT_ACK, clearedFlash ? 0 : 1, hdr.cmd, 0);
      continue;
    }

    if (hdr.cmd == CMD_SYNC_JSON) {
      if (hdr.len > 0 && rxPayloadBuf) {
        processBlePacket(std::string(reinterpret_cast<const char*>(rxPayloadBuf), hdr.len));
        dirtyScreen = true;
        sendUsbEvent(EVT_ACK, 0, hdr.cmd, 0);
      } else {
        sendUsbEvent(EVT_ACK, 1, hdr.cmd, 0);
      }
      continue;
    }

    if (hdr.cmd == CMD_GET_STOCKS) {
      std::string out;
      buildActiveStocksJson(out);
      const uint32_t jlen = static_cast<uint32_t>(out.size());
      Serial.write(reinterpret_cast<const uint8_t*>("JSN1"), 4);
      Serial.write(reinterpret_cast<const uint8_t*>(&jlen), 4);
      Serial.write(reinterpret_cast<const uint8_t*>(out.data()), out.size());
      sendUsbEvent(EVT_ACK, 0, hdr.cmd, 0);
      continue;
    }

    if (hdr.cmd == CMD_GET_CONFIG) {
      JsonDocument doc;
      doc["t"] = "config";
      doc["lang"] = sticky_i18n::isEn() ? "en-US" : "zh-TW";
      doc["sleep_mode"] = (rtcState.sleepMode == 1) ? "image" : "calendar";
      doc["clock_scene"] = rtcState.clockSceneMode;
      doc["carousel_mode"] = rtcState.carouselMode;
      doc["day_include_clock"] = rtcState.dayIncludeClock;
      doc["default_page"] = rtcState.defaultPage;
      doc["power_profile"] = sticky_prefs::powerProfileCode(
          static_cast<sticky_prefs::PowerProfile>(rtcState.powerProfile));
      doc["rot_mode"] = rtcState.rotMode;
      doc["buzzer_enabled"] = rtcState.buzzerEnabled;
      doc["quiet_enabled"] = rtcState.quietEnabled;
      doc["quiet_start_hour"] = rtcState.quietStartHour;
      doc["quiet_end_hour"] = rtcState.quietEndHour;
      doc["imu_tap_wake"] = rtcState.imuTapWake;
      doc["use_12h"] = rtcState.use12h;
      doc["temp_unit_f"] = rtcState.tempUnitF;
      doc["thermal_comp_c"] = rtcState.thermalCompC;
      doc["face_down_sleep"] = rtcState.faceDownSleep;
      doc["clock_scrub_min"] = rtcState.clockScrubMin;
      doc["low_bat_pct"] = rtcState.lowBatCutoffPct;
      doc["lat"] = rtcState.latDeg;
      doc["lon"] = rtcState.lonDeg;
      doc["rotate_sec"] = rtcState.rotateSec;
      doc["fast_switch"] = rtcState.fastSwitch;
      doc["sd_present"] = sticky_board::isSdCardDetectLow();
      ensurePhotoClockState(false);
      doc["photo_count"] = static_cast<uint32_t>(cachedPhotoList.size());
      std::string out;
      serializeJson(doc, out);
      const uint32_t jlen = static_cast<uint32_t>(out.size());
      Serial.write(reinterpret_cast<const uint8_t*>("JSN1"), 4);
      Serial.write(reinterpret_cast<const uint8_t*>(&jlen), 4);
      Serial.write(reinterpret_cast<const uint8_t*>(out.data()), out.size());
      sendUsbEvent(EVT_ACK, 0, hdr.cmd, 0);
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
        sticky_menu::MenuConfig cfg = makeOta0MenuCfg();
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
          sticky_menu::MenuConfig cfg = makeOta0MenuCfg();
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
          sticky_menu::MenuConfig cfg = makeOta0MenuCfg();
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
    seedRetainedFrameIfOwned();
  }
  if (!interactiveInited) {
    input.begin();
    if (!envInited) {
      envSensor.begin();
      envInited = true;
    }
    refreshEnvCacheIfDue(true);
    buzzer.begin();
    if (shouldPollImuRotation()) {
#if SOC_I2C_NUM > 1
      imuOrientationReady = sticky_imu::beginOrientationMode(Wire1);
#else
      imuOrientationReady = sticky_imu::beginOrientationMode(Wire);
#endif
    }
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
      // Contract: waking from sleep via OK only lights screen; next short OK records
      dirtyScreen = true;
      renderDashboardFrame();
      saveRtcState();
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
  setCpuFrequencyMhz(240);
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
    initRtcStateDefaults(kRtcMagic);
    sticky_time::bootInitTimezone(STICKY_TIMEZONE, rtcState.posixTz, sizeof(rtcState.posixTz));
  } else {
    sticky_time::bootInitTimezone(rtcState.posixTz[0] ? rtcState.posixTz : STICKY_TIMEZONE,
                                  rtcState.posixTz, sizeof(rtcState.posixTz));
  }
  canvas.setRotation(rtcState.rotIdx);
  const auto bootIntent = sticky_multiboot::consumeBootIntent();
#if SOC_I2C_NUM > 1
  sticky_time::syncSystemClockFromPcf8563(Wire1);
#else
  sticky_time::syncSystemClockFromPcf8563(Wire);
#endif

  // Style-2 Calendar sleep midnight refresh (~2.5s active window, no Wi-Fi/BLE/Touch/SD)
  if (!cachedUsbAttached && wakeCause == ESP_SLEEP_WAKEUP_TIMER &&
      sticky_prefs::isSleepCalendarActive()) {
    struct tm loc{};
    uint32_t nowEp = 0;
#if SOC_I2C_NUM > 1
    const bool hasTm = sticky_sleep_calendar::readCurrentLocalTm(Wire1, loc, &nowEp);
#else
    const bool hasTm = sticky_sleep_calendar::readCurrentLocalTm(Wire, loc, &nowEp);
#endif
    if (hasTm && loc.tm_hour == 23 && loc.tm_min >= 45) {
      const uint64_t fixUs = sticky_sleep_calendar::computeSleepUsToNextMidnight(nowEp);
      freeink::PowerManager::powerDownRailsForSleep();
      sticky_multiboot::enterSafeDeepSleep(sticky_multiboot::kWakeMaskOkOnly, fixUs);
    }
    display.begin();
    displayInited = true;
    canvas.enableGray4();
    uint8_t* fb = display.getFrameBuffer();
    if (fb) {
      uint8_t* lsb = const_cast<uint8_t*>(canvas.lsbBuffer());
      sticky_sleep_calendar::renderStyle2CalendarGray4(fb, lsb, hasTm ? &loc : nullptr);
      if (canvas.hasGray4()) {
        display.displayGrayscaleBase(freeink::GrayscaleMode::Absolute,
                                     freeink::FreeInkDisplay::HALF_REFRESH, false);
        display.copyGrayscaleLsbBuffers(lsb);
        display.copyGrayscaleMsbBuffers(fb);
        display.displayGrayBuffer(false, nullptr, true);
      } else {
        display.displayBuffer(freeink::FreeInkDisplay::FULL_REFRESH);
      }
      sticky_prefs::setGlassOwner(0u);
      sticky_frame_cache::saveLastFrame(fb, kFrame1BitSize);
    }
    display.deepSleep();
    freeink::PowerManager::powerDownRailsForSleep();
    sticky_multiboot::enterSafeDeepSleep(sticky_multiboot::kWakeMaskOkOnly,
                                         sticky_sleep_calendar::computeSleepUsToNextMidnight(nowEp));
  }
  if (wakeCause != ESP_SLEEP_WAKEUP_TIMER) {
    sticky_prefs::setSleepCalendarActive(false);
  }

  currentPage = std::max(0, std::min(3, rtcState.currentPage));
  lastRenderedMinute = rtcState.lastRenderedMinute;
  refreshCounter = rtcState.refreshCounter;

  // Fast battery-saving timer wake path: no Touch/SD power-on, skip NimBLE on intermediate clock ticks
  if (!cachedUsbAttached && wakeCause == ESP_SLEEP_WAKEUP_TIMER) {
    rtcState.wakeSeq++;
    rtcState.wakeTimerCnt++;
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
      seedRetainedFrameIfOwned();
      useHalfRefresh = false;
      rtcState.nightSaverShown = false;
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

  // Fast idle-return sleep path from ota_1: paint dashboard once and sleep immediately
  if (!cachedUsbAttached && bootIntent == sticky_multiboot::BootIntent::IdleReturnSleep) {
    loadPersistedData();
    updateRtcStrings();
    display.begin();
    displayInited = true;
    useHalfRefresh = false;
    renderDashboardFrame();
    enterBoardDeepSleep(false);
  }

  // Interactive boot (cold boot, slot switch, EXT1 button/IMU wake, or USB Dock Mode)
  bool wokeByOkShortCandidate = false;
  if (wakeCause == ESP_SLEEP_WAKEUP_EXT1) {
    const uint64_t extMask = esp_sleep_get_ext1_wakeup_status();
    if (extMask & (1ULL << sticky_board::kPinBtnUp)) {
      currentPage = (currentPage + 3) % 4;
      rtcState.wakeBtnCnt++;
    } else if (extMask & (1ULL << sticky_board::kPinBtnDown)) {
      currentPage = (currentPage + 1) % 4;
      rtcState.wakeBtnCnt++;
    } else if (extMask & sticky_multiboot::kWakeMaskImuInt) {
      currentPage = (currentPage + 1) % 4;
      rtcState.wakeImuCnt++;
    } else if (extMask & (1ULL << sticky_board::kPinBtnOk)) {
      wokeByOkShortCandidate = true;
      rtcState.wakeBtnCnt++;
    } else {
      rtcState.wakeBtnCnt++;
    }
    rtcState.wakeSeq = 0;
  }

  loadPersistedData();
  if (wakeCause != ESP_SLEEP_WAKEUP_EXT1 || !rtcState.prefsLoaded) {
    loadSdCardSharedState();
  }
  initInteractivePeripherals();
  updateRtcStrings();

  // Cold boot / fresh flash brand splash (skipped on timer & EXT1 wakes for instant response)
  if (wakeCause == ESP_SLEEP_WAKEUP_UNDEFINED && bootIntent == sticky_multiboot::BootIntent::Normal && displayInited) {
    canvas.clear(true);
    const int cw = canvas.width();
    const int ch = canvas.height();
    const int logoCy = (ch >= 600) ? (ch / 2 - 52) : (ch / 2 - 34);
    sticky_brand_logo::drawCentered(canvas, cw / 2, logoCy);
    const int titleY = logoCy + (sticky_brand_logo::kHeight / 2) + 26;
    canvas.drawCenteredText(kFont26, cw / 2, titleY, "reTerminal Sticky v2.9", true);
    canvas.drawCenteredText(
        kFont20, cw / 2, titleY + 36,
        sticky_i18n::isEn() ? "Tri-Boot E-Paper Dashboard" : "三系統雙模電子紙終端", true);
    display.displayBuffer(freeink::FreeInkDisplay::HALF_REFRESH);
    delay(650);
  }

  // If woken from deep sleep by a brief OK tap (<600ms already released), honor Fast-PTT optional or wake view:
  // Keep OK wake safe: show current board immediately; a subsequent short OK triggers zero-refresh Fast-PTT.
  (void)wokeByOkShortCandidate;

  if (bootIntent == sticky_multiboot::BootIntent::OpenWebStudio) {
    pendingWebStudioStart = true;
  }

  // Paint first frame BEFORE starting NimBLE so Time-to-First-Frame is minimized!
  const unsigned long now = millis();
  lastActivityMs = now;
  lastUsbPollMs = now;
  lastMarketCheckMs = now;
  lastCarouselMs = now;
  lastImuPollMs = now;
  dirtyScreen = true;
  renderDashboardFrame();
  const unsigned long firstFrameMs = millis();

  setupBle();
  if (cachedUsbAttached) {
    ensureUsbBuffers();
  }
  publishTelemetry();
  Serial.printf("[OTA0] ready ms=%lu frame_ms=%lu usb=%d rot=%u flip=%d\n", millis(), firstFrameMs,
                cachedUsbAttached ? 1 : 0, static_cast<unsigned>(rtcState.rotMode),
                rtcState.flip180 ? 1 : 0);
}

void loop() {
  processSerialFrames();

  if (blePasskeyDirty.exchange(false, std::memory_order_relaxed)) {
    const uint32_t pin = bleActivePasskey.load(std::memory_order_relaxed);
    if (pin > 0 && displayInited) {
      char pinMsg[96];
      snprintf(pinMsg, sizeof(pinMsg),
               sticky_i18n::isEn() ? "BLE Pairing PIN:\n\n%06lu\n\nEnter on your phone/PC"
                                   : "藍芽加密配對密碼：\n\n%06lu\n\n請於手機或電腦輸入",
               static_cast<unsigned long>(pin));
      drawMemoOverlayCard(sticky_i18n::isEn() ? "BLE Security" : "藍芽安全配對", pinMsg);
      beepShort(2000, 45);
    } else {
      forceFullRefreshOnce = true;
      dirtyScreen = true;
    }
  }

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

    const bool pairingActive = (bleActivePasskey.load(std::memory_order_relaxed) > 0);
    const unsigned long connLimitMs = pairingActive ? 30000UL : kBleConnectedMaxMs;
    const bool syncFinished =
        gotBleSyncDone ||
        (lastBleSyncMs > 0 && !bleConnected && (nowMs - lastBleSyncMs) >= kBlePostSyncLingerMs) ||
        (lastBleSyncMs > 0 && bleConnected && (nowMs - lastBleSyncMs) >= 15000UL) ||
        (!bleConnected && !pairingActive && nowMs >= kBleTimerWindowMs) ||
        (bleConnected && (nowMs - bleConnectMs) >= connLimitMs);

    if (syncFinished) {
      if (lastBleSyncMs == 0 && !gotBleSyncDone && shouldAutoBurstWifiSync()) {
        performBurstWifiSync(false, false);
      }
      if (dirtyScreen) {
        if (currentPage == 0) refreshEnvCacheIfDue(false);
        if (!displayInited) {
          display.begin();
          displayInited = true;
          seedRetainedFrameIfOwned();
        }
        useHalfRefresh = false;
        rtcState.nightSaverShown = false;
        renderDashboardFrame();
      }
      enterBoardDeepSleep(false);
    }
    delay(20);
    return;
  }

  input.update();
  const unsigned long nowMs = millis();

  const bool rawUp = input.wasPressed(InputManager::BTN_UP);
  const bool rawDown = input.wasPressed(InputManager::BTN_DOWN);
  const bool swapButtons = (rtcState.rotIdx == 1 || rtcState.rotIdx == 2);
  const bool upPressed = swapButtons ? rawDown : rawUp;
  const bool downPressed = swapButtons ? rawUp : rawDown;
  const auto okEvt = okTracker.update(digitalRead(sticky_board::kPinBtnOk) == LOW, nowMs);

  // Unified 2-stage GPIO4 auditory + visual partial-refresh feedback (for silent/night mode)
  auto showHoldHintPill = [&](const char* zhText, const char* enText) {
    if (!displayInited || runMode != RunMode::BleDashboard) return;
    const int cw = canvas.width();
    const int pillW = 240;
    const int pillH = 36;
    const int px = sticky_ui_theme::align4((cw - pillW) / 2);
    const int py = 8;
    canvas.fillRoundRectColor(px - 4, py - 4, pillW + 8, pillH + 8, 14, sticky_ui_theme::G0);
    canvas.fillRoundRectColor(px, py, pillW, pillH, 12, sticky_ui_theme::G3);
    canvas.drawCenteredTextColor(kFont20, cw / 2, py + 8,
                                 sticky_i18n::isEn() ? enText : zhText,
                                 sticky_ui_theme::G0, false);
    display.displayBuffer(freeink::FreeInkDisplay::FAST_REFRESH);
  };
  bool okMenuInstant = false;
  if (okEvt == sticky_multiboot::OkHoldEvent::MenuBeep800) {
    lastActivityMs = nowMs;
    setCpuFrequencyMhz(240);
    beepShort(2000, 20);
    okMenuInstant = true;
  } else if (okEvt == sticky_multiboot::OkHoldEvent::SleepWarn3000) {
    lastActivityMs = nowMs;
    sleepWarnPillShown = true;
    showHoldHintPill("[ ☾ 繼續按住休眠 ]", "[ Hold to Sleep ]");
    for (int i = 0; i < 3; ++i) {
      beepShort(2400, 35);
      delay(65);
    }
  } else if (okEvt == sticky_multiboot::OkHoldEvent::SleepCommit4200) {
    sleepWarnPillShown = false;
    closeLocalSettings();
    sysMenu.open = false;
    const auto& tr = sticky_i18n::trBundle();
    sticky_menu::SystemMenu::drawTransitionBox(
        display, canvas, tr.msg_entering_sleep, tr.msg_release_wake_ok);
    enterBoardDeepSleep(true);
  }

  const bool okShort = (okEvt == sticky_multiboot::OkHoldEvent::ShortRelease);
  const bool okMenuToggle = okMenuInstant;
  if (sleepWarnPillShown && digitalRead(sticky_board::kPinBtnOk) == HIGH) {
    sleepWarnPillShown = false;
    useHalfRefresh = true;
    dirtyScreen = true;
  }

  bool hasSwipeLeft = false;
  bool hasSwipeRight = false;
  float nx0 = 0, ny0 = 0, nx1 = 0, ny1 = 0;
  if (runMode == RunMode::BleDashboard && input.wasSwipe(nx0, ny0, nx1, ny1)) {
    int px0 = 0, py0 = 0, px1 = 0, py1 = 0;
    sticky_gfx::panelNormToLogical(nx0, ny0, px0, py0, canvas.rotation());
    sticky_gfx::panelNormToLogical(nx1, ny1, px1, py1, canvas.rotation());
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
    sticky_gfx::panelNormToLogical(tnx, tny, tapX, tapY, canvas.rotation());
  }

  if (upPressed || downPressed || okShort || okMenuToggle || hasSwipeLeft || hasSwipeRight || hasTap) {
    setCpuFrequencyMhz(240);
    lastActivityMs = nowMs;
    rtcState.nightSaverShown = false;
    if (runMode == RunMode::UsbDisplay) wakeUsbFullSpeed();
  }

  // ===== USB Secondary Display Mode Input & Lifecycle =====
  if (runMode == RunMode::UsbDisplay) {
    if (okMenuToggle) {
      sysMenu.toggle(0);
      repaintMenuOverUsbFrame();
    } else if (sysMenu.open) {
      sticky_menu::MenuConfig cfg = makeOta0MenuCfg();
      if (sysMenu.handleInput(input, display, canvas, cfg, okShort, upPressed, downPressed, hasTap, tapX, tapY)) {
        repaintMenuOverUsbFrame();
      }
    } else if (hasTap && (!hasHostFrame ? (tapX >= canvas.width() - 105 && tapY <= 95) : checkTripleCornerTap(tapX, tapY))) {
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

  if (pendingWebStudioStart) {
    pendingWebStudioStart = false;
    sysMenu.open = false;
    stopBleIfActive();
    sticky_sd_bridge::Ota0Preferences curCfg;
    sticky_sd_bridge::loadOta0Preferences(curCfg);
    curCfg.rotateSec = rtcState.rotateSec;
    curCfg.quietStartHour = rtcState.quietStartHour;
    curCfg.quietEndHour = rtcState.quietEndHour;
    curCfg.clockQuietPause = rtcState.clockQuietPause;
    curCfg.prefsRev = rtcState.prefsRev;
    curCfg.sleepMode = rtcState.sleepMode;
    curCfg.clockView = rtcState.clockView;
    curCfg.clockSceneMode = rtcState.clockSceneMode;
    curCfg.defaultPage = rtcState.defaultPage;
    curCfg.carouselMode = rtcState.carouselMode;
    curCfg.use12h = rtcState.use12h;
    curCfg.tempUnitF = rtcState.tempUnitF;
    curCfg.thermalCompC = rtcState.thermalCompC;
    curCfg.faceDownSleep = rtcState.faceDownSleep;
    curCfg.clockScrubMin = rtcState.clockScrubMin;
    curCfg.lowBatCutoffPct = rtcState.lowBatCutoffPct;
    curCfg.dayIncludeClock = rtcState.dayIncludeClock;
    curCfg.powerProfile = rtcState.powerProfile;
    curCfg.flip180 = rtcState.flip180;
    curCfg.rotMode = rtcState.rotMode;
    curCfg.activeRot = rtcState.rotIdx;
    curCfg.quietEnabled = rtcState.quietEnabled;
    curCfg.buzzerEnabled = rtcState.buzzerEnabled;
    curCfg.fastSwitch = rtcState.fastSwitch;
    curCfg.vadAutoStop = rtcState.vadAutoStop;
    curCfg.latDeg = rtcState.latDeg;
    curCfg.lonDeg = rtcState.lonDeg;
    curCfg.imuTapWake = rtcState.imuTapWake;
    curCfg.apHidden = sticky_prefs::getApHidden();
    sticky_prefs::getApSsid(curCfg.apSsid, sizeof(curCfg.apSsid));
    sticky_prefs::getApPassword(curCfg.apPassword, sizeof(curCfg.apPassword));
    sticky_prefs::getNoteUrl(curCfg.noteUrl, sizeof(curCfg.noteUrl));
    sticky_prefs::getSyncUrl(curCfg.bleSyncUrl, sizeof(curCfg.bleSyncUrl));
    sticky_prefs::getNoteToken(curCfg.noteToken, sizeof(curCfg.noteToken));
    sticky_web_studio::Callbacks studioCb{
        &connectWifiForBurstSync,
        &shutdownWifi,
        [](int* rem) { return flushQueuedVoiceNotes(rem, 10); },
        [](const sticky_sd_bridge::Ota0Preferences& cfg) {
          rtcState.rotateSec = cfg.rotateSec;
          rtcState.quietStartHour = cfg.quietStartHour;
          rtcState.quietEndHour = cfg.quietEndHour;
          rtcState.clockQuietPause = cfg.clockQuietPause;
          rtcState.prefsRev = cfg.prefsRev;
          rtcState.imuTapWake = cfg.imuTapWake;
          rtcState.sleepMode = cfg.sleepMode;
          rtcState.clockView = cfg.clockView;
          rtcState.dayIncludeClock = cfg.dayIncludeClock;
          rtcState.powerProfile = cfg.powerProfile;
          rtcState.rotMode = cfg.rotMode;
          rtcState.quietEnabled = cfg.quietEnabled;
          rtcState.buzzerEnabled = cfg.buzzerEnabled;
          rtcState.fastSwitch = cfg.fastSwitch;
          rtcState.vadAutoStop = cfg.vadAutoStop;
          if (cfg.rotMode >= 2 && cfg.rotMode <= 5) {
            applyRotationIndex(static_cast<uint8_t>(cfg.rotMode - 2));
          } else if (cfg.rotMode == 1 && (rtcState.rotIdx & 1u) != 0) {
            applyRotationIndex(0u);
          }
          if (shouldPollImuRotation() && !imuOrientationReady) {
#if SOC_I2C_NUM > 1
            imuOrientationReady = sticky_imu::beginOrientationMode(Wire1);
#else
            imuOrientationReady = sticky_imu::beginOrientationMode(Wire);
#endif
          }
          if (!sticky_time::isPlaceholderOrEmpty(cfg.locale)) {
            sticky_i18n::setActiveLocale(sticky_i18n::parseLocale(cfg.locale), true);
          }
          saveRtcState();
        },
        &beepShort,
        [](std::string& outJson) {
          JsonDocument doc;
          JsonArray arr = doc["pages"].to<JsonArray>();
          for (int p = 0; p < 3; ++p) {
            JsonObject pg = arr.add<JsonObject>();
            pg["p"] = p + 1;
            pg["title"] = stockPages[p].title;
            pg["note"] = stockPages[p].subtitle;
            JsonArray items = pg["items"].to<JsonArray>();
            for (int i = 0; i < 4; ++i) {
              JsonObject it = items.add<JsonObject>();
              it["c"] = stockPages[p].items[i].code;
              it["n"] = stockPages[p].items[i].name;
            }
          }
          serializeJson(doc, outJson);
        },
        [](const std::string& inJson) -> bool {
          JsonDocument doc;
          if (deserializeJson(doc, inJson) != DeserializationError::Ok || !doc["pages"].is<JsonArrayConst>()) {
            return false;
          }
          for (JsonObjectConst pg : doc["pages"].as<JsonArrayConst>()) {
            if (applyStockPageJson(pg)) {
              const int p = pg["p"] | 0;
              if (p >= 1 && p <= 3) {
                char key[8];
                snprintf(key, sizeof(key), "sp%d", p);
                std::string pgStr;
                serializeJson(pg, pgStr);
                saveJsonString(key, pgStr);
              }
            }
          }
          sticky_sd_bridge::writeTextFile("/sticky/stocks_override.json", inJson.c_str(), inJson.size());
          dirtyScreen = true;
          return true;
        },
        []() {
          rtcState.magic = 0;
          rtcPhotoCfgValid = false;
          rtcPhotoAlbumReady = false;
          Preferences p;
          if (p.begin("sticky", false)) {
            p.clear();
            p.end();
          }
          if (p.begin("sticky_ble", false)) {
            p.clear();
            p.end();
          }
          sticky_sd_bridge::removeFileIfExists("/sticky/stocks_override.json");
        },
    };
    webStudio.start(display, canvas, curCfg, studioCb);
    return;
  }

  if (webStudio.active) {
    if (!webStudio.tick(display, canvas, input, okShort, upPressed, downPressed, hasTap, tapX, tapY)) {
      photoCfgLoaded = false;
      cachedPhotoList.clear();
      cachedPhotoLoadedName.clear();
      forceFullRefreshOnce = true;
      reloadMemosFromSd();
      setupBle();
      dirtyScreen = true;
      renderDashboardFrame();
    }
    delay(20);
    return;
  }

  // ===== BLE Dashboard Mode Input & Lifecycle =====
  const int cw = canvas.width();
  const bool land = canvas.isLandscape();
  if (okMenuToggle) {
    closeLocalSettings();
    memoDeleteConfirmOpen = false;
    sysMenu.toggle(0);
    dirtyScreen = true;
  } else if (sysMenu.open) {
    sticky_menu::MenuConfig cfg = makeOta0MenuCfg();
    if (sysMenu.handleInput(input, display, canvas, cfg, okShort, upPressed, downPressed, hasTap, tapX, tapY)) {
      dirtyScreen = true;
    }
  } else if (localSettingsOpen) {
    handleLocalSettingsInput(okShort, upPressed, downPressed, hasSwipeLeft, hasSwipeRight, hasTap, tapX, tapY);
  } else if (memoDeleteConfirmOpen) {
    const int dx = (cw - 392) / 2;
    const int dy = land ? 120 : 270;
    const bool confirmDel = okShort || (hasTap && tapX >= dx + 16 && tapX <= dx + 190 &&
                                        tapY >= dy + 136 && tapY <= dy + 206);
    const bool cancelDel = upPressed || downPressed || (hasTap && !confirmDel);
    if (confirmDel && cachedMemoIdx < static_cast<int>(cachedMemos.size())) {
      const std::string targetId = cachedMemos[static_cast<size_t>(cachedMemoIdx)].id;
      const bool wasPending = !cachedMemos[static_cast<size_t>(cachedMemoIdx)].uploaded;
      sticky_sd_bridge::ScopedSdMount sdDel;
      if (sdDel.ok()) {
        sticky_sd_bridge::deleteMemoOnSd(targetId.c_str());
        if (wasPending) cachedQueuedCount = sticky_sd_bridge::countQueuedWavs();
      }
      cachedMemos.erase(cachedMemos.begin() + cachedMemoIdx);
      if (cachedMemoIdx >= static_cast<int>(cachedMemos.size()) && cachedMemoIdx > 0) {
        cachedMemoIdx = static_cast<int>(cachedMemos.size()) - 1;
      }
      snprintf(statusHeaderLine, sizeof(statusHeaderLine), "%s", sticky_i18n::trBundle().msg_memo_deleted);
      beepShort(1500, 40);
      memoDeleteConfirmOpen = false;
      dirtyScreen = true;
    } else if (cancelDel) {
      memoDeleteConfirmOpen = false;
      beepShort(1200, 20);
      dirtyScreen = true;
    }
  } else {
    const int bottomYMin = land ? 384 : 712;
    const int bottomXMin = (land && rtcState.clockView == 0) ? 388 : 16;
    const int bottomXMax = cw - 16;
    if (okShort) {
      if (currentPage == 0) {
        recordAndSaveVoiceMemo(rtcState.clockView == 0);
        renderDashboardFrame();
        publishTelemetry();
        saveRtcState();
        return;
      } else {
        beepShort(1700, 20);
        currentPage = 0;
        lastCarouselMs = nowMs;
        dirtyScreen = true;
      }
    } else if (hasTap && (tapX >= cw - 76 && tapY <= 64)) {
      sysMenu.toggle(0);
      dirtyScreen = true;
    } else if (hasTap && currentPage == 0 && rtcState.clockView == 1 &&
               tapX >= (land ? (cw - 252) : 210) && tapX <= (land ? (cw - 110) : 352) && tapY <= 72) {
      triggerFastPttToOta1();
      return;
    } else if (hasTap && currentPage == 0 && rtcState.clockView == 0 &&
               (!cachedMemos.empty() || !cachedAgenda.empty()) &&
               tapY >= (land ? 268 : 576) && tapX >= (land ? 424 : 24) && tapX <= (cw - 16)) {
      beepShort(1800, 25);
      rtcState.clockView = 1;
      sticky_prefs::setClockViewMode(sticky_prefs::ClockViewMode::MemoView);
      syncOta0PrefsToSd();
      cachedMemoIdx = 0;
      dirtyScreen = true;
    } else if (hasTap && currentPage == 0 && rtcState.clockView == 1 &&
               tapY >= bottomYMin && tapX >= 16 && tapX <= bottomXMax) {
      if (tapX <= cw / 2) {
        recordAndSaveVoiceMemo(false);
        renderDashboardFrame();
        publishTelemetry();
        saveRtcState();
        return;
      } else {
        beepShort(1800, 25);
        rtcState.clockView = 0;
        sticky_prefs::setClockViewMode(sticky_prefs::ClockViewMode::PureClock);
        syncOta0PrefsToSd();
        dirtyScreen = true;
      }
    } else if (hasTap && currentPage == 0 && rtcState.clockView == 1 &&
               tapY >= (land ? 310 : 634) && tapY <= (land ? 378 : 704) &&
               tapX >= 32 && tapX <= cw - 32) {
      const int totalCards = static_cast<int>(cachedMemos.size()) + 1 + (cachedAgenda.empty() ? 0 : 1);
      const bool isDeletableMemo = (cachedMemoIdx < static_cast<int>(cachedMemos.size()));
      const int ctlX = 32;
      const int ctlW = cw - 64;
      const int nSeg = isDeletableMemo ? 4 : 3;
      const int seg = std::max(0, std::min(nSeg - 1, ((tapX - ctlX) * nSeg) / ctlW));
      if (isDeletableMemo) {
        if (seg == 0) {
          beepShort(1700, 20);
          cachedMemoIdx = (cachedMemoIdx + totalCards - 1) % totalCards;
          dirtyScreen = true;
        } else if (seg == 1) {
          beepShort(2000, 35);
          performBurstWifiSync(true, true);
        } else if (seg == 2) {
          beepShort(1300, 30);
          memoDeleteConfirmOpen = true;
          dirtyScreen = true;
        } else {
          beepShort(1700, 20);
          cachedMemoIdx = (cachedMemoIdx + 1) % totalCards;
          dirtyScreen = true;
        }
      } else {
        if (seg == 0) {
          beepShort(1700, 20);
          cachedMemoIdx = (cachedMemoIdx + totalCards - 1) % totalCards;
          dirtyScreen = true;
        } else if (seg == nSeg - 1) {
          beepShort(1700, 20);
          cachedMemoIdx = (cachedMemoIdx + 1) % totalCards;
          dirtyScreen = true;
        } else {
          beepShort(2000, 35);
          performBurstWifiSync(true, true);
        }
      }
    } else if (hasTap && currentPage >= 1 && tapX >= cw - 134 && tapX < cw - 76 && tapY <= 64) {
      beepShort(2000, 35);
      performBurstWifiSync(true, true);
    } else if (currentPage == 0 && rtcState.clockSceneMode == 2 && !cachedPhotoList.empty() &&
               hasTap && tapX >= 92 && tapX <= cw - 92 && tapY > 92) {
      cachedPhotoCfg.photoIdx = static_cast<uint16_t>((cachedPhotoCfg.photoIdx + 1) % cachedPhotoList.size());
      rtcPhotoCfg = cachedPhotoCfg;
      rtcPhotoCfgValid = true;
      sticky_photo_clock::saveConfig(cachedPhotoCfg);
      cachedPhotoLoadedName.clear();
      useHalfRefresh = true;
      beepShort(1850, 25);
      dirtyScreen = true;
    } else if (hasSwipeLeft || downPressed || (hasTap && tapX > cw - 92 && tapY > 92)) {
      currentPage = (currentPage + 1) % 4;
      lastCarouselMs = nowMs;
      dirtyScreen = true;
    } else if (upPressed && currentPage == 0 && rtcState.clockView == 1 && cachedMemos.size() > 1) {
      beepShort(1700, 20);
      cachedMemoIdx = (cachedMemoIdx + 1) % static_cast<int>(cachedMemos.size());
      dirtyScreen = true;
    } else if (hasSwipeRight || upPressed || (hasTap && tapX < 92 && tapY > 92)) {
      currentPage = (currentPage + 3) % 4;
      lastCarouselMs = nowMs;
      dirtyScreen = true;
    } else if (hasTap && tapX >= 92 && tapX <= cw - 92 && tapY > 92) {
      if (cachedUsbAttached && currentPage >= 1) {
        carouselPaused = !carouselPaused;
        beepShort(carouselPaused ? 1400 : 1900, 30);
      }
    }
  }

  // Auto IMU orientation + Face-Down Quick Sleep polling (flat desk resting never jitters)
  static uint8_t sFaceDownHits = 0;
  if (shouldPollImuRotation() && imuOrientationReady && !memoRecordingActive &&
      (nowMs - lastImuPollMs) >= 600UL) {
    lastImuPollMs = nowMs;
#if SOC_I2C_NUM > 1
    const bool faceDownNow = sticky_imu::isFaceDown(Wire1);
#else
    const bool faceDownNow = sticky_imu::isFaceDown(Wire);
#endif
    if (rtcState.faceDownSleep && faceDownNow && !cachedUsbAttached && !sysMenu.open) {
      if (++sFaceDownHits >= 3) {
        sFaceDownHits = 0;
        enterBoardDeepSleep(true);
      }
    } else {
      sFaceDownHits = 0;
    }
#if SOC_I2C_NUM > 1
    const uint8_t ori = sticky_imu::readOrientationCode(Wire1);
#else
    const uint8_t ori = sticky_imu::readOrientationCode(Wire);
#endif
    const bool allowOri = (rtcState.rotMode == static_cast<uint8_t>(sticky_prefs::RotationMode::Auto4Way))
                              ? (ori <= 3)
                              : (ori == 0 || ori == 2);
    if (allowOri) {
      if (ori != rtcState.rotIdx) {
        if (autoFlipCandidate == ori) {
          if (++autoFlipHits >= 2) {
            applyRotationIndex(ori);
            autoFlipHits = 0;
            autoFlipCandidate = 0xFF;
            lastActivityMs = nowMs;
            dirtyScreen = true;
          }
        } else {
          autoFlipCandidate = ori;
          autoFlipHits = 1;
        }
      } else {
        autoFlipCandidate = 0xFF;
        autoFlipHits = 0;
      }
    }
  }

  updateRtcStrings();

  // Dock Mode auto-carousel: 0=Market hours only (skip weekends & TW holidays -> stay on clock), 1=24h when plugged, 2=OFF
  if (cachedUsbAttached && rtcState.carouselMode != 2u && !carouselPaused && !sysMenu.open &&
      !localSettingsOpen && !memoDeleteConfirmOpen && rtcState.rotateSec >= 10) {
    struct tm locCar{};
    const uint32_t nowEp = rtcNowEpoch(&locCar);
    const bool allowCarousel =
        (rtcState.carouselMode == 1u) ||
        (nowEp > 0 && !isTodayTaiwanHoliday(locCar) &&
         sticky_time::isTwMarketHoursUtc(static_cast<time_t>(nowEp)) &&
         !sticky_time::isTwCloseFreezeWindowUtc(static_cast<time_t>(nowEp)));
    if (allowCarousel && (nowMs - lastCarouselMs) >= static_cast<unsigned long>(rtcState.rotateSec) * 1000UL) {
      lastCarouselMs = nowMs;
      currentPage = rtcState.dayIncludeClock ? ((currentPage + 1) % 4)
                                             : ((currentPage <= 0 || currentPage >= 3) ? 1 : (currentPage + 1));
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
    updateSmartBatteryCare();
    if (!cachedUsbAttached && !webStudio.active && isBatteryCriticallyLow()) {
      enterBoardDeepSleep(true);
    }
  }

  const unsigned long baseIdle = sticky_prefs::ota0IdleMs(
      static_cast<sticky_prefs::PowerProfile>(rtcState.powerProfile));
  const bool bleBusy = bleConnected.load(std::memory_order_relaxed) ||
                       (bleActivePasskey.load(std::memory_order_relaxed) > 0);
  const unsigned long idleLimit =
      bleBusy ? std::max(600000UL, baseIdle)
              : (sysMenu.open ? std::max(kMenuIdleMs, baseIdle) : baseIdle);
  if (!cachedUsbAttached && (nowMs - lastActivityMs) >= idleLimit) {
    if (sysMenu.open) {
      sysMenu.open = false;
      dirtyScreen = true;
      renderDashboardFrame();
    }
    enterBoardDeepSleep(false);
  }

  const bool isHot = (nowMs - lastActivityMs) < 10000UL || sysMenu.open || bleConnected;
  if (isHot && getCpuFrequencyMhz() < 160) setCpuFrequencyMhz(160);
  else if (!isHot && getCpuFrequencyMhz() > 80) setCpuFrequencyMhz(80);
  delay(isHot ? 5 : 20);
}
