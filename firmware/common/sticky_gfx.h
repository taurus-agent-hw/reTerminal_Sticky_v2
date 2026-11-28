#pragma once

#include <FreeInkDisplay.h>
#include <esp_heap_caps.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

#include "sticky_fonts.h"
#include "sticky_ui_theme.h"
#include "sticky_utf8.h"

namespace sticky_gfx {

constexpr int kPortW = 480;
constexpr int kPortH = 800;
constexpr int kPanelW = 800;
constexpr int kPanelH = 480;
constexpr int kPanelStride = kPanelW / 8;  // 100 bytes/row
constexpr size_t kFrameBytes = static_cast<size_t>(kPanelStride) * kPanelH;  // 48000 bytes

inline void panelNormToLogical(float nx, float ny, int& outX, int& outY, uint8_t rotIdx = 0) {
  int phyX = static_cast<int>(nx * kPanelW);
  int phyY = static_cast<int>(ny * kPanelH);
  phyX = std::max(0, std::min(kPanelW - 1, phyX));
  phyY = std::max(0, std::min(kPanelH - 1, phyY));
  switch (rotIdx & 3u) {
    case 1:  // 90 deg CW Landscape (800x480)
      outX = (kPanelW - 1) - phyX;
      outY = (kPanelH - 1) - phyY;
      break;
    case 2:  // 180 deg Portrait Inverted (480x800)
      outX = phyY;
      outY = (kPanelW - 1) - phyX;
      break;
    case 3:  // 270 deg CW Landscape (800x480)
      outX = phyX;
      outY = phyY;
      break;
    case 0:  // 0 deg Portrait Upright (480x800)
    default:
      outX = (kPanelH - 1) - phyY;
      outY = phyX;
      break;
  }
}

inline void panelNormToPortrait(float nx, float ny, int& outX, int& outY, bool flip180 = false) {
  panelNormToLogical(nx, ny, outX, outY, flip180 ? 2u : 0u);
}

class Canvas {
 public:
  explicit Canvas(freeink::FreeInkDisplay& disp) : disp_(disp) {}
  ~Canvas() {
    if (lsb_) {
      free(lsb_);
      lsb_ = nullptr;
    }
  }

  void setRotation(uint8_t rotIdx) { rot_ = static_cast<uint8_t>(rotIdx & 3u); }
  uint8_t rotation() const { return rot_; }
  void setFlip180(bool flipped) { rot_ = flipped ? 2u : 0u; }
  bool isFlip180() const { return rot_ == 2u; }
  bool isLandscape() const { return (rot_ & 1u) != 0u; }
  int width() const { return isLandscape() ? kPanelW : kPortW; }
  int height() const { return isLandscape() ? kPanelH : kPortH; }

  // Allocate companion 48KB LSB plane in PSRAM so true 4-Grayscale renders can run without sacrificing SRAM.
  bool enableGray4() {
    if (!lsb_) {
      lsb_ = static_cast<uint8_t*>(heap_caps_malloc(kFrameBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
      if (!lsb_) lsb_ = static_cast<uint8_t*>(malloc(kFrameBytes));
    }
    if (lsb_) {
      memset(lsb_, 0xFF, kFrameBytes);
      grayEnabled_ = true;
      return true;
    }
    return false;
  }
  bool hasGray4() const { return grayEnabled_ && lsb_ != nullptr; }
  const uint8_t* lsbBuffer() const { return lsb_; }

  void clear(bool white = true) const {
    const uint8_t fill = white ? 0xFF : 0x00;
    disp_.clearScreen(fill);
    if (lsb_) memset(lsb_, fill, kFrameBytes);
  }

  void clearColor(uint8_t gray4) const {
    const uint8_t msbFill = (gray4 >= 2) ? 0xFF : 0x00;
    const uint8_t lsbFill = (gray4 & 1u) ? 0xFF : 0x00;
    disp_.clearScreen(msbFill);
    if (lsb_) memset(lsb_, lsbFill, kFrameBytes);
  }

  inline void setPixelColor(int x, int y, uint8_t gray4) const {
    const int cw = width();
    const int ch = height();
    if (x < 0 || x >= cw || y < 0 || y >= ch) return;
    uint8_t* fb = disp_.getFrameBuffer();
    if (!fb) return;
    int phyX = 0;
    int phyY = 0;
    switch (rot_) {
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

    if (grayEnabled_ && lsb_) {
      // Map logical GrayColor -> Sticky 0xFA OTP wire bits (0b01=LightGray, 0b10=DarkGray)
      const uint8_t hwGray = sticky_ui_theme::toStickyGrayWire(gray4);
      if ((hwGray & 2u) == 0u) fb[idx] &= static_cast<uint8_t>(~mask);
      else fb[idx] |= mask;
      if ((hwGray & 1u) == 0u) lsb_[idx] &= static_cast<uint8_t>(~mask);
      else lsb_[idx] |= mask;
    } else {
      // 1-bit spatial ordered dither when LSB plane is disabled
      bool black = (gray4 == sticky_ui_theme::G3);
      if (gray4 == sticky_ui_theme::G2) black = sticky_ui_theme::isOrderedDitherDot(x, y, 50);
      else if (gray4 == sticky_ui_theme::G1) black = sticky_ui_theme::isOrderedDitherDot(x, y, 12);
      if (black) fb[idx] &= static_cast<uint8_t>(~mask);
      else fb[idx] |= mask;
    }
  }

  inline void setPixel(int x, int y, bool black) const {
    setPixelColor(x, y, black ? sticky_ui_theme::G3 : sticky_ui_theme::G0);
  }

  inline void setPixelPortrait(int x, int y, bool black) const { setPixel(x, y, black); }

  void fillRectColor(int x, int y, int w, int h, uint8_t gray4) const {
    if (w <= 0 || h <= 0) return;
    const int cw = width();
    const int ch = height();
    const int x0 = std::max(0, x);
    const int y0 = std::max(0, y);
    const int x1 = std::min(cw, x + w);
    const int y1 = std::min(ch, y + h);
    if (x0 >= x1 || y0 >= y1) return;
    uint8_t* fb = disp_.getFrameBuffer();
    if (!fb) return;

    if (!grayEnabled_ || !lsb_) {
      if (gray4 == sticky_ui_theme::G1 || gray4 == sticky_ui_theme::G2) {
        for (int py = y0; py < y1; ++py) {
          for (int px = x0; px < x1; ++px) setPixelColor(px, py, gray4);
        }
        return;
      }
    }

    const uint8_t hwGray = sticky_ui_theme::toStickyGrayWire(gray4);
    const bool msbSet = (hwGray & 2u) != 0u;
    const bool lsbSet = (hwGray & 1u) != 0u;

    if (rot_ == 0u || rot_ == 2u) {
      const int pxStart = (rot_ == 2u) ? (kPortW - x1) : x0;
      const int pxEnd = (rot_ == 2u) ? (kPortW - x0) : x1;
      const int pyStart = (rot_ == 2u) ? (kPortH - y1) : y0;
      const int pyEnd = (rot_ == 2u) ? (kPortH - y0) : y1;
      for (int px = pxStart; px < pxEnd; ++px) {
        const uint32_t rowOff = static_cast<uint32_t>((kPanelH - 1) - px) * kPanelStride;
        uint8_t* mRow = fb + rowOff;
        uint8_t* lRow = lsb_ ? (lsb_ + rowOff) : nullptr;
        for (int py = pyStart; py < pyEnd; ++py) {
          const uint8_t mask = static_cast<uint8_t>(0x80u >> (py & 7));
          const int bx = py >> 3;
          if (msbSet) mRow[bx] |= mask;
          else mRow[bx] &= static_cast<uint8_t>(~mask);
          if (lRow) {
            if (lsbSet) lRow[bx] |= mask;
            else lRow[bx] &= static_cast<uint8_t>(~mask);
          }
        }
      }
      return;
    }

    const int phyYStart = (rot_ == 1u) ? (kPanelH - y1) : y0;
    const int phyYEnd = (rot_ == 1u) ? (kPanelH - y0) : y1;
    const int phyXStart = (rot_ == 1u) ? (kPanelW - x1) : x0;
    const int phyXEnd = (rot_ == 1u) ? (kPanelW - x0) : x1;
    for (int phyY = phyYStart; phyY < phyYEnd; ++phyY) {
      const uint32_t rowOff = static_cast<uint32_t>(phyY) * kPanelStride;
      uint8_t* mRow = fb + rowOff;
      uint8_t* lRow = lsb_ ? (lsb_ + rowOff) : nullptr;
      for (int phyX = phyXStart; phyX < phyXEnd; ++phyX) {
        const uint8_t mask = static_cast<uint8_t>(0x80u >> (phyX & 7));
        const int bx = phyX >> 3;
        if (msbSet) mRow[bx] |= mask;
        else mRow[bx] &= static_cast<uint8_t>(~mask);
        if (lRow) {
          if (lsbSet) lRow[bx] |= mask;
          else lRow[bx] &= static_cast<uint8_t>(~mask);
        }
      }
    }
  }

  void fillRect(int x, int y, int w, int h, bool black = true) const {
    fillRectColor(x, y, w, h, black ? sticky_ui_theme::G3 : sticky_ui_theme::G0);
  }

  void drawRectColor(int x, int y, int w, int h, int thickness, uint8_t gray4) const {
    if (w <= 0 || h <= 0 || thickness <= 0) return;
    fillRectColor(x, y, w, thickness, gray4);
    fillRectColor(x, y + h - thickness, w, thickness, gray4);
    fillRectColor(x, y, thickness, h, gray4);
    fillRectColor(x + w - thickness, y, thickness, h, gray4);
  }

  void drawRect(int x, int y, int w, int h, int thickness = 1, bool black = true) const {
    drawRectColor(x, y, w, h, thickness, black ? sticky_ui_theme::G3 : sticky_ui_theme::G0);
  }

  void drawHLineColor(int x, int y, int w, int thickness, uint8_t gray4) const {
    fillRectColor(x, y, w, thickness, gray4);
  }

  void drawHLine(int x, int y, int w, int thickness = 1, bool black = true) const {
    fillRect(x, y, w, thickness, black);
  }

  void drawVLineColor(int x, int y, int h, int thickness, uint8_t gray4) const {
    fillRectColor(x, y, thickness, h, gray4);
  }

  void drawVLine(int x, int y, int h, int thickness = 1, bool black = true) const {
    fillRect(x, y, thickness, h, black);
  }

  void drawDashedVLineColor(int x, int y, int h, uint8_t gray4, int dashLen = 4, int gapLen = 4) const {
    const int step = std::max(2, dashLen + gapLen);
    for (int cy = y; cy < y + h; cy += step) {
      const int seg = std::min(dashLen, y + h - cy);
      if (seg > 0) fillRectColor(x, cy, 1, seg, gray4);
    }
  }

  void drawLineColor(int x0, int y0, int x1, int y1, uint8_t gray4) const {
    int dx = std::abs(x1 - x0);
    int sx = (x0 < x1) ? 1 : -1;
    int dy = -std::abs(y1 - y0);
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;
    while (true) {
      setPixelColor(x0, y0, gray4);
      if (x0 == x1 && y0 == y1) break;
      const int e2 = 2 * err;
      if (e2 >= dy) {
        err += dy;
        x0 += sx;
      }
      if (e2 <= dx) {
        err += dx;
        y0 += sy;
      }
    }
  }

  void drawLine(int x0, int y0, int x1, int y1, bool black = true) const {
    drawLineColor(x0, y0, x1, y1, black ? sticky_ui_theme::G3 : sticky_ui_theme::G0);
  }

  void drawCircleColor(int cx, int cy, int r, uint8_t gray4) const {
    if (r <= 0) return;
    int x = r;
    int y = 0;
    int err = 1 - x;
    while (x >= y) {
      setPixelColor(cx + x, cy + y, gray4);
      setPixelColor(cx + y, cy + x, gray4);
      setPixelColor(cx - y, cy + x, gray4);
      setPixelColor(cx - x, cy + y, gray4);
      setPixelColor(cx - x, cy - y, gray4);
      setPixelColor(cx - y, cy - x, gray4);
      setPixelColor(cx + y, cy - x, gray4);
      setPixelColor(cx + x, cy - y, gray4);
      ++y;
      if (err < 0) {
        err += 2 * y + 1;
      } else {
        --x;
        err += 2 * (y - x + 1);
      }
    }
  }

  void drawCircle(int cx, int cy, int r, bool black = true) const {
    drawCircleColor(cx, cy, r, black ? sticky_ui_theme::G3 : sticky_ui_theme::G0);
  }

  void fillCircleColor(int cx, int cy, int r, uint8_t gray4) const {
    const int r2 = r * r;
    for (int dy = -r; dy <= r; ++dy) {
      for (int dx = -r; dx <= r; ++dx) {
        if (dx * dx + dy * dy <= r2) {
          setPixelColor(cx + dx, cy + dy, gray4);
        }
      }
    }
  }

  void fillCircle(int cx, int cy, int r, bool black = true) const {
    fillCircleColor(cx, cy, r, black ? sticky_ui_theme::G3 : sticky_ui_theme::G0);
  }

  void fillRoundRectColor(int x, int y, int w, int h, int r, uint8_t gray4) const {
    if (w <= 0 || h <= 0) return;
    r = std::max(0, std::min(r, std::min(w, h) / 2));
    if (r == 0) {
      fillRectColor(x, y, w, h, gray4);
      return;
    }
    fillRectColor(x + r, y, w - 2 * r, h, gray4);
    fillRectColor(x, y + r, r, h - 2 * r, gray4);
    fillRectColor(x + w - r, y + r, r, h - 2 * r, gray4);
    const int r2 = r * r;
    for (int dy = 0; dy < r; ++dy) {
      for (int dx = 0; dx < r; ++dx) {
        const int ox = r - 1 - dx;
        const int oy = r - 1 - dy;
        if (ox * ox + oy * oy <= r2) {
          setPixelColor(x + dx, y + dy, gray4);
          setPixelColor(x + w - 1 - dx, y + dy, gray4);
          setPixelColor(x + dx, y + h - 1 - dy, gray4);
          setPixelColor(x + w - 1 - dx, y + h - 1 - dy, gray4);
        }
      }
    }
  }

  void fillRoundRect(int x, int y, int w, int h, int r, bool black = true) const {
    fillRoundRectColor(x, y, w, h, r, black ? sticky_ui_theme::G3 : sticky_ui_theme::G0);
  }

  void drawRoundRectColor(int x, int y, int w, int h, int r, int thickness, uint8_t gray4) const {
    if (w <= 0 || h <= 0 || thickness <= 0) return;
    r = std::max(0, std::min(r, std::min(w, h) / 2));
    if (r == 0) {
      drawRectColor(x, y, w, h, thickness, gray4);
      return;
    }
    fillRectColor(x + r, y, w - 2 * r, thickness, gray4);
    fillRectColor(x + r, y + h - thickness, w - 2 * r, thickness, gray4);
    fillRectColor(x, y + r, thickness, h - 2 * r, gray4);
    fillRectColor(x + w - thickness, y + r, thickness, h - 2 * r, gray4);
    const int outerR2 = r * r;
    const int innerR = std::max(0, r - thickness);
    const int innerR2 = innerR * innerR;
    for (int dy = 0; dy < r; ++dy) {
      for (int dx = 0; dx < r; ++dx) {
        const int ox = r - 1 - dx;
        const int oy = r - 1 - dy;
        const int d2 = ox * ox + oy * oy;
        if (d2 <= outerR2 && d2 >= innerR2) {
          setPixelColor(x + dx, y + dy, gray4);
          setPixelColor(x + w - 1 - dx, y + dy, gray4);
          setPixelColor(x + dx, y + h - 1 - dy, gray4);
          setPixelColor(x + w - 1 - dx, y + h - 1 - dy, gray4);
        }
      }
    }
  }

  void drawRoundRect(int x, int y, int w, int h, int r, int thickness = 1, bool black = true) const {
    drawRoundRectColor(x, y, w, h, r, thickness, black ? sticky_ui_theme::G3 : sticky_ui_theme::G0);
  }

  // Mode A: Pure 1-bit ordered spatial dither fill (12.5% / 18% / 25%) — FAST_REFRESH safe
  void fillRectDither1Bit(int x, int y, int w, int h, uint8_t densityPct = 12) const {
    if (w <= 0 || h <= 0) return;
    const int x0 = std::max(0, x);
    const int y0 = std::max(0, y);
    const int x1 = std::min(width(), x + w);
    const int y1 = std::min(height(), y + h);
    for (int py = y0; py < y1; ++py) {
      for (int px = x0; px < x1; ++px) {
        setPixelColor(px, py, sticky_ui_theme::isOrderedDitherDot(px, py, densityPct)
                                   ? sticky_ui_theme::G3
                                   : sticky_ui_theme::G0);
      }
    }
  }

  void fillRoundRectDither1Bit(int x, int y, int w, int h, int r, uint8_t densityPct = 12) const {
    if (w <= 0 || h <= 0) return;
    r = std::max(0, std::min(r, std::min(w, h) / 2));
    if (r == 0) {
      fillRectDither1Bit(x, y, w, h, densityPct);
      return;
    }
    fillRectDither1Bit(x + r, y, w - 2 * r, h, densityPct);
    fillRectDither1Bit(x, y + r, r, h - 2 * r, densityPct);
    fillRectDither1Bit(x + w - r, y + r, r, h - 2 * r, densityPct);
    const int r2 = r * r;
    auto plotDitherCorner = [&](int px, int py) {
      setPixelColor(px, py, sticky_ui_theme::isOrderedDitherDot(px, py, densityPct)
                                 ? sticky_ui_theme::G3
                                 : sticky_ui_theme::G0);
    };
    for (int dy = 0; dy < r; ++dy) {
      for (int dx = 0; dx < r; ++dx) {
        const int ox = r - 1 - dx;
        const int oy = r - 1 - dy;
        if (ox * ox + oy * oy <= r2) {
          plotDitherCorner(x + dx, y + dy);
          plotDitherCorner(x + w - 1 - dx, y + dy);
          plotDitherCorner(x + dx, y + h - 1 - dy);
          plotDitherCorner(x + w - 1 - dx, y + h - 1 - dy);
        }
      }
    }
  }

  // Mode A pure 1-bit 25% backdrop scrim for modal popup overlays
  void drawBackdropScrim1Bit() const {
    const int cw = width();
    const int ch = height();
    for (int y = 0; y < ch; y += 2) {
      for (int x = 0; x < cw; x += 2) {
        if (sticky_ui_theme::isScrimDot(x, y)) setPixelColor(x, y, sticky_ui_theme::G3);
      }
    }
  }

  // Soft 25% G1 stipple backdrop scrim for modal popup overlays (Mode B)
  void drawBackdropScrimG1() const {
    const int cw = width();
    const int ch = height();
    for (int y = 0; y < ch; y += 2) {
      for (int x = (y & 2) ? 1 : 0; x < cw; x += 2) {
        setPixelColor(x, y, sticky_ui_theme::G1);
      }
    }
  }

  // Elevation: 4px offset G1 hard drop shadow behind modal / card
  void drawDropShadowG1(int x, int y, int w, int h, int r = 14, int offset = 4) const {
    fillRoundRectColor(x + offset, y + offset, w, h, r, sticky_ui_theme::G1);
  }

  void drawIcon16(const sticky_ui_theme::BitmapIcon16& ico, int x, int y, uint8_t gray4 = sticky_ui_theme::G3) const {
    for (int r = 0; r < 16; ++r) {
      const uint16_t row = ico.rows[r];
      for (int c = 0; c < 16; ++c) {
        if ((row & (0x8000u >> c)) != 0u) setPixelColor(x + c, y + r, gray4);
      }
    }
  }

  void drawIcon20(const sticky_ui_theme::BitmapIcon20& ico, int x, int y, uint8_t gray4 = sticky_ui_theme::G3) const {
    for (int r = 0; r < 20; ++r) {
      const uint32_t row = ico.rows[r];
      for (int c = 0; c < 20; ++c) {
        if ((row & (0x80000UL >> c)) != 0u) setPixelColor(x + c, y + r, gray4);
      }
    }
  }

  void drawSparkline4G(int x, int y, int w, int h, const int16_t* vals, int count) const {
    if (!vals || count < 2 || w < 16 || h < 12) return;
    int16_t mn = vals[0], mx = vals[0];
    for (int i = 1; i < count; ++i) {
      mn = std::min(mn, vals[i]);
      mx = std::max(mx, vals[i]);
    }
    const int span = std::max(1, static_cast<int>(mx - mn));
    int prevX = x;
    int prevY = y + h - 2 - ((vals[0] - mn) * (h - 4)) / span;
    for (int i = 1; i < count; ++i) {
      const int curX = x + (i * (w - 1)) / (count - 1);
      const int curY = y + h - 2 - ((vals[i] - mn) * (h - 4)) / span;
      // G1 fill below trend segment
      for (int fx = prevX; fx <= curX; ++fx) {
        const float t = (curX == prevX) ? 0.0f : static_cast<float>(fx - prevX) / static_cast<float>(curX - prevX);
        const int fy = prevY + static_cast<int>(std::lround(t * static_cast<float>(curY - prevY)));
        for (int yy = fy + 1; yy < y + h; ++yy) {
          setPixelColor(fx, yy, sticky_ui_theme::G1);
        }
      }
      drawLineColor(prevX, prevY, curX, curY, sticky_ui_theme::G3);
      drawLineColor(prevX, prevY + 1, curX, curY + 1, sticky_ui_theme::G3);
      prevX = curX;
      prevY = curY;
    }
  }

  void drawDotsMenuIcon(int cx = 442, int cy = 32, bool black = true) const {
    const uint8_t c = black ? sticky_ui_theme::G3 : sticky_ui_theme::G0;
    fillCircleColor(cx - 12, cy, 3, c);
    fillCircleColor(cx, cy, 3, c);
    fillCircleColor(cx + 12, cy, 3, c);
  }

  // Unified page dots indicator (>=16px spacing before menu icon)
  void drawPageDots(int rightEdgeX, int cy, int activeIdx, int totalCount = 3) const {
    for (int i = 0; i < totalCount; ++i) {
      const int dx = rightEdgeX - (totalCount - 1 - i) * 14;
      if (i == activeIdx) fillCircleColor(dx, cy, 4, sticky_ui_theme::G3);
      else fillCircleColor(dx, cy, 3, sticky_ui_theme::G1);
    }
  }

  static uint32_t nextUtf8(const char*& p) { return sticky_utf8::nextUtf8(p); }

  static const StickyGlyph* findGlyph(const StickyFont& font, uint32_t cp) {
    int lo = 0;
    int hi = static_cast<int>(font.count) - 1;
    while (lo <= hi) {
      int mid = lo + ((hi - lo) >> 1);
      const uint32_t midCp = font.glyphs[mid].codepoint;
      if (midCp == cp) return &font.glyphs[mid];
      if (midCp < cp) lo = mid + 1;
      else hi = mid - 1;
    }
    return nullptr;
  }

  int measureText(const StickyFont& font, const char* text) const {
    if (!text) return 0;
    int w = 0;
    const char* p = text;
    while (*p) {
      const uint32_t cp = nextUtf8(p);
      if (cp == '\n') break;
      const StickyGlyph* g = findGlyph(font, cp);
      if (g) w += g->xAdvance;
      else w += font.pxSize / 2;
    }
    return w;
  }

  int drawTextColor(const StickyFont& font, int x, int y, const char* text, uint8_t gray4,
                    bool bold = false, int maxWidth = 0) const {
    if (!text) return x;
    std::string clipped;
    const char* drawPtr = text;
    if (maxWidth > 0 && measureText(font, text) > maxWidth) {
      clipped = sticky_ui_theme::clipTextUtf8(text, maxWidth, [&](const char* s) { return measureText(font, s); });
      drawPtr = clipped.c_str();
    }
    int cx = x;
    const char* p = drawPtr;
    while (*p) {
      const uint32_t cp = nextUtf8(p);
      if (cp == '\n') break;
      const StickyGlyph* g = findGlyph(font, cp);
      if (!g) {
        const StickyGlyph* fb = findGlyph(font, '?');
        const int adv = fb ? fb->xAdvance : (font.pxSize / 2);
        if (maxWidth > 0 && (cx - x + adv) > maxWidth) break;
        if (fb && fb->w > 0 && fb->h > 0) drawGlyphColor(font, *fb, cx, y, gray4, bold);
        cx += adv;
        continue;
      }
      if (maxWidth > 0 && (cx - x + g->xAdvance) > maxWidth) break;
      if (g->w > 0 && g->h > 0) drawGlyphColor(font, *g, cx, y, gray4, bold);
      cx += g->xAdvance;
    }
    return cx;
  }

  int drawText(const StickyFont& font, int x, int y, const char* text, bool black = true,
               bool bold = false, int maxWidth = 0) const {
    return drawTextColor(font, x, y, text, black ? sticky_ui_theme::G3 : sticky_ui_theme::G0, bold, maxWidth);
  }

  void drawCenteredTextColor(const StickyFont& font, int centerX, int y, const char* text,
                             uint8_t gray4, bool bold = false) const {
    const int w = measureText(font, text);
    drawTextColor(font, centerX - w / 2, y, text, gray4, bold);
  }

  void drawCenteredText(const StickyFont& font, int centerX, int y, const char* text,
                        bool black = true, bool bold = false) const {
    drawCenteredTextColor(font, centerX, y, text, black ? sticky_ui_theme::G3 : sticky_ui_theme::G0, bold);
  }

  void drawRightTextColor(const StickyFont& font, int rightX, int y, const char* text,
                          uint8_t gray4, bool bold = false) const {
    const int w = measureText(font, text);
    drawTextColor(font, rightX - w, y, text, gray4, bold);
  }

  void drawRightText(const StickyFont& font, int rightX, int y, const char* text,
                     bool black = true, bool bold = false) const {
    drawRightTextColor(font, rightX, y, text, black ? sticky_ui_theme::G3 : sticky_ui_theme::G0, bold);
  }

  int drawWrappedTextColor(const StickyFont& font, int x, int y, int maxWidth, const char* text,
                           int maxLines, int lineGap, uint8_t gray4) const {
    if (!text || maxWidth <= 0 || maxLines <= 0) return y;
    char line[256];
    int lineLen = 0;
    int lineW = 0;
    int curY = y;
    int linesDrawn = 0;
    const int stepY = font.pxSize + lineGap;
    const char* p = text;

    auto flushLine = [&]() {
      line[lineLen] = '\0';
      if (lineLen > 0 && linesDrawn < maxLines) {
        drawTextColor(font, x, curY, line, gray4, false, 0);
        curY += stepY;
        ++linesDrawn;
      }
      lineLen = 0;
      lineW = 0;
    };

    while (*p && linesDrawn < maxLines) {
      const char* prev = p;
      const uint32_t cp = nextUtf8(p);
      if (cp == '\r') continue;
      if (cp == '\n') {
        flushLine();
        continue;
      }
      const int clen = static_cast<int>(p - prev);
      const StickyGlyph* g = findGlyph(font, cp);
      const int adv = g ? g->xAdvance : (font.pxSize / 2);
      if (lineLen > 0 && (lineW + adv > maxWidth || lineLen + clen >= static_cast<int>(sizeof(line) - 1))) {
        flushLine();
        if (linesDrawn >= maxLines) break;
        if (cp == ' ') continue;
      }
      if (lineLen + clen < static_cast<int>(sizeof(line) - 1)) {
        memcpy(line + lineLen, prev, clen);
        lineLen += clen;
        lineW += adv;
      }
    }
    if (lineLen > 0 && linesDrawn < maxLines) flushLine();
    return curY;
  }

  int drawWrappedText(const StickyFont& font, int x, int y, int maxWidth, const char* text,
                      int maxLines = 6, int lineGap = 6, bool black = true) const {
    return drawWrappedTextColor(font, x, y, maxWidth, text, maxLines, lineGap,
                                black ? sticky_ui_theme::G3 : sticky_ui_theme::G0);
  }

  // Dual-tier presentation: Tier 4G Full (zero ghosting, true 4-gray) vs Tier 1-Bit Fast
  void present4G() {
    uint8_t* msb = disp_.getFrameBuffer();
    if (!grayEnabled_ || !lsb_ || !msb) {
      disp_.displayBuffer(freeink::FreeInkDisplay::FULL_REFRESH);
      return;
    }
    disp_.displayGrayscaleBase(freeink::GrayscaleMode::Absolute,
                               freeink::FreeInkDisplay::HALF_REFRESH, false);
    disp_.copyGrayscaleLsbBuffers(lsb_);
    disp_.copyGrayscaleMsbBuffers(msb);
    disp_.displayGrayBuffer(false, nullptr, true);
    disp_.seedRetainedFrame(msb, kFrameBytes);
    partialCount_ = 0;
  }

  void presentFast() {
    disp_.displayBuffer(freeink::FreeInkDisplay::FAST_REFRESH);
    ++partialCount_;
    lastPartialMs_ = millis();
  }

  void presentFullBW() {
    disp_.displayBuffer(freeink::FreeInkDisplay::FULL_REFRESH);
    partialCount_ = 0;
    lastPartialMs_ = millis();
  }

  int partialCount() const { return partialCount_; }
  void resetPartialCount() { partialCount_ = 0; }
  unsigned long lastPartialMs() const { return lastPartialMs_; }

 private:
  freeink::FreeInkDisplay& disp_;
  uint8_t rot_ = 0;
  uint8_t* lsb_ = nullptr;
  bool grayEnabled_ = false;
  int partialCount_ = 0;
  unsigned long lastPartialMs_ = 0;

  void drawGlyphColor(const StickyFont& font, const StickyGlyph& g, int x, int y,
                      uint8_t gray4, bool bold) const {
    const int stride = (g.w + 7) >> 3;
    const uint8_t* bmp = font.bitmap + g.offset;
    const int gx = x + g.xOffset;
    const int gy = y + g.yOffset;
    for (int row = 0; row < g.h; ++row) {
      const uint8_t* rptr = bmp + row * stride;
      for (int col = 0; col < g.w; ++col) {
        if (rptr[col >> 3] & (0x80u >> (col & 7))) {
          setPixelColor(gx + col, gy + row, gray4);
          if (bold) setPixelColor(gx + col + 1, gy + row, gray4);
        }
      }
    }
  }
};

}  // namespace sticky_gfx
