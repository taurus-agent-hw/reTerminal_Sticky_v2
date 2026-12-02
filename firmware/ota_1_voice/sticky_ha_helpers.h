#pragma once

#include <esphome/components/display/display.h>
#include <esphome/core/color.h>
#include <esphome/core/defines.h>
#ifdef USE_API_HOMEASSISTANT_SERVICES
#include <esphome/components/api/api_server.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include <esp_http_client.h>
#if __has_include(<esp_crt_bundle.h>)
#include <esp_crt_bundle.h>
#endif
#include <esp_ota_ops.h>

#include "sticky_battery_care.h"
#include "sticky_preferences.h"
#include "sticky_ui_theme.h"

namespace sticky_ha {

// Runtime dynamic HA config (populated from shared NVS sticky_boot on boot; zero-recompile)
inline char* devEntityBuf(int i) {
  static char b[6][64] = {};
  return b[(i >= 0 && i < 6) ? i : 0];
}
inline char* devLabelBuf(int i) {
  static char b[6][48] = {};
  return b[(i >= 0 && i < 6) ? i : 0];
}
inline char* spkCmdBuf(int i) {
  static char b[3][48] = {};
  return b[(i >= 0 && i < 3) ? i : 0];
}
inline char* weatherEntityBuf() {
  static char b[64] = {};
  return b;
}

inline void initRuntimeConfig(const char* const defEnts[6], const char* const defLbls[6],
                              const char* const defCmds[3], const char* defWeather) {
  char tmp[64] = "";
  for (int i = 0; i < 6; ++i) {
    tmp[0] = '\0';
    if (sticky_prefs::getHaDevEntity(i, tmp, sizeof(tmp)) && tmp[0] != '\0') {
      snprintf(devEntityBuf(i), 64, "%s", tmp);
    } else {
      const char* defE = defEnts[i] ? defEnts[i] : "";
      snprintf(devEntityBuf(i), 64, "%s", defE);
      if (defE[0] != '\0') {
        sticky_prefs::setHaDevEntity(i, defE);
      }
    }
    tmp[0] = '\0';
    if (sticky_prefs::getHaDevLabel(i, tmp, sizeof(tmp)) && tmp[0] != '\0') {
      snprintf(devLabelBuf(i), 48, "%.47s", tmp);
    } else {
      const char* defL = defLbls[i] ? defLbls[i] : "";
      snprintf(devLabelBuf(i), 48, "%s", defL);
      if (defL[0] != '\0') {
        sticky_prefs::setHaDevLabel(i, defL);
      }
    }
  }
  for (int i = 0; i < 3; ++i) {
    tmp[0] = '\0';
    if (sticky_prefs::getHaSpkCmd(i, tmp, sizeof(tmp)) && tmp[0] != '\0') {
      snprintf(spkCmdBuf(i), 48, "%.47s", tmp);
    } else {
      const char* defC = defCmds[i] ? defCmds[i] : "";
      snprintf(spkCmdBuf(i), 48, "%s", defC);
      if (defC[0] != '\0') {
        sticky_prefs::setHaSpkCmd(i, defC);
      }
    }
  }
  tmp[0] = '\0';
  if (sticky_prefs::getHaWeatherEntity(tmp, sizeof(tmp)) && tmp[0] != '\0') {
    snprintf(weatherEntityBuf(), 64, "%s", tmp);
  } else {
    const char* defW = (defWeather && defWeather[0] != '\0') ? defWeather : "weather.home";
    snprintf(weatherEntityBuf(), 64, "%s", defW);
    sticky_prefs::setHaWeatherEntity(defW);
  }
}

// Optimistic local state cache for instant UI feedback before HA round-trip
inline bool& optActive(int i) {
  static bool a[6] = {};
  return a[(i >= 0 && i < 6) ? i : 0];
}
inline bool& optState(int i) {
  static bool s[6] = {};
  return s[(i >= 0 && i < 6) ? i : 0];
}
inline uint32_t& optTs(int i) {
  static uint32_t t[6] = {};
  return t[(i >= 0 && i < 6) ? i : 0];
}

inline bool resolveDevOn(int i, const std::string& haState) {
  const bool realOn = (i == 5) ? (haState == "playing") : (haState == "on");
  if (optActive(i)) {
    if (realOn == optState(i) || (millis() - optTs(i)) >= 2500UL) {
      optActive(i) = false;
      return realOn;
    }
    return optState(i);
  }
  return realOn;
}

inline void setOptimisticToggle(int i, bool currentOn) {
  if (i < 0 || i >= 6) return;
  optState(i) = !currentOn;
  optTs(i) = millis();
  optActive(i) = true;
}

// Shared Slider Geometry (Portrait 480px and Landscape 800px Left Column)
struct SliderGeom {
  int minusX0;
  int minusX1;
  int trackX0;
  int trackX1;
  int trackW;
  int plusX0;
  int plusX1;
};

static constexpr SliderGeom kPortraitSlider = {20, 70, 80, 400, 320, 410, 460};
static constexpr SliderGeom kLandscapeSlider = {20, 70, 80, 328, 248, 338, 388};

static constexpr int kBtnMinusX0 = kPortraitSlider.minusX0;
static constexpr int kBtnMinusX1 = kPortraitSlider.minusX1;
static constexpr int kTrackX0 = kPortraitSlider.trackX0;
static constexpr int kTrackX1 = kPortraitSlider.trackX1;
static constexpr int kTrackW = kPortraitSlider.trackW;
static constexpr int kBtnPlusX0 = kPortraitSlider.plusX0;
static constexpr int kBtnPlusX1 = kPortraitSlider.plusX1;

inline const SliderGeom& sliderGeomFor(bool landscape) {
  return landscape ? kLandscapeSlider : kPortraitSlider;
}

inline int mapSliderTouchX(const SliderGeom& g, int x, int minVal, int maxVal) {
  if (x <= g.trackX0) return minVal;
  if (x >= g.trackX1) return maxVal;
  const float ratio = static_cast<float>(x - g.trackX0) / static_cast<float>(g.trackW);
  return static_cast<int>(roundf(minVal + ratio * (maxVal - minVal)));
}

inline int mapTouchXToRange(int x, int minVal, int maxVal) {
  return mapSliderTouchX(kPortraitSlider, x, minVal, maxVal);
}

inline void mapTouchPoint(int rotIdx, int x0, int y0, int& ox, int& oy) {
  const int r = rotIdx & 3;
  if (r == 1) {
    ox = 799 - y0;
    oy = x0;
  } else if (r == 2) {
    ox = 479 - x0;
    oy = 799 - y0;
  } else if (r == 3) {
    ox = y0;
    oy = 479 - x0;
  } else {
    ox = x0;
    oy = y0;
  }
  const int maxX = (r & 1) ? 799 : 479;
  const int maxY = (r & 1) ? 479 : 799;
  ox = std::max(0, std::min(maxX, ox));
  oy = std::max(0, std::min(maxY, oy));
}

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

inline void toggleDevice(int idx, const char* fallbackAction) {
  const char* ent = devEntityBuf(idx);
  if (!ent || ent[0] == '\0') return;
  if (strncmp(ent, "light.", 6) == 0) {
    callService("light.toggle", {{"entity_id", ent}, {"transition", "0"}});
  } else if (strncmp(ent, "fan.", 4) == 0) {
    callService("fan.toggle", {{"entity_id", ent}});
  } else if (strncmp(ent, "switch.", 7) == 0) {
    callService("switch.toggle", {{"entity_id", ent}});
  } else if (strncmp(ent, "media_player.", 13) == 0) {
    callService("media_player.media_play_pause", {{"entity_id", ent}});
  } else if (fallbackAction && fallbackAction[0] != '\0') {
    callService(fallbackAction, {{"entity_id", ent}});
  }
}

inline void applyLightBri(const char* entityId, int briPct) {
  briPct = std::max(0, std::min(100, briPct));
  if (briPct <= 0) {
    callService("light.turn_off", {{"entity_id", entityId}, {"transition", "0"}});
    return;
  }
  char bbuf[12];
  snprintf(bbuf, sizeof(bbuf), "%d", briPct);
  callService("light.turn_on", {{"entity_id", entityId}, {"brightness_pct", bbuf}, {"transition", "0"}});
}

inline void applyLightCt(const char* entityId, int idx, int kelvin) {
  kelvin = std::max(lightMinKelvin(idx), std::min(6500, kelvin));
  char kbuf[12];
  snprintf(kbuf, sizeof(kbuf), "%d", kelvin);
  callService("light.turn_on", {{"entity_id", entityId}, {"color_temp_kelvin", kbuf}, {"transition", "0"}});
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
    callService("light.turn_on", {{"entity_id", entityId}, {"brightness_pct", bbuf}, {"transition", "0"}},
                {{"rgb_color", rbuf}});
  } else {
    const int k = std::max(lightMinKelvin(idx), std::min(6500, p.kelvin));
    char kbuf[12];
    snprintf(kbuf, sizeof(kbuf), "%d", k);
    callService("light.turn_on",
                {{"entity_id", entityId}, {"color_temp_kelvin", kbuf}, {"brightness_pct", bbuf}, {"transition", "0"}});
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

// ===== Shared 4-Grayscale & Mode A 1-Bit Helpers for ota_1 ESPHome Display Lambda =====
// On ESPHome SSD1677Gray4 (0xD7 OTP), color(85) encodes Light Gray (level 1 -> ~bytes 10/01)
// while color(144) encodes Dark Gray (level 2). Keep Mode A strictly 1-bit (g0Color/g3Color).
inline esphome::Color g0Color() { return esphome::Color(255, 255, 255); }  // Pure White
inline esphome::Color g1Color() { return esphome::Color(85, 85, 85); }     // Light Gray on 0xD7 OTP
inline esphome::Color g2Color() { return esphome::Color(144, 144, 144); }  // Dark Gray on 0xD7 OTP
inline esphome::Color g3Color() { return esphome::Color(0, 0, 0); }        // Pure Black

template <typename Disp>
inline void fillRRect(Disp& it, int x, int y, int w, int h, int r, esphome::Color c) {
  if (w <= 0 || h <= 0) return;
  r = std::max(0, std::min(r, std::min(w, h) / 2));
  if (r == 0) {
    it.filled_rectangle(x, y, w, h, c);
    return;
  }
  it.filled_rectangle(x + r, y, w - 2 * r, h, c);
  it.filled_rectangle(x, y + r, r, h - 2 * r, c);
  it.filled_rectangle(x + w - r, y + r, r, h - 2 * r, c);
  const int r2 = r * r;
  for (int dy = 0; dy < r; ++dy) {
    for (int dx = 0; dx < r; ++dx) {
      const int ox = r - 1 - dx, oy = r - 1 - dy;
      if (ox * ox + oy * oy <= r2) {
        it.draw_pixel_at(x + dx, y + dy, c);
        it.draw_pixel_at(x + w - 1 - dx, y + dy, c);
        it.draw_pixel_at(x + dx, y + h - 1 - dy, c);
        it.draw_pixel_at(x + w - 1 - dx, y + h - 1 - dy, c);
      }
    }
  }
}

template <typename Disp>
inline void drawRRectThick(Disp& it, int x, int y, int w, int h, int r, int thickness,
                           esphome::Color c) {
  if (w <= 0 || h <= 0 || thickness <= 0) return;
  r = std::max(0, std::min(r, std::min(w, h) / 2));
  if (r == 0) {
    it.filled_rectangle(x, y, w, thickness, c);
    it.filled_rectangle(x, y + h - thickness, w, thickness, c);
    it.filled_rectangle(x, y, thickness, h, c);
    it.filled_rectangle(x + w - thickness, y, thickness, h, c);
    return;
  }
  it.filled_rectangle(x + r, y, w - 2 * r, thickness, c);
  it.filled_rectangle(x + r, y + h - thickness, w - 2 * r, thickness, c);
  it.filled_rectangle(x, y + r, thickness, h - 2 * r, c);
  it.filled_rectangle(x + w - thickness, y + r, thickness, h - 2 * r, c);
  const int outerR2 = r * r;
  const int innerR = std::max(0, r - thickness);
  const int innerR2 = innerR * innerR;
  for (int dy = 0; dy < r; ++dy) {
    for (int dx = 0; dx < r; ++dx) {
      const int ox = r - 1 - dx, oy = r - 1 - dy, d2 = ox * ox + oy * oy;
      if (d2 <= outerR2 && d2 >= innerR2) {
        it.draw_pixel_at(x + dx, y + dy, c);
        it.draw_pixel_at(x + w - 1 - dx, y + dy, c);
        it.draw_pixel_at(x + dx, y + h - 1 - dy, c);
        it.draw_pixel_at(x + w - 1 - dx, y + h - 1 - dy, c);
      }
    }
  }
}

template <typename Disp>
inline void drawDashedVLine(Disp& it, int x, int y, int h, esphome::Color c,
                             int dash = 4, int gap = 4) {
  const int step = std::max(2, dash + gap);
  for (int cy = y; cy < y + h; cy += step) {
    const int seg = std::min(dash, y + h - cy);
    if (seg > 0) it.filled_rectangle(x, cy, 1, seg, c);
  }
}

template <typename Disp>
inline void drawDashedRRect(Disp& it, int x, int y, int w, int h, esphome::Color c,
                            int dash = 6, int gap = 5) {
  const int step = std::max(4, dash + gap);
  for (int cx = x + 6; cx < x + w - 6; cx += step) {
    const int seg = std::min(dash, x + w - 6 - cx);
    it.filled_rectangle(cx, y, seg, 2, c);
    it.filled_rectangle(cx, y + h - 2, seg, 2, c);
  }
  for (int cy = y + 6; cy < y + h - 6; cy += step) {
    const int seg = std::min(dash, y + h - 6 - cy);
    it.filled_rectangle(x, cy, 2, seg, c);
    it.filled_rectangle(x + w - 2, cy, 2, seg, c);
  }
}

template <typename Disp>
inline void fillRRectDither1Bit(Disp& it, int x, int y, int w, int h, int r,
                                uint8_t densityPct = 12) {
  if (w <= 0 || h <= 0) return;
  r = std::max(0, std::min(r, std::min(w, h) / 2));
  const auto cG0 = g0Color();
  const auto cG3 = g3Color();
  const int r2 = r * r;
  for (int dy = 0; dy < h; ++dy) {
    for (int dx = 0; dx < w; ++dx) {
      bool inside = true;
      if (r > 0) {
        int ox = -1, oy = -1;
        if (dx < r && dy < r) { ox = r - 1 - dx; oy = r - 1 - dy; }
        else if (dx >= w - r && dy < r) { ox = dx - (w - r); oy = r - 1 - dy; }
        else if (dx < r && dy >= h - r) { ox = r - 1 - dx; oy = dy - (h - r); }
        else if (dx >= w - r && dy >= h - r) { ox = dx - (w - r); oy = dy - (h - r); }
        if (ox >= 0 && (ox * ox + oy * oy > r2)) inside = false;
      }
      if (inside) {
        const int px = x + dx;
        const int py = y + dy;
        it.draw_pixel_at(px, py,
                         sticky_ui_theme::isOrderedDitherDot(px, py, densityPct) ? cG3 : cG0);
      }
    }
  }
}

template <typename Disp>
inline void drawScrim1Bit(Disp& it, int cw, int ch) {
  const auto cG3 = g3Color();
  for (int y = 0; y < ch; y += 2) {
    for (int x = 0; x < cw; x += 2) {
      if (sticky_ui_theme::isScrimDot(x, y)) it.draw_pixel_at(x, y, cG3);
    }
  }
}

template <typename Disp>
inline void drawScrimG1(Disp& it, int cw, int ch) {
  const auto cG1 = g1Color();
  for (int y = 0; y < ch; y += 2) {
    for (int x = (y & 2) ? 1 : 0; x < cw; x += 2) {
      it.draw_pixel_at(x, y, cG1);
    }
  }
}

template <typename Disp>
inline void drawBitmap16(Disp& it, const sticky_ui_theme::BitmapIcon16& ico, int x, int y,
                         esphome::Color c) {
  for (int r = 0; r < 16; ++r) {
    const uint16_t row = ico.rows[r];
    for (int k = 0; k < 16; ++k) {
      if ((row & (0x8000u >> k)) != 0u) it.draw_pixel_at(x + k, y + r, c);
    }
  }
}

template <typename Disp>
inline void drawBitmap20(Disp& it, const sticky_ui_theme::BitmapIcon20& ico, int x, int y,
                         esphome::Color c) {
  for (int r = 0; r < 20; ++r) {
    const uint32_t row = ico.rows[r];
    for (int k = 0; k < 20; ++k) {
      if ((row & (0x80000UL >> k)) != 0u) it.draw_pixel_at(x + k, y + r, c);
    }
  }
}

template <typename Disp>
inline void drawToggleSwitch(Disp& it, int x, int y, int w, int h, bool on) {
  const auto cG0 = g0Color();
  const auto cG3 = g3Color();
  const int rad = h / 2;
  fillRRect(it, x, y, w, h, rad, on ? cG3 : cG0);
  if (!on) drawRRectThick(it, x, y, w, h, rad, 2, cG3);
  const int knobR = std::max(6, rad - 3);
  const int kx = on ? (x + w - rad) : (x + rad);
  it.filled_circle(kx, y + rad, knobR, on ? cG0 : cG3);
}

template <typename Disp, typename FontT>
inline std::string clipLabel(Disp& it, const std::string& txt, FontT* fnt, int maxW) {
  return sticky_ui_theme::clipTextUtf8(txt.c_str(), maxW, [&](const char* s) {
    int x1 = 0, y1 = 0, tw = 0, th = 0;
    it.get_text_bounds(0, 0, s, fnt, esphome::display::TextAlign::TOP_LEFT, &x1, &y1, &tw, &th);
    return tw;
  });
}

template <typename Disp>
inline void drawHamburgerMenuIcon(Disp& it, int cx, int cy, esphome::Color c) {
  fillRRect(it, cx - 12, cy - 8, 24, 3, 1, c);
  fillRRect(it, cx - 12, cy - 2, 24, 3, 1, c);
  fillRRect(it, cx - 12, cy + 4, 24, 3, 1, c);
}

template <typename Disp>
inline void drawPageCapsule(Disp& it, int centerX, int cy, int activeIdx, int totalCount,
                            esphome::Color cActive, esphome::Color cDot,
                            bool drawHalo = false, esphome::Color cBg = esphome::Color(255)) {
  if (totalCount <= 0) return;
  constexpr int kActiveW = 22;
  constexpr int kDotW = 6;
  constexpr int kGap = 10;
  const int totalW = (totalCount - 1) * kDotW + kActiveW + (totalCount - 1) * kGap;
  if (drawHalo) {
    it.filled_rectangle(centerX - totalW / 2 - 6, cy - 5, totalW + 12, 10, cBg);
  }
  int x = centerX - totalW / 2;
  for (int i = 0; i < totalCount; ++i) {
    const int w = (i == activeIdx) ? kActiveW : kDotW;
    fillRRect(it, x, cy - 3, w, 6, 3, (i == activeIdx) ? cActive : cDot);
    x += w + kGap;
  }
}

}  // namespace sticky_ha
