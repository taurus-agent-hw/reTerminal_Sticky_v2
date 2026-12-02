#pragma once

// Frameless Editorial / Magazine Style Sleep Calendar renderer (480x800 portrait -> 48000B panel FB)
// with offline Chinese Lunar Calendar, dynamic Pi-synced Taiwan national holidays (31-bit NVS mask),
// 12-hour TTL local weather summary, and 180-degree display flip support across ota_0, ota_1, and ota_2.

#if __has_include(<Wire.h>)
#include <Wire.h>
#define STICKY_CAL_HAS_WIRE 1
#else
#define STICKY_CAL_HAS_WIRE 0
#endif
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#if __has_include(<pgmspace.h>)
#include <pgmspace.h>
#else
#ifndef PROGMEM
#define PROGMEM
#endif
#ifndef pgm_read_byte
#define pgm_read_byte(a) (*(const uint8_t*)(a))
#endif
#endif

#include "sticky_calendar_font.h"
#include "sticky_i18n.h"
#include "sticky_lunar.h"
#include "sticky_preferences.h"
#include "sticky_time.h"
#include "sticky_ui_theme.h"
#include "sticky_utf8.h"

namespace sticky_sleep_calendar {

static constexpr int kPortW = 480;
static constexpr int kPortH = 800;
static constexpr int kPanelW = 800;
static constexpr int kPanelH = 480;
static constexpr int kPanelStride = kPanelW / 8;  // 100
static constexpr size_t kFrameBytes = 48000u;
static constexpr uint32_t kWeatherMaxAgeSec = 12u * 3600u;  // Auto-hide forecast after 12 hours

namespace detail {

inline void setPx(uint8_t* fb, int x, int y, bool black, uint8_t rotIdx = 0) {
  const uint8_t r = static_cast<uint8_t>(rotIdx & 3u);
  const bool land = (r & 1u) != 0u;
  const int cw = land ? kPanelW : kPortW;
  const int ch = land ? kPanelH : kPortH;
  if (!fb || x < 0 || x >= cw || y < 0 || y >= ch) return;
  int phyX = 0;
  int phyY = 0;
  switch (r) {
    case 1:
      phyX = (kPanelW - 1) - x;
      phyY = (kPanelH - 1) - y;
      break;
    case 2:
      phyX = (kPanelW - 1) - y;
      phyY = x;
      break;
    case 3:
      phyX = x;
      phyY = y;
      break;
    case 0:
    default:
      phyX = y;
      phyY = (kPanelH - 1) - x;
      break;
  }
  const uint32_t idx = static_cast<uint32_t>(phyY) * kPanelStride + (phyX >> 3);
  const uint8_t mask = static_cast<uint8_t>(0x80u >> (phyX & 7));
  if (black) fb[idx] &= static_cast<uint8_t>(~mask);
  else fb[idx] |= mask;
}

inline void setPxColor(uint8_t* msb, uint8_t* lsbOpt, int x, int y, uint8_t gray4, uint8_t rotIdx = 0) {
  const uint8_t r = static_cast<uint8_t>(rotIdx & 3u);
  const bool land = (r & 1u) != 0u;
  const int cw = land ? kPanelW : kPortW;
  const int ch = land ? kPanelH : kPortH;
  if (!msb || x < 0 || x >= cw || y < 0 || y >= ch) return;
  int phyX = 0;
  int phyY = 0;
  switch (r) {
    case 1: phyX = (kPanelW - 1) - x; phyY = (kPanelH - 1) - y; break;
    case 2: phyX = (kPanelW - 1) - y; phyY = x; break;
    case 3: phyX = x; phyY = y; break;
    case 0:
    default: phyX = y; phyY = (kPanelH - 1) - x; break;
  }
  const uint32_t idx = static_cast<uint32_t>(phyY) * kPanelStride + (phyX >> 3);
  const uint8_t mask = static_cast<uint8_t>(0x80u >> (phyX & 7));
  if (lsbOpt) {
    const uint8_t hw = sticky_ui_theme::toStickyGrayWire(gray4);
    if ((hw & 2u) == 0u) msb[idx] &= static_cast<uint8_t>(~mask);
    else msb[idx] |= mask;
    if ((hw & 1u) == 0u) lsbOpt[idx] &= static_cast<uint8_t>(~mask);
    else lsbOpt[idx] |= mask;
  } else {
    bool black = (gray4 == 0u);
    if (gray4 == 1u) black = sticky_ui_theme::isOrderedDitherDot(x, y, 50);
    else if (gray4 == 2u) black = sticky_ui_theme::isOrderedDitherDot(x, y, 12);
    if (black) msb[idx] &= static_cast<uint8_t>(~mask);
    else msb[idx] |= mask;
  }
}

inline void fillRectColor(uint8_t* msb, uint8_t* lsbOpt, int x, int y, int w, int h,
                          uint8_t gray4, uint8_t rotIdx = 0) {
  if (!msb || w <= 0 || h <= 0) return;
  for (int dy = 0; dy < h; ++dy) {
    for (int dx = 0; dx < w; ++dx) {
      setPxColor(msb, lsbOpt, x + dx, y + dy, gray4, rotIdx);
    }
  }
}

inline void fillRect(uint8_t* fb, int x, int y, int w, int h, bool black, uint8_t rotIdx = 0) {
  if (!fb || w <= 0 || h <= 0) return;
  const uint8_t r = static_cast<uint8_t>(rotIdx & 3u);
  const bool land = (r & 1u) != 0u;
  const int cw = land ? kPanelW : kPortW;
  const int ch = land ? kPanelH : kPortH;
  const int x0 = std::max(0, x);
  const int y0 = std::max(0, y);
  const int x1 = std::min(cw, x + w);
  const int y1 = std::min(ch, y + h);
  if (x0 >= x1 || y0 >= y1) return;
  if (!land) {
    const int pxStart = (r == 2u) ? (kPortW - x1) : x0;
    const int pxEnd = (r == 2u) ? (kPortW - x0) : x1;
    const int pyStart = (r == 2u) ? (kPortH - y1) : y0;
    const int pyEnd = (r == 2u) ? (kPortH - y0) : y1;
    for (int px = pxStart; px < pxEnd; ++px) {
      const int phyY = (kPanelH - 1) - px;
      uint8_t* row = fb + static_cast<uint32_t>(phyY) * kPanelStride;
      for (int py = pyStart; py < pyEnd; ++py) {
        const uint8_t mask = static_cast<uint8_t>(0x80u >> (py & 7));
        if (black) row[py >> 3] &= static_cast<uint8_t>(~mask);
        else row[py >> 3] |= mask;
      }
    }
    return;
  }
  const int phyYStart = (r == 1u) ? (kPanelH - y1) : y0;
  const int phyYEnd = (r == 1u) ? (kPanelH - y0) : y1;
  const int phyXStart = (r == 1u) ? (kPanelW - x1) : x0;
  const int phyXEnd = (r == 1u) ? (kPanelW - x0) : x1;
  for (int phyY = phyYStart; phyY < phyYEnd; ++phyY) {
    uint8_t* row = fb + static_cast<uint32_t>(phyY) * kPanelStride;
    for (int phyX = phyXStart; phyX < phyXEnd; ++phyX) {
      const uint8_t mask = static_cast<uint8_t>(0x80u >> (phyX & 7));
      if (black) row[phyX >> 3] &= static_cast<uint8_t>(~mask);
      else row[phyX >> 3] |= mask;
    }
  }
}

inline void fillPillColor(uint8_t* msb, uint8_t* lsbOpt, int x, int y, int w, int h, int r,
                          uint8_t gray4, uint8_t rotIdx = 0) {
  if (!msb || w <= 0 || h <= 0) return;
  r = std::max(0, std::min(r, std::min(w, h) / 2));
  fillRectColor(msb, lsbOpt, x + r, y, w - 2 * r, h, gray4, rotIdx);
  fillRectColor(msb, lsbOpt, x, y + r, r, h - 2 * r, gray4, rotIdx);
  fillRectColor(msb, lsbOpt, x + w - r, y + r, r, h - 2 * r, gray4, rotIdx);
  const int r2 = r * r;
  for (int dy = 0; dy < r; ++dy) {
    for (int dx = 0; dx < r; ++dx) {
      const int ox = r - 1 - dx;
      const int oy = r - 1 - dy;
      if (ox * ox + oy * oy <= r2) {
        setPxColor(msb, lsbOpt, x + dx, y + dy, gray4, rotIdx);
        setPxColor(msb, lsbOpt, x + w - 1 - dx, y + dy, gray4, rotIdx);
        setPxColor(msb, lsbOpt, x + dx, y + h - 1 - dy, gray4, rotIdx);
        setPxColor(msb, lsbOpt, x + w - 1 - dx, y + h - 1 - dy, gray4, rotIdx);
      }
    }
  }
}

inline void fillPill(uint8_t* fb, int x, int y, int w, int h, int r, bool black, uint8_t rotIdx) {
  fillPillColor(fb, nullptr, x, y, w, h, r, black ? 0u : 3u, rotIdx);
}

inline void drawPillColor(uint8_t* msb, uint8_t* lsbOpt, int x, int y, int w, int h, int r,
                          int thickness, uint8_t gray4, uint8_t rotIdx = 0) {
  if (!msb || w <= 0 || h <= 0 || thickness <= 0) return;
  r = std::max(0, std::min(r, std::min(w, h) / 2));
  fillRectColor(msb, lsbOpt, x + r, y, w - 2 * r, thickness, gray4, rotIdx);
  fillRectColor(msb, lsbOpt, x + r, y + h - thickness, w - 2 * r, thickness, gray4, rotIdx);
  fillRectColor(msb, lsbOpt, x, y + r, thickness, h - 2 * r, gray4, rotIdx);
  fillRectColor(msb, lsbOpt, x + w - thickness, y + r, thickness, h - 2 * r, gray4, rotIdx);
  const int outerR2 = r * r;
  const int innerR = std::max(0, r - thickness);
  const int innerR2 = innerR * innerR;
  for (int dy = 0; dy < r; ++dy) {
    for (int dx = 0; dx < r; ++dx) {
      const int ox = r - 1 - dx;
      const int oy = r - 1 - dy;
      const int d2 = ox * ox + oy * oy;
      if (d2 <= outerR2 && d2 >= innerR2) {
        setPxColor(msb, lsbOpt, x + dx, y + dy, gray4, rotIdx);
        setPxColor(msb, lsbOpt, x + w - 1 - dx, y + dy, gray4, rotIdx);
        setPxColor(msb, lsbOpt, x + dx, y + h - 1 - dy, gray4, rotIdx);
        setPxColor(msb, lsbOpt, x + w - 1 - dx, y + h - 1 - dy, gray4, rotIdx);
      }
    }
  }
}

inline void drawPill(uint8_t* fb, int x, int y, int w, int h, int r, bool black, uint8_t rotIdx) {
  drawPillColor(fb, nullptr, x, y, w, h, r, 1, black ? 0u : 3u, rotIdx);
}

inline void fillCircleColor(uint8_t* msb, uint8_t* lsbOpt, int cx, int cy, int r,
                            uint8_t gray4, uint8_t rotIdx) {
  const int r2 = r * r;
  for (int dy = -r; dy <= r; ++dy) {
    for (int dx = -r; dx <= r; ++dx) {
      if (dx * dx + dy * dy <= r2) setPxColor(msb, lsbOpt, cx + dx, cy + dy, gray4, rotIdx);
    }
  }
}

inline void drawCircleColor(uint8_t* msb, uint8_t* lsbOpt, int cx, int cy, int r,
                            uint8_t gray4, uint8_t rotIdx) {
  int x = r, y = 0, err = 1 - x;
  while (x >= y) {
    setPxColor(msb, lsbOpt, cx + x, cy + y, gray4, rotIdx);
    setPxColor(msb, lsbOpt, cx + y, cy + x, gray4, rotIdx);
    setPxColor(msb, lsbOpt, cx - y, cy + x, gray4, rotIdx);
    setPxColor(msb, lsbOpt, cx - x, cy + y, gray4, rotIdx);
    setPxColor(msb, lsbOpt, cx - x, cy - y, gray4, rotIdx);
    setPxColor(msb, lsbOpt, cx - y, cy - x, gray4, rotIdx);
    setPxColor(msb, lsbOpt, cx + y, cy - x, gray4, rotIdx);
    setPxColor(msb, lsbOpt, cx + x, cy - y, gray4, rotIdx);
    ++y;
    if (err < 0) err += 2 * y + 1;
    else { --x; err += 2 * (y - x + 1); }
  }
}

inline void drawWeatherIconColor(uint8_t* msb, uint8_t* lsbOpt, int cx, int cy, uint8_t wmoCode,
                                 uint8_t gray4, uint8_t rotIdx) {
  if (wmoCode <= 1) {
    fillCircleColor(msb, lsbOpt, cx, cy, 5, gray4, rotIdx);
    for (int d = 7; d <= 10; ++d) {
      setPxColor(msb, lsbOpt, cx + d, cy, gray4, rotIdx);
      setPxColor(msb, lsbOpt, cx - d, cy, gray4, rotIdx);
      setPxColor(msb, lsbOpt, cx, cy + d, gray4, rotIdx);
      setPxColor(msb, lsbOpt, cx, cy - d, gray4, rotIdx);
    }
    for (int d = 5; d <= 7; ++d) {
      setPxColor(msb, lsbOpt, cx + d, cy + d, gray4, rotIdx);
      setPxColor(msb, lsbOpt, cx - d, cy - d, gray4, rotIdx);
      setPxColor(msb, lsbOpt, cx + d, cy - d, gray4, rotIdx);
      setPxColor(msb, lsbOpt, cx - d, cy + d, gray4, rotIdx);
    }
  } else if (wmoCode == 2) {
    drawCircleColor(msb, lsbOpt, cx - 4, cy - 4, 4, gray4, rotIdx);
    fillCircleColor(msb, lsbOpt, cx + 1, cy + 2, 5, gray4, rotIdx);
    fillCircleColor(msb, lsbOpt, cx + 6, cy + 3, 4, gray4, rotIdx);
    fillRectColor(msb, lsbOpt, cx - 3, cy + 3, 13, 5, gray4, rotIdx);
  } else if (wmoCode == 3 || wmoCode == 45 || wmoCode == 48) {
    fillCircleColor(msb, lsbOpt, cx - 4, cy, 4, gray4, rotIdx);
    fillCircleColor(msb, lsbOpt, cx + 1, cy - 2, 5, gray4, rotIdx);
    fillCircleColor(msb, lsbOpt, cx + 6, cy + 1, 4, gray4, rotIdx);
    fillRectColor(msb, lsbOpt, cx - 4, cy + 1, 14, 4, gray4, rotIdx);
    if (wmoCode >= 45) {
      fillRectColor(msb, lsbOpt, cx - 7, cy + 7, 14, 1, gray4, rotIdx);
      fillRectColor(msb, lsbOpt, cx - 5, cy + 10, 10, 1, gray4, rotIdx);
    }
  } else {
    fillCircleColor(msb, lsbOpt, cx - 4, cy - 3, 4, gray4, rotIdx);
    fillCircleColor(msb, lsbOpt, cx + 1, cy - 5, 5, gray4, rotIdx);
    fillCircleColor(msb, lsbOpt, cx + 6, cy - 2, 4, gray4, rotIdx);
    fillRectColor(msb, lsbOpt, cx - 4, cy - 2, 14, 4, gray4, rotIdx);
    for (int dx = -5; dx <= 5; dx += 5) {
      setPxColor(msb, lsbOpt, cx + dx, cy + 5, gray4, rotIdx);
      setPxColor(msb, lsbOpt, cx + dx - 1, cy + 6, gray4, rotIdx);
      setPxColor(msb, lsbOpt, cx + dx - 1, cy + 7, gray4, rotIdx);
      setPxColor(msb, lsbOpt, cx + dx - 2, cy + 8, gray4, rotIdx);
    }
  }
}

inline const char* wmoLabel(uint8_t wmoCode, bool en) {
  if (wmoCode == 0) return en ? "Clear" : "晴";
  if (wmoCode <= 2) return en ? "Partly Cloudy" : "多雲";
  if (wmoCode == 3) return en ? "Overcast" : "陰";
  if (wmoCode == 45 || wmoCode == 48) return en ? "Fog" : "霧";
  if ((wmoCode >= 51 && wmoCode <= 67) || (wmoCode >= 80 && wmoCode <= 82)) return en ? "Rain" : "雨";
  if (wmoCode >= 71 && wmoCode <= 77) return en ? "Snow" : "雪";
  if (wmoCode >= 95) return en ? "Storm" : "雷雨";
  return en ? "Cloudy" : "陰";
}

inline const sticky_cal_font::StickyCalGlyph* findGlyph(
    const sticky_cal_font::StickyCalFont& font, uint32_t cp) {
  int lo = 0;
  int hi = static_cast<int>(font.count) - 1;
  while (lo <= hi) {
    const int mid = lo + ((hi - lo) >> 1);
    const uint32_t midCp = font.glyphs[mid].codepoint;
    if (midCp == cp) return &font.glyphs[mid];
    if (midCp < cp) lo = mid + 1;
    else hi = mid - 1;
  }
  return nullptr;
}

inline int measureText(const sticky_cal_font::StickyCalFont& font, const char* txt) {
  if (!txt) return 0;
  int w = 0;
  const char* p = txt;
  while (*p) {
    const uint32_t cp = sticky_utf8::nextUtf8(p);
    const auto* g = findGlyph(font, cp);
    w += g ? g->xAdvance : (font.pxSize / 2);
  }
  return w;
}

inline void measureTextVBounds(const sticky_cal_font::StickyCalFont& font, const char* txt,
                               int& minTopOff, int& maxBotOff) {
  minTopOff = font.pxSize;
  maxBotOff = 0;
  if (!txt) {
    minTopOff = 0;
    maxBotOff = font.pxSize;
    return;
  }
  bool any = false;
  const char* p = txt;
  while (*p) {
    const uint32_t cp = sticky_utf8::nextUtf8(p);
    const auto* g = findGlyph(font, cp);
    if (g && g->h > 0) {
      minTopOff = std::min(minTopOff, static_cast<int>(g->yOffset));
      maxBotOff = std::max(maxBotOff, static_cast<int>(g->yOffset) + static_cast<int>(g->h));
      any = true;
    }
  }
  if (!any) {
    minTopOff = 0;
    maxBotOff = font.pxSize;
  }
}

inline void drawTextColor(uint8_t* msb, uint8_t* lsbOpt,
                          const sticky_cal_font::StickyCalFont& font,
                          int x, int y, const char* txt, uint8_t gray4 = 0u,
                          bool bold = false, uint8_t rotIdx = 0) {
  if (!msb || !txt) return;
  int cx = x;
  const char* p = txt;
  while (*p) {
    const uint32_t cp = sticky_utf8::nextUtf8(p);
    const auto* g = findGlyph(font, cp);
    if (!g) {
      cx += font.pxSize / 2;
      continue;
    }
    const int stride = (g->w + 7) >> 3;
    const uint8_t* bmp = font.bitmap + g->offset;
    const int gx = cx + g->xOffset;
    const int gy = y + g->yOffset;
    for (int row = 0; row < g->h; ++row) {
      const uint8_t* rptr = bmp + row * stride;
      for (int col = 0; col < g->w; ++col) {
        if (pgm_read_byte(rptr + (col >> 3)) & (0x80u >> (col & 7))) {
          setPxColor(msb, lsbOpt, gx + col, gy + row, gray4, rotIdx);
          if (bold) setPxColor(msb, lsbOpt, gx + col + 1, gy + row, gray4, rotIdx);
        }
      }
    }
    cx += g->xAdvance;
  }
}

inline void drawText(uint8_t* fb, const sticky_cal_font::StickyCalFont& font,
                     int x, int y, const char* txt, bool black = true, bool bold = false,
                     uint8_t rotIdx = 0) {
  drawTextColor(fb, nullptr, font, x, y, txt, black ? 0u : 3u, bold, rotIdx);
}

inline void drawCenteredTextColor(uint8_t* msb, uint8_t* lsbOpt,
                                  const sticky_cal_font::StickyCalFont& font,
                                  int centerX, int y, const char* txt, uint8_t gray4 = 0u,
                                  bool bold = false, uint8_t rotIdx = 0) {
  drawTextColor(msb, lsbOpt, font, centerX - measureText(font, txt) / 2, y, txt, gray4, bold, rotIdx);
}

inline void drawCenteredText(uint8_t* fb, const sticky_cal_font::StickyCalFont& font,
                             int centerX, int y, const char* txt, bool black = true, bool bold = false,
                             uint8_t rotIdx = 0) {
  drawCenteredTextColor(fb, nullptr, font, centerX, y, txt, black ? 0u : 3u, bold, rotIdx);
}

inline void drawCenteredTextInBoxColor(uint8_t* msb, uint8_t* lsbOpt,
                                       const sticky_cal_font::StickyCalFont& font,
                                       int bx, int by, int bw, int bh, const char* txt,
                                       uint8_t gray4, bool bold, uint8_t rotIdx) {
  int minTop = 0, maxBot = font.pxSize;
  measureTextVBounds(font, txt, minTop, maxBot);
  const int textY = by + (bh - (minTop + maxBot)) / 2;
  drawCenteredTextColor(msb, lsbOpt, font, bx + bw / 2, textY, txt, gray4, bold, rotIdx);
}

inline int daysInMonth(int year, int month1To12) {
  static constexpr int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (month1To12 < 1 || month1To12 > 12) return 30;
  int d = kDays[month1To12 - 1];
  if (month1To12 == 2 && ((year % 4 == 0 && year % 100 != 0) || (year % 400 == 0))) {
    d = 29;
  }
  return d;
}

inline int firstDayWeekdaySun0(int year, int month1To12) {
  static constexpr int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  int y = year;
  if (month1To12 < 3) y -= 1;
  return (y + y / 4 - y / 100 + y / 400 + t[month1To12 - 1] + 1) % 7;
}

}  // namespace detail

#if STICKY_CAL_HAS_WIRE
inline bool readCurrentLocalTm(TwoWire& sensorBus, struct tm& outTm, uint32_t* outEpoch = nullptr,
                               const char* defaultTz = "Asia/Taipei") {
#ifdef STICKY_TIMEZONE
  sticky_time::ensureTimeZoneApplied(STICKY_TIMEZONE);
#else
  sticky_time::ensureTimeZoneApplied(defaultTz);
#endif
  const time_t pcfEp = sticky_time::syncSystemClockFromPcf8563(sensorBus);
  const time_t ep = (pcfEp >= sticky_time::kMinValidEpoch) ? pcfEp : ::time(nullptr);
  if (outEpoch) *outEpoch = (ep >= sticky_time::kMinValidEpoch) ? static_cast<uint32_t>(ep) : 0u;
  if (ep < sticky_time::kMinValidEpoch) return false;
  return localtime_r(&ep, &outTm) != nullptr;
}
#endif

inline uint64_t computeSleepUsToNextMidnight(uint32_t nowEp) {
  if (nowEp < static_cast<uint32_t>(sticky_time::kMinValidEpoch)) {
    return 12ULL * 3600ULL * 1000000ULL;
  }
  time_t t = static_cast<time_t>(nowEp);
  struct tm loc{};
  if (!localtime_r(&t, &loc)) {
    return 12ULL * 3600ULL * 1000000ULL;
  }
  const int secOfDay = loc.tm_hour * 3600 + loc.tm_min * 60 + loc.tm_sec;
  int remainSec = 86400 - secOfDay + 30;
  if (remainSec > 86400 + 60) remainSec = 86400 + 30;
  if (remainSec < 60) remainSec = 60;
  return static_cast<uint64_t>(remainSec) * 1000000ULL;
}

struct CalendarFooterTelemetry {
  float tempC = NAN;
  float humPct = NAN;
  int batPct = -1;
  bool charging = false;
};

// Render Frameless 4-Grayscale Editorial Sleep Calendar directly into 800x480 MSB (+ optional LSB) plane(s)
// supporting both Portrait (0/180) and Landscape (90/270) active orientations.
inline void renderStyle2CalendarGray4(uint8_t* panelFb, uint8_t* lsbOpt, const struct tm* locOpt,
                                      const CalendarFooterTelemetry* telemOpt = nullptr) {
  if (!panelFb) return;
  static constexpr uint8_t kG3 = 0u;
  static constexpr uint8_t kG2 = 1u;
  static constexpr uint8_t kG1 = 2u;
  static constexpr uint8_t kG0 = 3u;

  memset(panelFb, 0xFF, kFrameBytes);
  if (lsbOpt) memset(lsbOpt, 0xFF, kFrameBytes);

  const bool en = sticky_i18n::isEn();
  const uint8_t rotIdx = sticky_prefs::resolveInitialRotation(sticky_prefs::getRotationMode());
  const bool land = (rotIdx & 1u) != 0u;

  struct tm loc{};
  bool valid = false;
  time_t nowEp = ::time(nullptr);
  if (locOpt && (locOpt->tm_year + 1900) >= 2024) {
    loc = *locOpt;
    valid = true;
  } else if (nowEp >= sticky_time::kMinValidEpoch && localtime_r(&nowEp, &loc)) {
    valid = true;
  }

  if (!valid) {
    detail::drawCenteredTextColor(panelFb, lsbOpt, sticky_cal_font::kCalFont30,
                                  land ? 400 : 240, land ? 210 : 360,
                                  en ? "CALENDAR" : "日曆", kG3, true, rotIdx);
    return;
  }

  const int year = loc.tm_year + 1900;
  const int month = loc.tm_mon + 1;
  const int mday = loc.tm_mday;
  const int wday = ((loc.tm_wday % 7) + 7) % 7;
  const uint32_t curYm = static_cast<uint32_t>(year * 100 + month);

  sticky_prefs::HolidayCache hol{};
  const bool hasHolMonth = sticky_prefs::getHolidayCache(hol) && (hol.ym == curYm);
  const bool todayIsHoliday =
      hasHolMonth && (mday >= 1 && mday <= 31) && ((hol.mask & (1u << (mday - 1))) != 0);

  sticky_prefs::WeatherCache wth{};
  const bool hasFreshWeather = sticky_prefs::getWeatherCache(wth) &&
                               nowEp >= sticky_time::kMinValidEpoch &&
                               static_cast<uint32_t>(nowEp) >= wth.ts &&
                               (static_cast<uint32_t>(nowEp) - wth.ts) <= kWeatherMaxAgeSec;

  static constexpr const char* kWeekdaysZh[7] = {
      "星期日", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六"};
  static constexpr const char* kWeekdaysEn[7] = {
      "SUNDAY", "MONDAY", "TUESDAY", "WEDNESDAY", "THURSDAY", "FRIDAY", "SATURDAY"};
  static constexpr const char* kMonthsEn[12] = {
      "JANUARY", "FEBRUARY", "MARCH", "APRIL", "MAY", "JUNE",
      "JULY", "AUGUST", "SEPTEMBER", "OCTOBER", "NOVEMBER", "DECEMBER"};
  static constexpr const char* kGridColsZh[7] = {"日", "一", "二", "三", "四", "五", "六"};
  static constexpr const char* kGridColsEn[7] = {"SU", "MO", "TU", "WE", "TH", "FR", "SA"};

  char ymStr[32];
  if (en) {
    snprintf(ymStr, sizeof(ymStr), "%04d · %s", year, kMonthsEn[(month - 1) % 12]);
  } else {
    snprintf(ymStr, sizeof(ymStr), "%04d 年 %d 月", year, month);
  }
  const char* wdLabel = en ? kWeekdaysEn[wday] : kWeekdaysZh[wday];
  char dayNum[8];
  snprintf(dayNum, sizeof(dayNum), "%d", mday);

  const auto lunar = sticky_lunar::gregorianToLunar(year, month, mday);
  char lunarBuf[32] = "";
  if (en) sticky_lunar::formatLunarEn(lunar, lunarBuf, sizeof(lunarBuf));
  else sticky_lunar::formatLunarZh(lunar, lunarBuf, sizeof(lunarBuf));

  char metaLine[72] = "";
  if (todayIsHoliday) {
    const char* hLbl = (hol.todayDay == mday && hol.label[0] != '\0') ? hol.label
                                                                      : (en ? "Holiday" : "國定假日");
    if (lunarBuf[0] != '\0') {
      snprintf(metaLine, sizeof(metaLine), en ? "%s · %s" : "%s · 休 %s", lunarBuf, hLbl);
    } else {
      snprintf(metaLine, sizeof(metaLine), en ? "%s" : "休 %s", hLbl);
    }
  } else if (lunarBuf[0] != '\0') {
    snprintf(metaLine, sizeof(metaLine), "%s · %s", lunarBuf, kMonthsEn[(month - 1) % 12]);
  } else {
    snprintf(metaLine, sizeof(metaLine), "%s %d, %04d", kMonthsEn[(month - 1) % 12], mday, year);
  }

  char wLine[56] = "";
  if (hasFreshWeather) {
    const int tMin = (wth.tMin10 + (wth.tMin10 >= 0 ? 5 : -5)) / 10;
    const int tMax = (wth.tMax10 + (wth.tMax10 >= 0 ? 5 : -5)) / 10;
    const char* wLbl = detail::wmoLabel(wth.wmoCode, en);
    if (wth.pop >= 20) {
      snprintf(wLine, sizeof(wLine), "%s  %d°~%d°  ·  %u%%", wLbl, tMin, tMax,
               static_cast<unsigned>(wth.pop));
    } else {
      snprintf(wLine, sizeof(wLine), "%s  %d°~%d°", wLbl, tMin, tMax);
    }
  }

  const int totalDays = detail::daysInMonth(year, month);
  const int firstWday = detail::firstDayWeekdaySun0(year, month);
  const int rowsUsed = std::min(6, std::max(5, (firstWday + totalDays + 6) / 7));

  int gridX = 30;
  int colW = 60;
  int hdrY = 382;
  int rowStartY = 424;
  int rowH = (rowsUsed <= 5) ? 58 : 50;

  char envLeft[40] = "";
  char batRight[24] = "";
  if (telemOpt) {
    const bool hasT = std::isfinite(telemOpt->tempC) && telemOpt->tempC > -40.0f && telemOpt->tempC < 85.0f;
    const bool hasH = std::isfinite(telemOpt->humPct) && telemOpt->humPct >= 0.0f && telemOpt->humPct <= 100.0f;
    if (hasT && hasH) {
      snprintf(envLeft, sizeof(envLeft), en ? "In %.1f°C · %.0f%%" : "室內 %.1f°C · %.0f%%",
               telemOpt->tempC, telemOpt->humPct);
    } else if (hasT) {
      snprintf(envLeft, sizeof(envLeft), en ? "In %.1f°C" : "室內 %.1f°C", telemOpt->tempC);
    }
    if (telemOpt->batPct >= 0 && telemOpt->batPct <= 100) {
      snprintf(batRight, sizeof(batRight), en ? "Bat %d%%%s" : "電量 %d%%%s",
               telemOpt->batPct, telemOpt->charging ? (en ? "+" : "充") : "");
    }
  }

  if (!land) {
    // Portrait layout (480x800)
    detail::drawTextColor(panelFb, lsbOpt, sticky_cal_font::kCalFont30, 32, 34, ymStr, kG3, true, rotIdx);
    const int pillW = en ? 168 : 136;
    const int pillH = en ? 40 : 46;
    const int pillX = 480 - 32 - pillW;
    detail::fillPillColor(panelFb, lsbOpt, pillX, 28, pillW, pillH, 10, kG3, rotIdx);
    detail::drawCenteredTextInBoxColor(
        panelFb, lsbOpt, en ? sticky_cal_font::kCalFont22 : sticky_cal_font::kCalFont30,
        pillX, 28, pillW, pillH, wdLabel, kG0, !en, rotIdx);
    detail::fillRectColor(panelFb, lsbOpt, 32, 86, 416, 1, kG3, rotIdx);

    detail::drawCenteredTextColor(panelFb, lsbOpt, sticky_cal_font::kCalFont148, 240, 100, dayNum, kG3, true, rotIdx);
    detail::drawCenteredTextColor(panelFb, lsbOpt, sticky_cal_font::kCalFont22, 240, 276, metaLine,
                                  kG3, todayIsHoliday, rotIdx);
    if (hasFreshWeather) {
      const int txtW = detail::measureText(sticky_cal_font::kCalFont22, wLine);
      const int iconGap = 28;
      const int startX = 240 - (iconGap + txtW) / 2;
      detail::drawWeatherIconColor(panelFb, lsbOpt, startX + 10, 326, wth.wmoCode, kG3, rotIdx);
      detail::drawTextColor(panelFb, lsbOpt, sticky_cal_font::kCalFont22, startX + iconGap, 314, wLine, kG3, false, rotIdx);
    }
    detail::fillRectColor(panelFb, lsbOpt, 32, 360, 416, 1, kG3, rotIdx);

    // Bottom footer: Indoor Temp/Hum (left) + Battery % (right) — no duplicate lunar or "OK"
    const int footDivY = 738;
    detail::fillRectColor(panelFb, lsbOpt, 32, footDivY, 416, 1, kG3, rotIdx);
    if (envLeft[0] != '\0') {
      detail::drawTextColor(panelFb, lsbOpt, sticky_cal_font::kCalFont22, 34, footDivY + 14, envLeft, kG3, false, rotIdx);
    } else {
      char dateFallback[24];
      snprintf(dateFallback, sizeof(dateFallback), "%04d.%02d.%02d", year, month, mday);
      detail::drawTextColor(panelFb, lsbOpt, sticky_cal_font::kCalFont22, 34, footDivY + 14, dateFallback, kG3, false, rotIdx);
    }
    if (batRight[0] != '\0') {
      const int brW = detail::measureText(sticky_cal_font::kCalFont22, batRight);
      detail::drawTextColor(panelFb, lsbOpt, sticky_cal_font::kCalFont22, 448 - brW, footDivY + 14, batRight, kG3, false, rotIdx);
    }
  } else {
    // Landscape editorial two-column layout (800x480)
    detail::drawTextColor(panelFb, lsbOpt, sticky_cal_font::kCalFont30, 28, 26, ymStr, kG3, true, rotIdx);
    detail::fillRectColor(panelFb, lsbOpt, 28, 72, 314, 1, kG3, rotIdx);

    const int pillW = en ? 168 : 136;
    const int pillH = en ? 38 : 44;
    const int pillX = 186 - pillW / 2;
    detail::fillPillColor(panelFb, lsbOpt, pillX, 84, pillW, pillH, 10, kG3, rotIdx);
    detail::drawCenteredTextInBoxColor(
        panelFb, lsbOpt, en ? sticky_cal_font::kCalFont22 : sticky_cal_font::kCalFont30,
        pillX, 84, pillW, pillH, wdLabel, kG0, !en, rotIdx);

    detail::drawCenteredTextColor(panelFb, lsbOpt, sticky_cal_font::kCalFont148, 186, 138, dayNum, kG3, true, rotIdx);
    detail::drawCenteredTextColor(panelFb, lsbOpt, sticky_cal_font::kCalFont22, 186, 320, metaLine,
                                  kG3, todayIsHoliday, rotIdx);

    // Bottom-left summary under divider: weather + Indoor Temp/Hum & Battery % (no "OK")
    detail::fillRectColor(panelFb, lsbOpt, 28, 366, 314, 1, kG3, rotIdx);
    char footTelem[84] = "";
    if (envLeft[0] != '\0' && batRight[0] != '\0') {
      snprintf(footTelem, sizeof(footTelem), "%s  ·  %s", envLeft, batRight);
    } else if (envLeft[0] != '\0') {
      snprintf(footTelem, sizeof(footTelem), "%s", envLeft);
    } else if (batRight[0] != '\0') {
      snprintf(footTelem, sizeof(footTelem), "%s", batRight);
    } else {
      snprintf(footTelem, sizeof(footTelem), "%04d.%02d.%02d", year, month, mday);
    }
    if (hasFreshWeather) {
      const int txtW = detail::measureText(sticky_cal_font::kCalFont22, wLine);
      const int iconGap = 28;
      const int startX = 186 - (iconGap + txtW) / 2;
      detail::drawWeatherIconColor(panelFb, lsbOpt, startX + 10, 392, wth.wmoCode, kG3, rotIdx);
      detail::drawTextColor(panelFb, lsbOpt, sticky_cal_font::kCalFont22, startX + iconGap, 380, wLine, kG3, false, rotIdx);
      detail::drawCenteredTextColor(panelFb, lsbOpt, sticky_cal_font::kCalFont22, 186, 414, footTelem, kG3, false, rotIdx);
    } else {
      detail::drawCenteredTextColor(panelFb, lsbOpt, sticky_cal_font::kCalFont22, 186, 396, footTelem, kG3, false, rotIdx);
    }

    detail::fillRectColor(panelFb, lsbOpt, 362, 26, 1, 428, kG3, rotIdx);
    gridX = 384;
    colW = 55;   // 7 * 55 = 385 -> right edge 769
    hdrY = 30;
    rowStartY = 74;
    rowH = (rowsUsed <= 5) ? 68 : 58;
  }

  // Full-height G1 weekend vertical columns (Sun=0, Sat=6)
  const int bandTop = hdrY - 6;
  const int bandH = (rowStartY + rowsUsed * rowH) - bandTop - 4;
  detail::fillPillColor(panelFb, lsbOpt, gridX + 3, bandTop, colW - 6, bandH, 10, kG1, rotIdx);
  detail::fillPillColor(panelFb, lsbOpt, gridX + 6 * colW + 3, bandTop, colW - 6, bandH, 10, kG1, rotIdx);

  for (int c = 0; c < 7; ++c) {
    const int cx = gridX + c * colW + colW / 2;
    const char* colTxt = en ? kGridColsEn[c] : kGridColsZh[c];
    const bool isWknd = (c == 0 || c == 6);
    detail::drawCenteredTextColor(panelFb, lsbOpt, sticky_cal_font::kCalFont22, cx, hdrY, colTxt,
                                  kG3, isWknd, rotIdx);
  }
  detail::fillRectColor(panelFb, lsbOpt, gridX + 4, rowStartY - 8, colW * 7 - 8, 1, kG3, rotIdx);

  for (int d = 1; d <= totalDays; ++d) {
    const int slot = firstWday + (d - 1);
    const int row = slot / 7;
    const int col = slot % 7;
    if (row >= 6) break;

    const int cellX = gridX + col * colW;
    const int cellY = rowStartY + row * rowH;
    const int boxX = cellX + 5;
    const int boxY = cellY + 4;
    const int boxW = colW - 10;
    const int boxH = rowH - 8;
    const bool isHoliday = hasHolMonth && ((hol.mask & (1u << (d - 1))) != 0);
    const bool isWknd = (col == 0 || col == 6);
    char dStr[4];
    snprintf(dStr, sizeof(dStr), "%d", d);

    if (d == mday) {
      detail::fillPillColor(panelFb, lsbOpt, boxX, boxY, boxW, boxH, 10, kG3, rotIdx);
      detail::drawCenteredTextInBoxColor(panelFb, lsbOpt, sticky_cal_font::kCalFont22,
                                         boxX, boxY, boxW, boxH, dStr, kG0, true, rotIdx);
    } else if (isHoliday) {
      detail::fillPillColor(panelFb, lsbOpt, boxX, boxY, boxW, boxH, 10, kG0, rotIdx);
      detail::drawPillColor(panelFb, lsbOpt, boxX, boxY, boxW, boxH, 10, 2, kG3, rotIdx);
      detail::drawCenteredTextInBoxColor(panelFb, lsbOpt, sticky_cal_font::kCalFont22,
                                         boxX, boxY, boxW, boxH, dStr, kG3, true, rotIdx);
    } else {
      detail::drawCenteredTextInBoxColor(panelFb, lsbOpt, sticky_cal_font::kCalFont22,
                                         boxX, boxY, boxW, boxH, dStr, kG3, isWknd, rotIdx);
    }
  }
}

inline void renderStyle2Calendar(uint8_t* panelFb, const struct tm* locOpt,
                                 const CalendarFooterTelemetry* telemOpt = nullptr) {
  renderStyle2CalendarGray4(panelFb, nullptr, locOpt, telemOpt);
}

}  // namespace sticky_sleep_calendar
