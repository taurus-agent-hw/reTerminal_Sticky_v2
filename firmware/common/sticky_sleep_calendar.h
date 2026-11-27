#pragma once

// Shared Style-2 Sleep Calendar renderer (480x800 portrait into 48000B 1-bit panel framebuffer)
// and daily midnight wake-up scheduler for Deep Sleep across ota_0, ota_1, and ota_2.

#if __has_include(<Wire.h>)
#include <Wire.h>
#define STICKY_CAL_HAS_WIRE 1
#else
#define STICKY_CAL_HAS_WIRE 0
#endif
#include <algorithm>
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
#include "sticky_time.h"
#include "sticky_utf8.h"

namespace sticky_sleep_calendar {

static constexpr int kPortW = 480;
static constexpr int kPortH = 800;
static constexpr int kPanelW = 800;
static constexpr int kPanelH = 480;
static constexpr int kPanelStride = kPanelW / 8;  // 100
static constexpr size_t kFrameBytes = 48000u;

namespace detail {

inline void setPx(uint8_t* fb, int x, int y, bool black) {
  if (!fb || x < 0 || x >= kPortW || y < 0 || y >= kPortH) return;
  const int phyX = y;
  const int phyY = (kPanelH - 1) - x;
  const uint32_t idx = static_cast<uint32_t>(phyY) * kPanelStride + (phyX >> 3);
  const uint8_t mask = static_cast<uint8_t>(0x80u >> (phyX & 7));
  if (black) {
    fb[idx] &= static_cast<uint8_t>(~mask);
  } else {
    fb[idx] |= mask;
  }
}

inline void fillRect(uint8_t* fb, int x, int y, int w, int h, bool black) {
  if (!fb || w <= 0 || h <= 0) return;
  const int x0 = std::max(0, x);
  const int y0 = std::max(0, y);
  const int x1 = std::min(kPortW, x + w);
  const int y1 = std::min(kPortH, y + h);
  for (int px = x0; px < x1; ++px) {
    const int phyY = (kPanelH - 1) - px;
    uint8_t* row = fb + static_cast<uint32_t>(phyY) * kPanelStride;
    for (int py = y0; py < y1; ++py) {
      const uint8_t mask = static_cast<uint8_t>(0x80u >> (py & 7));
      if (black) row[py >> 3] &= static_cast<uint8_t>(~mask);
      else row[py >> 3] |= mask;
    }
  }
}

inline void drawRect(uint8_t* fb, int x, int y, int w, int h, int t, bool black) {
  fillRect(fb, x, y, w, t, black);
  fillRect(fb, x, y + h - t, w, t, black);
  fillRect(fb, x, y, t, h, black);
  fillRect(fb, x + w - t, y, t, h, black);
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

inline void drawText(uint8_t* fb, const sticky_cal_font::StickyCalFont& font,
                     int x, int y, const char* txt, bool black = true, bool bold = false) {
  if (!fb || !txt) return;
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
          setPx(fb, gx + col, gy + row, black);
          if (bold) setPx(fb, gx + col + 1, gy + row, black);
        }
      }
    }
    cx += g->xAdvance;
  }
}

inline void drawCenteredText(uint8_t* fb, const sticky_cal_font::StickyCalFont& font,
                             int centerX, int y, const char* txt, bool black = true, bool bold = false) {
  drawText(fb, font, centerX - measureText(font, txt) / 2, y, txt, black, bold);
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
  // Sakamoto's algorithm -> 0=Sun..6=Sat
  static constexpr int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  int y = year;
  if (month1To12 < 3) y -= 1;
  return (y + y / 4 - y / 100 + y / 400 + t[month1To12 - 1] + 1) % 7;
}

}  // namespace detail

#if STICKY_CAL_HAS_WIRE
// Sync system TZ & wall clock from PCF8563, then populate local struct tm.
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

// Compute sleep duration (in microseconds) until next local 00:00:30 to advance calendar once/day.
// Guards against early internal RC-oscillator drift (wake in 23:45..23:59 -> short hop past midnight).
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
  // Target 00:00:30 next day (+30s margin past midnight).
  // Minimum 60s avoids rapid loops if called right around midnight.
  int remainSec = 86400 - secOfDay + 30;
  if (remainSec > 86400 + 60) remainSec = 86400 + 30;
  if (remainSec < 60) remainSec = 60;
  return static_cast<uint64_t>(remainSec) * 1000000ULL;
}

// Render Style-2 Calendar (Giant Today + Clean 7x6 Monthly Grid, zero clocks/stats/notices)
// directly into an 800x480 1-bit MSB panel framebuffer.
inline void renderStyle2Calendar(uint8_t* panelFb, const struct tm* locOpt) {
  if (!panelFb) return;
  memset(panelFb, 0xFF, kFrameBytes);

  const bool en = sticky_i18n::isEn();

  struct tm loc{};
  bool valid = false;
  if (locOpt && (locOpt->tm_year + 1900) >= 2024) {
    loc = *locOpt;
    valid = true;
  } else {
    time_t now = ::time(nullptr);
    if (now >= sticky_time::kMinValidEpoch && localtime_r(&now, &loc)) {
      valid = true;
    }
  }

  // Minimalist outer border
  detail::drawRect(panelFb, 20, 20, 440, 760, 2, true);

  if (!valid) {
    detail::drawCenteredText(panelFb, sticky_cal_font::kCalFont30, 240, 360,
                             en ? "CALENDAR" : "日曆待對時", true, true);
    return;
  }

  const int year = loc.tm_year + 1900;
  const int month = loc.tm_mon + 1;
  const int mday = loc.tm_mday;
  const int wday = ((loc.tm_wday % 7) + 7) % 7;

  static constexpr const char* kWeekdaysZh[7] = {
      "星期日", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六"};
  static constexpr const char* kWeekdaysEn[7] = {
      "SUNDAY", "MONDAY", "TUESDAY", "WEDNESDAY", "THURSDAY", "FRIDAY", "SATURDAY"};
  static constexpr const char* kMonthsEn[12] = {
      "JANUARY", "FEBRUARY", "MARCH", "APRIL", "MAY", "JUNE",
      "JULY", "AUGUST", "SEPTEMBER", "OCTOBER", "NOVEMBER", "DECEMBER"};
  static constexpr const char* kGridColsZh[7] = {"日", "一", "二", "三", "四", "五", "六"};
  static constexpr const char* kGridColsEn[7] = {"SU", "MO", "TU", "WE", "TH", "FR", "SA"};

  // Top Header Band (Year/Month on left, inverted Weekday badge on right)
  char ymStr[32];
  if (en) {
    snprintf(ymStr, sizeof(ymStr), "%04d · %s", year, kMonthsEn[(month - 1) % 12]);
  } else {
    snprintf(ymStr, sizeof(ymStr), "%04d 年 %d 月", year, month);
  }
  detail::drawText(panelFb, sticky_cal_font::kCalFont30, 38, 46, ymStr, true, true);

  const char* wdLabel = en ? kWeekdaysEn[wday] : kWeekdaysZh[wday];
  const int pillW = en ? 168 : 132;
  const int pillX = 460 - 18 - pillW;
  detail::fillRect(panelFb, pillX, 38, pillW, 44, true);
  detail::drawCenteredText(panelFb, en ? sticky_cal_font::kCalFont22 : sticky_cal_font::kCalFont30,
                           pillX + pillW / 2, en ? 48 : 44, wdLabel, false, !en);

  detail::fillRect(panelFb, 36, 98, 408, 2, true);

  // Hero Center: Giant Today Day Number + Crisp Month/Weekday subtitle
  char dayNum[8];
  snprintf(dayNum, sizeof(dayNum), "%d", mday);
  detail::drawCenteredText(panelFb, sticky_cal_font::kCalFont148, 240, 128, dayNum, true, true);

  char subLine[48];
  if (en) {
    snprintf(subLine, sizeof(subLine), "%s %d, %04d", kMonthsEn[(month - 1) % 12], mday, year);
  } else {
    snprintf(subLine, sizeof(subLine), "%s  %04d-%02d-%02d", kMonthsEn[(month - 1) % 12], year, month, mday);
  }
  detail::drawCenteredText(panelFb, sticky_cal_font::kCalFont22, 240, 304, subLine, true, false);

  detail::fillRect(panelFb, 36, 350, 408, 2, true);

  // Monthly 7x6 Calendar Grid
  constexpr int gridX = 32;
  constexpr int gridW = 416;
  constexpr int colW = gridW / 7;  // 59 px -> 7*59 = 413
  constexpr int hdrY = 368;
  constexpr int rowStartY = 416;
  constexpr int rowH = 56;

  for (int c = 0; c < 7; ++c) {
    const int cx = gridX + c * colW + colW / 2;
    const char* colTxt = en ? kGridColsEn[c] : kGridColsZh[c];
    detail::drawCenteredText(panelFb, sticky_cal_font::kCalFont22, cx, hdrY, colTxt, true, c == 0 || c == 6);
  }
  detail::fillRect(panelFb, gridX, rowStartY - 8, colW * 7, 1, true);

  const int totalDays = detail::daysInMonth(year, month);
  const int firstWday = detail::firstDayWeekdaySun0(year, month);

  for (int d = 1; d <= totalDays; ++d) {
    const int slot = firstWday + (d - 1);
    const int row = slot / 7;
    const int col = slot % 7;
    if (row >= 6) break;

    const int cellX = gridX + col * colW;
    const int cellY = rowStartY + row * rowH;
    const int cx = cellX + colW / 2;
    char dStr[4];
    snprintf(dStr, sizeof(dStr), "%d", d);

    if (d == mday) {
      detail::fillRect(panelFb, cellX + 4, cellY + 4, colW - 8, rowH - 10, true);
      detail::drawCenteredText(panelFb, sticky_cal_font::kCalFont22, cx, cellY + 14, dStr, false, true);
    } else {
      detail::drawCenteredText(panelFb, sticky_cal_font::kCalFont22, cx, cellY + 14, dStr, true, col == 0 || col == 6);
      if (col == 0 || col == 6) {
        // Subtle dot marker below weekend numbers so Saturday/Sunday scan cleanly in 1-bit B/W
        detail::fillRect(panelFb, cx - 2, cellY + rowH - 13, 4, 2, true);
      }
    }
  }
}

}  // namespace sticky_sleep_calendar
