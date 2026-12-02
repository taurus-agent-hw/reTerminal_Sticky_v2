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
    if (prevFb_) {
      free(prevFb_);
      prevFb_ = nullptr;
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

  void drawThickLineColor(int x0, int y0, int x1, int y1, int thickness, uint8_t gray4) const {
    if (thickness <= 1) {
      drawLineColor(x0, y0, x1, y1, gray4);
      return;
    }
    const int r = thickness / 2;
    int dx = std::abs(x1 - x0);
    int sx = (x0 < x1) ? 1 : -1;
    int dy = -std::abs(y1 - y0);
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;
    while (true) {
      fillCircleColor(x0, y0, r, gray4);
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

  void drawIcon24(const sticky_ui_theme::BitmapIcon24& ico, int x, int y, uint8_t gray4 = sticky_ui_theme::G3) const {
    for (int r = 0; r < 24; ++r) {
      const uint32_t row = ico.rows[r];
      for (int c = 0; c < 24; ++c) {
        if ((row & (0x800000UL >> c)) != 0u) setPixelColor(x + c, y + r, gray4);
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
      // G1 fill below trend segment (pure integer interpolation + vertical span fill)
      const int dx = curX - prevX;
      const int dy = curY - prevY;
      const int botY = y + h;
      for (int fx = prevX; fx <= curX; ++fx) {
        const int fy = (dx == 0) ? curY : (prevY + ((fx - prevX) * dy + (dy >= 0 ? dx / 2 : -dx / 2)) / dx);
        const int fillH = botY - (fy + 1);
        if (fillH > 0) drawVLineColor(fx, fy + 1, fillH, 1, sticky_ui_theme::G1);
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

  // Minimalist 3-bar hamburger menu icon (≡, 24x16px, 3px bold bars)
  void drawHamburgerMenuIcon(int cx = 442, int cy = 24, bool black = true) const {
    const uint8_t c = black ? sticky_ui_theme::G3 : sticky_ui_theme::G0;
    fillRoundRectColor(cx - 12, cy - 8, 24, 3, 1, c);
    fillRoundRectColor(cx - 12, cy - 2, 24, 3, 1, c);
    fillRoundRectColor(cx - 12, cy + 4, 24, 3, 1, c);
  }

  // Unified page dots indicator (>=16px spacing before menu icon)
  void drawPageDots(int rightEdgeX, int cy, int activeIdx, int totalCount = 3) const {
    for (int i = 0; i < totalCount; ++i) {
      const int dx = rightEdgeX - (totalCount - 1 - i) * 14;
      if (i == activeIdx) fillCircleColor(dx, cy, 4, sticky_ui_theme::G3);
      else fillCircleColor(dx, cy, 3, sticky_ui_theme::G1);
    }
  }

  // Bottom centered capsule + dot page indicator (▬ • • •)
  void drawPageCapsule(int centerX, int cy, int activeIdx, int totalCount = 4) const {
    if (totalCount <= 0) return;
    constexpr int kActiveW = 22;
    constexpr int kDotW = 6;
    constexpr int kGap = 10;
    const int totalW = (totalCount - 1) * kDotW + kActiveW + (totalCount - 1) * kGap;
    int x = centerX - totalW / 2;
    for (int i = 0; i < totalCount; ++i) {
      const int w = (i == activeIdx) ? kActiveW : kDotW;
      const uint8_t c = (i == activeIdx) ? sticky_ui_theme::G3 : sticky_ui_theme::G2;
      fillRoundRectColor(x, cy - 3, w, 6, 3, c);
      x += w + kGap;
    }
  }

  // Exact ink bounding box measurement relative to drawText baseline box origin (x=0, y=0)
  void measureInkBounds(const StickyFont& font, const char* text,
                        int& minX, int& maxX, int& minY, int& maxY) const {
    minX = 0;
    maxX = 0;
    minY = 0;
    maxY = font.lineHeight;
    if (!text || !text[0]) return;
    bool first = true;
    int cx = 0;
    const char* p = text;
    while (*p) {
      const uint32_t cp = nextUtf8(p);
      if (cp == '\n') break;
      const StickyGlyph* g = findGlyph(font, cp);
      if (!g) g = findGlyph(font, '?');
      if (g && g->w > 0 && g->h > 0) {
        const int gx0 = cx + g->xOffset;
        const int gy0 = g->yOffset;
        const int gx1 = gx0 + g->w;
        const int gy1 = gy0 + g->h;
        if (first) {
          minX = gx0;
          maxX = gx1;
          minY = gy0;
          maxY = gy1;
          first = false;
        } else {
          if (gx0 < minX) minX = gx0;
          if (gx1 > maxX) maxX = gx1;
          if (gy0 < minY) minY = gy0;
          if (gy1 > maxY) maxY = gy1;
        }
      }
      cx += g ? g->xAdvance : (font.pxSize / 2);
    }
  }

  // Draw text with actual glyph ink visually centered inside box (bx, by, bw, bh)
  void drawTextCenteredInBox(const StickyFont& font, int bx, int by, int bw, int bh,
                             const char* text, uint8_t gray4, bool bold = false) const {
    if (!text || !text[0]) return;
    int ix0 = 0, ix1 = 0, iy0 = 0, iy1 = 0;
    measureInkBounds(font, text, ix0, ix1, iy0, iy1);
    const int iw = ix1 - ix0 + (bold ? 1 : 0);
    const int ih = iy1 - iy0;
    const int drawX = bx + (bw - iw) / 2 - ix0;
    const int drawY = by + (bh - ih) / 2 - iy0;
    drawTextColor(font, drawX, drawY, text, gray4, bold);
  }

  // Scalable bold vector weather icon (sun, moon+stars, partly_day, partly_night, cloud, rain, storm)
  // kind: 0=sun/clear, 1=partlycloudy, 2=cloud/fog, 3=rain, 4=storm/snow
  void drawWeatherVectorIcon(int cx, int cy, int size, int kind, bool isNight) const {
    const int s = std::max(28, size);
    const int r = s / 2;
    const int stroke = (s >= 42) ? 3 : 2;
    auto drawCrescentMoon = [&](int mx, int my, int mr) {
      fillCircleColor(mx, my, mr, sticky_ui_theme::G3);
      fillCircleColor(mx + std::max(4, mr / 2), my - std::max(2, mr / 4),
                      std::max(3, (mr * 78) / 100), sticky_ui_theme::G0);
      // Little 4-point star accent
      const int sx = mx + mr / 2 + 2;
      const int sy = my - mr / 2 - 2;
      drawLineColor(sx - 3, sy, sx + 3, sy, sticky_ui_theme::G3);
      drawLineColor(sx, sy - 3, sx, sy + 3, sticky_ui_theme::G3);
    };
    auto drawSunOrb = [&](int sx, int sy, int sr, int rayOut) {
      fillCircleColor(sx, sy, sr, sticky_ui_theme::G3);
      fillCircleColor(sx, sy, std::max(2, sr - stroke), sticky_ui_theme::G0);
      for (int i = 0; i < 8; ++i) {
        const float a = static_cast<float>(i) * 0.785398f;
        const int rx0 = sx + static_cast<int>(std::lround(cosf(a) * static_cast<float>(sr + 3)));
        const int ry0 = sy + static_cast<int>(std::lround(sinf(a) * static_cast<float>(sr + 3)));
        const int rx1 = sx + static_cast<int>(std::lround(cosf(a) * static_cast<float>(rayOut)));
        const int ry1 = sy + static_cast<int>(std::lround(sinf(a) * static_cast<float>(rayOut)));
        drawThickLineColor(rx0, ry0, rx1, ry1, (s >= 42) ? 2 : 2, sticky_ui_theme::G3);
      }
    };
    auto drawCloudShape = [&](int ccx, int ccy, int cw, bool fillWhite) {
      // Bold 3-lobe cloud outline using black silhouette then white carve
      const int rL = std::max(5, (cw * 24) / 100);
      const int rM = std::max(7, (cw * 32) / 100);
      const int rR = std::max(5, (cw * 23) / 100);
      const int baseY = ccy + (rM * 3) / 4;
      const int lx = ccx - cw / 4;
      const int mx = ccx - cw / 14;
      const int rx = ccx + cw / 4;
      const int ly = baseY - rL;
      const int my = baseY - rM - 2;
      const int ry = baseY - rR + 1;
      fillCircleColor(lx, ly, rL, sticky_ui_theme::G3);
      fillCircleColor(mx, my, rM, sticky_ui_theme::G3);
      fillCircleColor(rx, ry, rR, sticky_ui_theme::G3);
      fillRectColor(lx, baseY - rL, rx - lx + 1, rL + 1, sticky_ui_theme::G3);
      if (fillWhite) {
        const int inL = std::max(2, rL - stroke);
        const int inM = std::max(3, rM - stroke);
        const int inR = std::max(2, rR - stroke);
        fillCircleColor(lx, ly, inL, sticky_ui_theme::G0);
        fillCircleColor(mx, my, inM, sticky_ui_theme::G0);
        fillCircleColor(rx, ry, inR, sticky_ui_theme::G0);
        fillRectColor(lx, baseY - inL, rx - lx + 1, inL + 1 - stroke + 1, sticky_ui_theme::G0);
      }
    };

    if (kind == 0) {
      if (isNight) {
        drawCrescentMoon(cx - 2, cy + 1, (r * 58) / 100);
        const int sx2 = cx + r / 2 + 2;
        const int sy2 = cy + r / 4;
        fillCircleColor(sx2, sy2, 2, sticky_ui_theme::G3);
      } else {
        drawSunOrb(cx, cy, (r * 42) / 100, (r * 86) / 100);
      }
    } else if (kind == 1) {
      if (isNight) {
        drawCrescentMoon(cx - r / 3, cy - r / 3, (r * 42) / 100);
      } else {
        drawSunOrb(cx - r / 4, cy - r / 4, (r * 28) / 100, (r * 58) / 100);
      }
      drawCloudShape(cx + r / 8, cy + r / 5, (s * 76) / 100, true);
    } else if (kind == 2) {
      drawCloudShape(cx, cy + 1, (s * 86) / 100, true);
    } else if (kind == 3) {
      drawCloudShape(cx, cy - r / 4, (s * 82) / 100, true);
      const int ry0 = cy + r / 4 + 2;
      const int ry1 = cy + r - 3;
      const int dxOff = std::max(7, s / 4);
      for (int k = -1; k <= 1; ++k) {
        const int rx0 = cx + k * dxOff;
        drawThickLineColor(rx0, ry0, rx0 - 4, ry1, 2, sticky_ui_theme::G3);
      }
    } else {
      drawCloudShape(cx, cy - r / 4, (s * 82) / 100, true);
      const int by = cy + r / 5;
      drawThickLineColor(cx + 2, by, cx - 4, by + r / 3, 2, sticky_ui_theme::G3);
      drawThickLineColor(cx - 4, by + r / 3, cx + 3, by + r / 3, 2, sticky_ui_theme::G3);
      drawThickLineColor(cx + 3, by + r / 3, cx - 3, cy + r - 2, 2, sticky_ui_theme::G3);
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
  void seedPrevFrame(const uint8_t* buf, size_t size = kFrameBytes) {
    if (!buf || size != kFrameBytes) return;
    if (!prevFb_) {
      prevFb_ = static_cast<uint8_t*>(heap_caps_malloc(kFrameBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
      if (!prevFb_) prevFb_ = static_cast<uint8_t*>(malloc(kFrameBytes));
    }
    if (prevFb_) {
      memcpy(prevFb_, buf, kFrameBytes);
      prevValid_ = true;
    }
  }

  void invalidatePrevFrame() { prevValid_ = false; }

  void present4G(bool fullClearBase = false) {
    const unsigned long t0 = millis();
    uint8_t* msb = disp_.getFrameBuffer();
    if (!grayEnabled_ || !lsb_ || !msb) {
      disp_.displayBuffer(freeink::FreeInkDisplay::FULL_REFRESH);
      seedPrevFrame(msb, kFrameBytes);
      epdMs_ += static_cast<uint32_t>(millis() - t0);
      ++epdFullCnt_;
      return;
    }
    disp_.displayGrayscaleBase(freeink::GrayscaleMode::Absolute,
                               fullClearBase ? freeink::FreeInkDisplay::FULL_REFRESH
                                             : freeink::FreeInkDisplay::HALF_REFRESH,
                               false);
    disp_.copyGrayscaleLsbBuffers(lsb_);
    disp_.copyGrayscaleMsbBuffers(msb);
    disp_.displayGrayBuffer(false, nullptr, true);
    disp_.seedRetainedFrame(msb, kFrameBytes);
    seedPrevFrame(msb, kFrameBytes);
    partialCount_ = 0;
    epdMs_ += static_cast<uint32_t>(millis() - t0);
    ++epdFullCnt_;
  }

  void presentFast() {
    const unsigned long t0 = millis();
    disp_.displayBuffer(freeink::FreeInkDisplay::FAST_REFRESH);
    seedPrevFrame(disp_.getFrameBuffer(), kFrameBytes);
    ++partialCount_;
    ++epdFullCnt_;
    lastPartialMs_ = millis();
    epdMs_ += static_cast<uint32_t>(lastPartialMs_ - t0);
  }

  void presentWindowLogical(int lx, int ly, int lw, int lh) {
    if (lw <= 0 || lh <= 0) return;
    const int x0 = std::max(0, std::min(width() - 1, lx));
    const int y0 = std::max(0, std::min(height() - 1, ly));
    const int x1 = std::max(x0, std::min(width() - 1, lx + lw - 1));
    const int y1 = std::max(y0, std::min(height() - 1, ly + lh - 1));
    auto mapPt = [&](int x, int y, int& px, int& py) {
      switch (rot_) {
        case 1: px = (kPanelW - 1) - x; py = (kPanelH - 1) - y; break;
        case 2: px = (kPanelW - 1) - y; py = x; break;
        case 3: px = x; py = y; break;
        case 0:
        default: px = y; py = (kPanelH - 1) - x; break;
      }
    };
    int ax = 0, ay = 0, bx = 0, by = 0;
    mapPt(x0, y0, ax, ay);
    mapPt(x1, y1, bx, by);
    const uint16_t pxMin = static_cast<uint16_t>(std::min(ax, bx) & ~7);
    const uint16_t pxMax = static_cast<uint16_t>((std::max(ax, bx) + 8) & ~7);
    const uint16_t pyMin = static_cast<uint16_t>(std::min(ay, by));
    const uint16_t pyMax = static_cast<uint16_t>(std::max(ay, by) + 1);
    const uint16_t pw = std::min<uint16_t>(kPanelW - pxMin, pxMax - pxMin);
    const uint16_t ph = std::min<uint16_t>(kPanelH - pyMin, pyMax - pyMin);
    if (pw > 0 && ph > 0) {
      const unsigned long t0 = millis();
      disp_.displayWindow(pxMin, pyMin, pw, ph, false);
      seedPrevFrame(disp_.getFrameBuffer(), kFrameBytes);
      ++partialCount_;
      ++epdWindowCnt_;
      lastPartialMs_ = millis();
      epdMs_ += static_cast<uint32_t>(lastPartialMs_ - t0);
    }
  }


  // Hybrid 4G-Base + 1-Bit Window Partial Update:
  // Seeds 0xFF everywhere outside the 8px-aligned window (so 1->1 = 0V preserves 4G artwork),
  // seeds `prevWinFb48k` inside the window, then runs a crisp 1-bit windowed partial refresh.
  void presentWindowOnGray4Base(int lx, int ly, int lw, int lh, const uint8_t* prevWinFb48k) {
    uint8_t* curFb = disp_.getFrameBuffer();
    if (!curFb || !prevWinFb48k) {
      presentWindowLogical(lx, ly, lw, lh);
      return;
    }
    disp_.seedRetainedFrame(prevWinFb48k, kFrameBytes);
    disp_.clearGrayscaleStateForWindow();
    presentWindowLogical(lx, ly, lw, lh);
  }

  // Diffs the active 1-bit framebuffer against prevFb_ and refreshes ONLY the
  // dirty byte-aligned SSD1677 window when partial content changed.
  bool presentFastSmart(bool allowSkipUnchanged = true) {
    const uint8_t* fb = disp_.getFrameBuffer();
    if (!fb || !prevValid_ || !prevFb_) {
      presentFast();
      return true;
    }
    int minY = kPanelH;
    int maxY = -1;
    int minBx = kPanelStride;
    int maxBx = -1;
    for (int py = 0; py < kPanelH; ++py) {
      const uint8_t* a = fb + py * kPanelStride;
      const uint8_t* b = prevFb_ + py * kPanelStride;
      if (memcmp(a, b, kPanelStride) == 0) continue;
      if (py < minY) minY = py;
      if (py > maxY) maxY = py;
      for (int bx = 0; bx < kPanelStride; ++bx) {
        if (a[bx] != b[bx]) {
          if (bx < minBx) minBx = bx;
          if (bx > maxBx) maxBx = bx;
        }
      }
    }
    if (maxY < minY) {
      ++epdSkipCnt_;
      if (allowSkipUnchanged) return false;
      return false;
    }
    const uint16_t px = static_cast<uint16_t>(minBx * 8);
    const uint16_t py = static_cast<uint16_t>(minY);
    const uint16_t pw = static_cast<uint16_t>((maxBx - minBx + 1) * 8);
    const uint16_t ph = static_cast<uint16_t>(maxY - minY + 1);
    const unsigned long t0 = millis();
    if (pw >= kPanelW - 16 && ph >= kPanelH - 24) {
      disp_.displayBuffer(freeink::FreeInkDisplay::FAST_REFRESH);
      ++epdFullCnt_;
    } else {
      disp_.displayWindow(px, py, pw, ph, false);
      ++epdWindowCnt_;
    }
    memcpy(prevFb_, fb, kFrameBytes);
    ++partialCount_;
    lastPartialMs_ = millis();
    epdMs_ += static_cast<uint32_t>(lastPartialMs_ - t0);
    return true;
  }

  void presentFullBW() {
    const unsigned long t0 = millis();
    disp_.displayBuffer(freeink::FreeInkDisplay::FULL_REFRESH);
    seedPrevFrame(disp_.getFrameBuffer(), kFrameBytes);
    partialCount_ = 0;
    ++epdFullCnt_;
    lastPartialMs_ = millis();
    epdMs_ += static_cast<uint32_t>(lastPartialMs_ - t0);
  }

  int partialCount() const { return partialCount_; }
  void resetPartialCount() { partialCount_ = 0; }
  unsigned long lastPartialMs() const { return lastPartialMs_; }
  uint32_t consumeEpdMs() { uint32_t v = epdMs_; epdMs_ = 0; return v; }
  uint16_t consumeEpdWindowCnt() { uint16_t v = epdWindowCnt_; epdWindowCnt_ = 0; return v; }
  uint16_t consumeEpdFullCnt() { uint16_t v = epdFullCnt_; epdFullCnt_ = 0; return v; }
  uint16_t consumeEpdSkipCnt() { uint16_t v = epdSkipCnt_; epdSkipCnt_ = 0; return v; }

 private:
  freeink::FreeInkDisplay& disp_;
  uint8_t rot_ = 0;
  uint8_t* lsb_ = nullptr;
  uint8_t* prevFb_ = nullptr;
  bool prevValid_ = false;
  bool grayEnabled_ = false;
  int partialCount_ = 0;
  unsigned long lastPartialMs_ = 0;
  uint32_t epdMs_ = 0;
  uint16_t epdWindowCnt_ = 0;
  uint16_t epdFullCnt_ = 0;
  uint16_t epdSkipCnt_ = 0;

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
