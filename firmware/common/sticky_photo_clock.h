#pragma once

// 4-Grayscale Photo Watch Clock layout, SD album management, and 8px-aligned window math.
// Supports both Circular Analog Watch Dial (with optional 6 o'clock Moon/Sun sub-dial)
// and Minimalist Digital Card (with user-selectable Astro, Date, Lunar, and Env elements).

#include <ArduinoJson.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "sticky_sd_bridge.h"

namespace sticky_photo_clock {

static constexpr const char* kPhotoDir = "/sticky/clock_photos";
static constexpr const char* kPhotoCfgPath = "/sticky/clock_photo_cfg.json";
static constexpr size_t kPhotoBytes = 96000u;  // 48,000 LSB + 48,000 MSB (800x480 panel 4G)

struct PhotoClockConfig {
  uint8_t style = 0;        // 0 = Analog Watch, 1 = Minimal Digital
  uint8_t cxPct = 50;       // 15..85
  uint8_t cyPct = 70;       // 15..85
  uint8_t sizePct = 55;     // 0..100 (0 -> wrist-watch R=68px, 100 -> R=148px)
  bool showAstro = true;    // Moon/Sun sub-dial (Analog) or mini astro icon (Digital)
  bool showDate = true;     // MM/DD [Wk]
  bool showLunar = false;   // Lunar calendar (default OFF for minimalist digital)
  bool showEnv = true;      // Indoor SHT40 temp/humidity
  uint8_t rotateMode = 0;   // 0 = Hourly, 1 = Daily, 2 = Manual
  uint16_t photoIdx = 0;    // Active photo index in sorted /sticky/clock_photos list
};

struct PhotoLayout {
  uint8_t style = 0;
  int cx = 240;
  int cy = 560;
  int radius = 112;   // Analog outer radius
  int innerR = 94;    // Analog hand-sweep radius (inside tick marks)
  int cardX = 80;     // Digital card top-left X
  int cardY = 500;    // Digital card top-left Y
  int cardW = 320;    // Digital card width
  int cardH = 152;    // Digital card height
  int digitY = 516;   // Digital HH:MM top Y
  bool largeFont = true;
  // 8px-aligned partial update window (physical X axis aligned to 8px)
  int winX = 144;
  int winY = 464;
  int winW = 192;
  int winH = 192;
};

inline int align8Down(int v) { return (v < 0) ? 0 : (v & ~7); }
inline int align8Up(int v) { return (v < 0) ? 0 : ((v + 7) & ~7); }

inline PhotoLayout computeLayout(const PhotoClockConfig& cfg, bool land, int cw, int ch) {
  PhotoLayout lo{};
  lo.style = cfg.style;
  const int sizePct = std::max(0, std::min(100, static_cast<int>(cfg.sizePct)));
  const int cxPct = std::max(15, std::min(85, static_cast<int>(cfg.cxPct)));
  const int cyPct = std::max(15, std::min(85, static_cast<int>(cfg.cyPct)));

  if (cfg.style == 0) {
    // Circular Analog Watch (wrist-watch R=68..144px)
    const int maxR = land ? 136 : 144;
    const int r = 68 + (sizePct * (maxR - 68)) / 100;
    const int pad = r + 10;
    const int cx = std::max(pad, std::min(cw - pad, (cw * cxPct) / 100));
    const int cy = std::max(pad, std::min(ch - pad, (ch * cyPct) / 100));
    const int innerR = std::max(48, r - 18);
    lo.cx = cx;
    lo.cy = cy;
    lo.radius = r;
    lo.innerR = innerR;

    const int rawX0 = std::max(0, cx - innerR - 2);
    const int rawY0 = std::max(0, cy - innerR - 2);
    const int rawX1 = std::min(cw, cx + innerR + 2);
    const int rawY1 = std::min(ch, cy + innerR + 2);
    if (!land) {
      lo.winX = rawX0;
      lo.winW = rawX1 - rawX0;
      lo.winY = align8Down(rawY0);
      lo.winH = std::min(ch - lo.winY, align8Up(rawY1) - lo.winY);
    } else {
      lo.winX = align8Down(rawX0);
      lo.winW = std::min(cw - lo.winX, align8Up(rawX1) - lo.winX);
      lo.winY = rawY0;
      lo.winH = rawY1 - rawY0;
    }
  } else {
    // Minimalist Digital Card
    const int minW = 224;
    const int maxW = land ? 384 : 416;
    int cardW = minW + (sizePct * (maxW - minW)) / 100;
    cardW = align8Up(cardW);
    lo.largeFont = (sizePct >= 45 && cardW >= 304);
    const int digitH = lo.largeFont ? 92 : 68;
    const bool hasTopMeta = cfg.showAstro || cfg.showEnv;
    const bool hasBotMeta = cfg.showDate || cfg.showLunar;
    int cardH = 16 + digitH + (hasTopMeta ? 28 : 0) + (hasBotMeta ? 30 : 0);
    cardH = align8Up(cardH);

    const int cx = std::max(cardW / 2 + 8, std::min(cw - cardW / 2 - 8, (cw * cxPct) / 100));
    const int cy = std::max(cardH / 2 + 8, std::min(ch - cardH / 2 - 8, (ch * cyPct) / 100));
    lo.cx = cx;
    lo.cy = cy;
    lo.cardW = cardW;
    lo.cardH = cardH;
    lo.cardX = cx - cardW / 2;
    lo.cardY = cy - cardH / 2;
    lo.digitY = lo.cardY + (hasTopMeta ? 34 : 10);

    const int rawX0 = std::max(0, lo.cardX + 6);
    const int rawX1 = std::min(cw, lo.cardX + cardW - 6);
    const int rawY0 = std::max(0, lo.digitY - 4);
    const int rawY1 = std::min(ch, lo.digitY + digitH + 4);
    if (!land) {
      lo.winX = rawX0;
      lo.winW = rawX1 - rawX0;
      lo.winY = align8Down(rawY0);
      lo.winH = std::min(ch - lo.winY, align8Up(rawY1) - lo.winY);
    } else {
      lo.winX = align8Down(rawX0);
      lo.winW = std::min(cw - lo.winX, align8Up(rawX1) - lo.winX);
      lo.winY = rawY0;
      lo.winH = rawY1 - rawY0;
    }
  }
  return lo;
}

inline bool loadConfig(PhotoClockConfig& out) {
  std::string raw;
  if (!sticky_sd_bridge::readTextFile(kPhotoCfgPath, raw, 2048)) return false;
  JsonDocument doc;
  if (deserializeJson(doc, raw) != DeserializationError::Ok) return false;
  out.style = static_cast<uint8_t>((doc["style"] | 0) & 1);
  out.cxPct = static_cast<uint8_t>(std::max(15, std::min(85, static_cast<int>(doc["cx_pct"] | 50))));
  out.cyPct = static_cast<uint8_t>(std::max(15, std::min(85, static_cast<int>(doc["cy_pct"] | 70))));
  out.sizePct = static_cast<uint8_t>(std::max(0, std::min(100, static_cast<int>(doc["size_pct"] | 55))));
  out.showAstro = doc["show_astro"] | true;
  out.showDate = doc["show_date"] | true;
  out.showLunar = doc["show_lunar"] | false;
  out.showEnv = doc["show_env"] | true;
  out.rotateMode = static_cast<uint8_t>(std::min(2, std::max(0, static_cast<int>(doc["rotate_mode"] | 0))));
  out.photoIdx = static_cast<uint16_t>(std::max(0, static_cast<int>(doc["photo_idx"] | 0)));
  return true;
}

inline bool saveConfig(const PhotoClockConfig& cfg) {
  sticky_sd_bridge::ensureDirPath("/sticky");
  JsonDocument doc;
  doc["style"] = cfg.style;
  doc["cx_pct"] = cfg.cxPct;
  doc["cy_pct"] = cfg.cyPct;
  doc["size_pct"] = cfg.sizePct;
  doc["show_astro"] = cfg.showAstro;
  doc["show_date"] = cfg.showDate;
  doc["show_lunar"] = cfg.showLunar;
  doc["show_env"] = cfg.showEnv;
  doc["rotate_mode"] = cfg.rotateMode;
  doc["photo_idx"] = cfg.photoIdx;
  std::string out;
  serializeJson(doc, out);
  return sticky_sd_bridge::writeTextFile(kPhotoCfgPath, out.c_str(), out.size());
}

inline bool listPhotos(std::vector<std::string>& outNames) {
  outNames.clear();
  std::vector<sticky_sd_bridge::SdDirEntry> entries;
  if (!sticky_sd_bridge::listDirectory(kPhotoDir, entries, 48)) return false;
  for (const auto& e : entries) {
    if (e.isDir || e.size != kPhotoBytes) continue;
    const std::string name(e.name);
    if (name.size() >= 4 && name.substr(name.size() - 4) == ".bin") {
      outNames.push_back(name);
    }
  }
  std::sort(outNames.begin(), outNames.end());
  return !outNames.empty();
}

inline bool loadPhoto4G(const char* fileName, uint8_t* dst96k) {
  if (!fileName || !fileName[0] || !dst96k) return false;
  char path[128];
  snprintf(path, sizeof(path), "%s/%s", kPhotoDir, fileName);
  return sticky_sd_bridge::readBinaryExact(path, dst96k, kPhotoBytes);
}

}  // namespace sticky_photo_clock
