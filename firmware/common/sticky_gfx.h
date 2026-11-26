#pragma once

#include <FreeInkDisplay.h>
#include <algorithm>
#include <cstring>

#include "sticky_fonts.h"
#include "sticky_utf8.h"

namespace sticky_gfx {

constexpr int kPortW = 480;
constexpr int kPortH = 800;
constexpr int kPanelW = 800;
constexpr int kPanelH = 480;
constexpr int kPanelStride = kPanelW / 8;  // 100 bytes/row

inline void panelNormToPortrait(float nx, float ny, int& outX, int& outY) {
  int phyX = static_cast<int>(nx * kPanelW);
  int phyY = static_cast<int>(ny * kPanelH);
  phyX = std::max(0, std::min(kPanelW - 1, phyX));
  phyY = std::max(0, std::min(kPanelH - 1, phyY));
  outX = (kPanelH - 1) - phyY;
  outY = phyX;
}

class Canvas {
 public:
  explicit Canvas(freeink::FreeInkDisplay& disp) : disp_(disp) {}

  void clear(bool white = true) const { disp_.clearScreen(white ? 0xFF : 0x00); }

  inline void setPixelPortrait(int x, int y, bool black) const {
    if (x < 0 || x >= kPortW || y < 0 || y >= kPortH) return;
    uint8_t* fb = disp_.getFrameBuffer();
    if (!fb) return;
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

  void fillRect(int x, int y, int w, int h, bool black = true) const {
    if (w <= 0 || h <= 0) return;
    int x0 = std::max(0, x);
    int y0 = std::max(0, y);
    int x1 = std::min(kPortW, x + w);
    int y1 = std::min(kPortH, y + h);
    uint8_t* fb = disp_.getFrameBuffer();
    if (!fb) return;
    for (int px = x0; px < x1; ++px) {
      const int phyY = (kPanelH - 1) - px;
      uint8_t* row = fb + static_cast<uint32_t>(phyY) * kPanelStride;
      for (int py = y0; py < y1; ++py) {
        const uint8_t mask = static_cast<uint8_t>(0x80u >> (py & 7));
        if (black) {
          row[py >> 3] &= static_cast<uint8_t>(~mask);
        } else {
          row[py >> 3] |= mask;
        }
      }
    }
  }

  void drawRect(int x, int y, int w, int h, int thickness = 1, bool black = true) const {
    if (w <= 0 || h <= 0 || thickness <= 0) return;
    fillRect(x, y, w, thickness, black);
    fillRect(x, y + h - thickness, w, thickness, black);
    fillRect(x, y, thickness, h, black);
    fillRect(x + w - thickness, y, thickness, h, black);
  }

  void drawHLine(int x, int y, int w, int thickness = 1, bool black = true) const {
    fillRect(x, y, w, thickness, black);
  }

  void drawVLine(int x, int y, int h, int thickness = 1, bool black = true) const {
    fillRect(x, y, thickness, h, black);
  }

  void fillCircle(int cx, int cy, int r, bool black = true) const {
    const int r2 = r * r;
    for (int dy = -r; dy <= r; ++dy) {
      for (int dx = -r; dx <= r; ++dx) {
        if (dx * dx + dy * dy <= r2) {
          setPixelPortrait(cx + dx, cy + dy, black);
        }
      }
    }
  }

  void drawDotsMenuIcon(int cx = 442, int cy = 32, bool black = true) const {
    fillCircle(cx - 14, cy, 3, black);
    fillCircle(cx, cy, 3, black);
    fillCircle(cx + 14, cy, 3, black);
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
      if (g) {
        w += g->xAdvance;
      } else {
        w += font.pxSize / 2;
      }
    }
    return w;
  }

  int drawText(const StickyFont& font, int x, int y, const char* text, bool black = true,
               bool bold = false, int maxWidth = 0) const {
    if (!text) return x;
    int cx = x;
    const char* p = text;
    while (*p) {
      const uint32_t cp = nextUtf8(p);
      if (cp == '\n') break;
      const StickyGlyph* g = findGlyph(font, cp);
      if (!g) {
        const StickyGlyph* fb = findGlyph(font, '?');
        const int adv = fb ? fb->xAdvance : (font.pxSize / 2);
        if (maxWidth > 0 && (cx - x + adv) > maxWidth) break;
        if (fb && fb->w > 0 && fb->h > 0) {
          drawGlyph(font, *fb, cx, y, black, bold);
        }
        cx += adv;
        continue;
      }
      if (maxWidth > 0 && (cx - x + g->xAdvance) > maxWidth) break;
      if (g->w > 0 && g->h > 0) {
        drawGlyph(font, *g, cx, y, black, bold);
      }
      cx += g->xAdvance;
    }
    return cx;
  }

  void drawCenteredText(const StickyFont& font, int centerX, int y, const char* text,
                        bool black = true, bool bold = false) const {
    const int w = measureText(font, text);
    drawText(font, centerX - w / 2, y, text, black, bold);
  }

  void drawRightText(const StickyFont& font, int rightX, int y, const char* text,
                     bool black = true, bool bold = false) const {
    const int w = measureText(font, text);
    drawText(font, rightX - w, y, text, black, bold);
  }

  int drawWrappedText(const StickyFont& font, int x, int y, int maxWidth, const char* text,
                      int maxLines = 6, int lineGap = 6, bool black = true) const {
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
        drawText(font, x, curY, line, black, false, 0);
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
        if (lineLen == 0 && linesDrawn < maxLines && prev == p - 1) {
          // blank line skip handled cleanly
        }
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
    if (lineLen > 0 && linesDrawn < maxLines) {
      flushLine();
    }
    return curY;
  }

 private:
  freeink::FreeInkDisplay& disp_;

  void drawGlyph(const StickyFont& font, const StickyGlyph& g, int x, int y,
                 bool black, bool bold) const {
    const int stride = (g.w + 7) >> 3;
    const uint8_t* bmp = font.bitmap + g.offset;
    const int gx = x + g.xOffset;
    const int gy = y + g.yOffset;
    for (int row = 0; row < g.h; ++row) {
      const uint8_t* rptr = bmp + row * stride;
      for (int col = 0; col < g.w; ++col) {
        if (rptr[col >> 3] & (0x80u >> (col & 7))) {
          setPixelPortrait(gx + col, gy + row, black);
          if (bold) {
            setPixelPortrait(gx + col + 1, gy + row, black);
          }
        }
      }
    }
  }
};

}  // namespace sticky_gfx
