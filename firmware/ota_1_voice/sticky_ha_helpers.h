#pragma once

#include <esphome/core/defines.h>
#ifdef USE_API_HOMEASSISTANT_SERVICES
#include <esphome/components/api/api_server.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace sticky_ha {

// Shared Slider Geometry (480px portrait canvas)
static constexpr int kBtnMinusX0 = 20;
static constexpr int kBtnMinusX1 = 70;
static constexpr int kTrackX0 = 80;
static constexpr int kTrackX1 = 400;
static constexpr int kTrackW = kTrackX1 - kTrackX0;  // 320
static constexpr int kBtnPlusX0 = 410;
static constexpr int kBtnPlusX1 = 460;

struct LightPresetSpec {
  const char* labelZh;
  const char* labelEn;
  int kelvin;
  int briPct;
  bool isRgb;
  uint8_t r;
  uint8_t g;
  uint8_t b;
};

static constexpr LightPresetSpec kLightPresets[8] = {
    {"閱讀光", "Read", 4000, 80, false, 0, 0, 0},
    {"日光白", "Daylight", 5800, 100, false, 0, 0, 0},
    {"柔暖黃", "Warm", 2700, 65, false, 0, 0, 0},
    {"微夜燈", "Night", 2200, 12, false, 0, 0, 0},
    {"冰海藍", "IceBlue", 6500, 60, true, 60, 170, 255},
    {"暖琥紅", "Amber", 2700, 45, true, 255, 75, 55},
    {"森青綠", "Forest", 4600, 60, true, 55, 220, 110},
    {"薰衣紫", "Lavender", 3200, 35, true, 185, 85, 255},
};

inline int lightMinKelvin(int idx) {
  if (idx == 2) return 2700;  // CT-only bedroom lamp
  if (idx == 3) return 2200;  // CT+RGBW desk light
  return 1700;                // CT+RGB main lights
}

inline int mapTouchXToRange(int x, int minVal, int maxVal) {
  if (x <= kTrackX0) return minVal;
  if (x >= kTrackX1) return maxVal;
  const float ratio = static_cast<float>(x - kTrackX0) / static_cast<float>(kTrackW);
  return static_cast<int>(roundf(minVal + ratio * (maxVal - minVal)));
}

inline void callService(
    const char* service,
    const std::vector<std::pair<std::string, std::string>>& data,
    const std::vector<std::pair<std::string, std::string>>& dataTemplate = {}) {
#ifdef USE_API_HOMEASSISTANT_SERVICES
  using esphome::StringRef;
  using namespace esphome::api;
  if (!global_api_server) return;
  HomeassistantActionRequest resp;
  resp.service = ProgmemStringRef(StringRef(service));
  if (!data.empty()) {
    resp.data.init(data.size());
    for (const auto& kv : data) {
      auto& item = resp.data.emplace_back();
      item.key = ProgmemStringRef(StringRef(kv.first));
      item.value = ProgmemStringRef(StringRef(kv.second));
    }
  }
  if (!dataTemplate.empty()) {
    resp.data_template.init(dataTemplate.size());
    for (const auto& kv : dataTemplate) {
      auto& item = resp.data_template.emplace_back();
      item.key = ProgmemStringRef(StringRef(kv.first));
      item.value = ProgmemStringRef(StringRef(kv.second));
    }
  }
  global_api_server->send_homeassistant_action(resp);
#else
  (void)service;
  (void)data;
  (void)dataTemplate;
#endif
}

inline void applyLightBri(const char* entityId, int briPct) {
  briPct = std::max(0, std::min(100, briPct));
  if (briPct <= 0) {
    callService("light.turn_off", {{"entity_id", entityId}});
    return;
  }
  char bbuf[12];
  snprintf(bbuf, sizeof(bbuf), "%d", briPct);
  callService("light.turn_on", {{"entity_id", entityId}, {"brightness_pct", bbuf}});
}

inline void applyLightCt(const char* entityId, int idx, int kelvin) {
  kelvin = std::max(lightMinKelvin(idx), std::min(6500, kelvin));
  char kbuf[12];
  snprintf(kbuf, sizeof(kbuf), "%d", kelvin);
  callService("light.turn_on", {{"entity_id", entityId}, {"color_temp_kelvin", kbuf}});
}

inline void applyLightPreset(const char* entityId, int idx, int presetIdx) {
  if (presetIdx < 0 || presetIdx >= 8) return;
  const auto& p = kLightPresets[presetIdx];
  char bbuf[12];
  snprintf(bbuf, sizeof(bbuf), "%d", p.briPct);
  // idx==2 is color_temp-only, so map RGB presets to closest kelvin cleanly.
  if (p.isRgb && idx != 2) {
    char rbuf[32];
    snprintf(rbuf, sizeof(rbuf), "{{ [%u, %u, %u] }}", p.r, p.g, p.b);
    callService("light.turn_on", {{"entity_id", entityId}, {"brightness_pct", bbuf}},
                {{"rgb_color", rbuf}});
  } else {
    const int k = std::max(lightMinKelvin(idx), std::min(6500, p.kelvin));
    char kbuf[12];
    snprintf(kbuf, sizeof(kbuf), "%d", k);
    callService("light.turn_on",
                {{"entity_id", entityId}, {"color_temp_kelvin", kbuf}, {"brightness_pct", bbuf}});
  }
}

inline void applyFanLevel(const char* entityId, int level1To10) {
  level1To10 = std::max(1, std::min(10, level1To10));
  char pbuf[12];
  snprintf(pbuf, sizeof(pbuf), "%d", level1To10 * 10);
  callService("fan.set_percentage", {{"entity_id", entityId}, {"percentage", pbuf}});
}

inline void applySpeakerVol(const char* entityId, int volPct) {
  volPct = std::max(0, std::min(100, volPct));
  char vbuf[16];
  snprintf(vbuf, sizeof(vbuf), "%.2f", static_cast<float>(volPct) / 100.0f);
  callService("media_player.volume_set", {{"entity_id", entityId}, {"volume_level", vbuf}});
}

}  // namespace sticky_ha
