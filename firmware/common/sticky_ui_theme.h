#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <string>

namespace sticky_ui_theme {

// 4-Grayscale logical luminance levels:
//   G3 = 0 (Black), G2 = 1 (Dark Gray), G1 = 2 (Light Gray), G0 = 3 (White).
enum GrayColor : uint8_t {
  G3 = 0,  // Pure Black (#000000)
  G2 = 1,  // Dark Gray (#555555)
  G1 = 2,  // Light Gray (#BDBDBD)
  G0 = 3,  // Pure White (#FFFFFF)
};

// Map logical 2-bit GrayColor to Sticky SSD2677 0xFA OTP wire bits (msb<<1 | lsb).
// On panel 0xFA OTP, 0b01 drives Light Gray while 0b10 drives Dark Gray.
inline constexpr uint8_t toStickyGrayWire(uint8_t gray4) {
  return (gray4 == 1u) ? 2u : ((gray4 == 2u) ? 1u : (gray4 & 3u));
}

// Mode A ordered spatial dither (pure 1-bit B&W pixels, zero blotching under FAST_REFRESH).
// Returns true when pixel (x, y) should be drawn BLACK on a white card surface.
inline constexpr bool isOrderedDitherDot(int x, int y, uint8_t densityPct = 12) {
  const int mx = (x & 3);
  const int my = (y & 3);
  if (densityPct <= 8) return (mx == 0 && my == 0);
  if (densityPct <= 14) {
    // 12.5% uniform staggered diamond screen (2/16 pixels)
    return (mx == 0 && my == 0) || (mx == 2 && my == 2);
  }
  if (densityPct <= 20) {
    // 18.75% uniform screen (3/16 pixels)
    return (mx == 0 && my == 0) || (mx == 2 && my == 2) || (mx == 1 && my == 3);
  }
  if (densityPct <= 30) {
    // 25% regular grid (1/4 pixels)
    return ((x & 1) == 0 && (y & 1) == 0);
  }
  return (((x + y) & 1) == 0);  // 50% checkerboard
}

// Pure 1-bit 25% scrim pattern for Mode A modals
inline constexpr bool isScrimDot(int x, int y) {
  return ((x & 1) == 0 && (y & 1) == 0);
}

// Standard RGB byte value per GrayColor
constexpr uint8_t kGrayByte[4] = {0u, 85u, 170u, 255u};

// Safe grid & touch ergonomics (800x480 / 480x800 base)
constexpr int kScreenMargin = 16;
constexpr int kHeaderHeight = 44;
constexpr int kFooterHeight = 40;
constexpr int kGridGap = 12;
constexpr int kCardPadding = 12;
constexpr int kTouchMin = 44;

inline constexpr int align4(int v) { return (v + 2) & ~3; }
inline constexpr int align8Floor(int v) { return v & ~7; }
inline constexpr int align8Ceil(int v) { return (v + 7) & ~7; }

// Built-in monochrome/4G pixel-art bitmaps (MSB-first left-to-right, eliminates missing Unicode glyphs)
struct BitmapIcon16 {
  uint16_t rows[16];
};

struct BitmapIcon20 {
  uint32_t rows[20];
};

// 16x16 circular refresh arrow
static constexpr BitmapIcon16 kIconRefresh16 = {{
    0x03C0, 0x0FF0, 0x1C38, 0x381C, 0x700E, 0x6006, 0x6000, 0x001E,
    0x7800, 0x0006, 0x6006, 0x700E, 0x381C, 0x1C38, 0x0FF0, 0x03C0,
}};

// 16x16 settings sliders (3 horizontal tracks with staggered knobs)
static constexpr BitmapIcon16 kIconSliders16 = {{
    0x0000, 0x0600, 0x0F00, 0xFFFE, 0x0600, 0x0000, 0x00C0, 0x01E0,
    0xFFFE, 0x00C0, 0x0000, 0x1800, 0x3C00, 0xFFFE, 0x1800, 0x0000,
}};

// 16x16 close X icon
static constexpr BitmapIcon16 kIconClose16 = {{
    0x0000, 0x0000, 0x300C, 0x381C, 0x1C38, 0x0E70, 0x07E0, 0x03C0,
    0x03C0, 0x07E0, 0x0E70, 0x1C38, 0x381C, 0x300C, 0x0000, 0x0000,
}};

// 16x16 play triangle
static constexpr BitmapIcon16 kIconPlay16 = {{
    0x0000, 0x1000, 0x1800, 0x1C00, 0x1E00, 0x1F00, 0x1F80, 0x1FC0,
    0x1FC0, 0x1F80, 0x1F00, 0x1E00, 0x1C00, 0x1800, 0x1000, 0x0000,
}};

// 16x16 pause bars
static constexpr BitmapIcon16 kIconPause16 = {{
    0x0000, 0x3838, 0x3838, 0x3838, 0x3838, 0x3838, 0x3838, 0x3838,
    0x3838, 0x3838, 0x3838, 0x3838, 0x3838, 0x3838, 0x3838, 0x0000,
}};

// 16x16 microphone silhouette
static constexpr BitmapIcon16 kIconMic16 = {{
    0x03C0, 0x07E0, 0x07E0, 0x07E0, 0x07E0, 0x07E0, 0x03C0, 0x2004,
    0x2004, 0x1FF8, 0x07E0, 0x0180, 0x0180, 0x0180, 0x0FF0, 0x0000,
}};

// 16x16 Wi-Fi 3-arc signal icon
static constexpr BitmapIcon16 kIconWifi16 = {{
    0x0000, 0x0000, 0x07E0, 0x1FF8, 0x381C, 0x6006, 0x07E0, 0x0FF0,
    0x1818, 0x03C0, 0x07E0, 0x0000, 0x0180, 0x0180, 0x0000, 0x0000,
}};

// 20x20 bulb ON (solid) & OFF (outline)
static constexpr BitmapIcon20 kIconLightOn20 = {{
    0x07E00, 0x1FF80, 0x3FFC0, 0x7FFE0, 0x7FFE0, 0x7FFE0, 0x7FFE0, 0x3FFC0, 0x1FF80, 0x0FF00,
    0x0FF00, 0x0FF00, 0x07E00, 0x00000, 0x07E00, 0x07E00, 0x03C00, 0x00000, 0x00000, 0x00000,
}};

static constexpr BitmapIcon20 kIconLightOff20 = {{
    0x07E00, 0x18180, 0x20040, 0x40020, 0x40020, 0x40020, 0x40020, 0x20040, 0x18180, 0x08100,
    0x08100, 0x0FF00, 0x07E00, 0x00000, 0x07E00, 0x07E00, 0x03C00, 0x00000, 0x00000, 0x00000,
}};

// 20x20 fan blades
static constexpr BitmapIcon20 kIconFan20 = {{
    0x03C00, 0x07E00, 0x07E00, 0x07E00, 0x03C00, 0x01800, 0x781E0, 0xFC3F0, 0xFC3F0, 0x7FFF0,
    0x01800, 0x03C00, 0x07E00, 0x07E00, 0x07E00, 0x03C00, 0x00000, 0x00000, 0x00000, 0x00000,
}};

// 20x20 speaker + sound waves
static constexpr BitmapIcon20 kIconSpeaker20 = {{
    0x00C00, 0x01C00, 0x03C20, 0x07C10, 0x3FC48, 0x3FC24, 0x3FC24, 0x3FC24, 0x3FC48, 0x07C10,
    0x03C20, 0x01C00, 0x00C00, 0x00000, 0x00000, 0x00000, 0x00000, 0x00000, 0x00000, 0x00000,
}};

// 16x16 Crisp Line-Art Weather Icons (Sun, Cloud, Rain)
static constexpr BitmapIcon16 kIconSun16 = {{
    0x0000, 0x0180, 0x2184, 0x1008, 0x03C0, 0x0420, 0x0810, 0x6816,
    0x6816, 0x0810, 0x0420, 0x03C0, 0x1008, 0x2184, 0x0180, 0x0000,
}};

static constexpr BitmapIcon16 kIconCloud16 = {{
    0x0000, 0x0000, 0x0000, 0x0000, 0x0780, 0x0840, 0x1030, 0x2008,
    0x4004, 0x4004, 0x4004, 0x2008, 0x1FF0, 0x0000, 0x0000, 0x0000,
}};

static constexpr BitmapIcon16 kIconRain16 = {{
    0x0000, 0x0780, 0x0840, 0x1030, 0x2008, 0x4004, 0x4004, 0x2008,
    0x1FF0, 0x0000, 0x0888, 0x1110, 0x1110, 0x2220, 0x0000, 0x0000,
}};

// 20x20 Crisp Line-Art Sun & Cloud & Rain weather icons
static constexpr BitmapIcon20 kIconSun20 = {{
    0x00C00, 0x20C04, 0x10C08, 0x08010, 0x01E00, 0x02100, 0x04080, 0x08040, 0x68046, 0x68046,
    0x08040, 0x04080, 0x02100, 0x01E00, 0x08010, 0x10C08, 0x20C04, 0x00C00, 0x00000, 0x00000,
}};

static constexpr BitmapIcon20 kIconCloud20 = {{
    0x00000, 0x00000, 0x03E00, 0x04100, 0x08080, 0x100E0, 0x20010, 0x40008, 0x40008, 0x40008,
    0x40008, 0x20010, 0x1FFE0, 0x00000, 0x00000, 0x00000, 0x00000, 0x00000, 0x00000, 0x00000,
}};

static constexpr BitmapIcon20 kIconRain20 = {{
    0x03E00, 0x04100, 0x08080, 0x100E0, 0x20010, 0x40008, 0x40008, 0x20010, 0x1FFE0, 0x00000,
    0x10840, 0x21080, 0x42100, 0x00000, 0x10840, 0x21080, 0x00000, 0x00000, 0x00000, 0x00000,
}};

static constexpr BitmapIcon20 kIconMemoDoc20 = {{
    0x1FFF0, 0x10010, 0x10010, 0x17FD0, 0x10010, 0x17FD0, 0x10010, 0x17E10, 0x10010, 0x17C10,
    0x10010, 0x10010, 0x1FFF0, 0x00000, 0x00000, 0x00000, 0x00000, 0x00000, 0x00000, 0x00000,
}};

// Localize Home Assistant weather state tokens (e.g., "cloudy" -> "多雲")
inline const char* localizeWeatherState(const char* raw, bool isEn) {
  if (!raw || raw[0] == '\0' || strcmp(raw, "unknown") == 0 || strcmp(raw, "unavailable") == 0) {
    return isEn ? "--" : "同步中";
  }
  char low[32];
  size_t i = 0;
  for (; i + 1 < sizeof(low) && raw[i]; ++i) {
    low[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(raw[i])));
  }
  low[i] = '\0';

  if (isEn) return raw;
  if (strcmp(low, "sunny") == 0 || strcmp(low, "clear") == 0) return "晴朗";
  if (strcmp(low, "clear-night") == 0) return "晴夜";
  if (strcmp(low, "partlycloudy") == 0) return "多雲時晴";
  if (strcmp(low, "cloudy") == 0 || strcmp(low, "mostlycloudy") == 0) return "多雲";
  if (strcmp(low, "rainy") == 0) return "有雨";
  if (strcmp(low, "pouring") == 0) return "豪雨";
  if (strcmp(low, "lightning-rainy") == 0 || strcmp(low, "lightning") == 0) return "雷雨";
  if (strcmp(low, "fog") == 0) return "起霧";
  if (strcmp(low, "windy") == 0 || strcmp(low, "windy-variant") == 0) return "強風";
  if (strcmp(low, "snowy") == 0 || strcmp(low, "snowy-rainy") == 0) return "雨雪";
  if (strcmp(low, "hail") == 0) return "冰雹";
  return raw;
}

inline int weatherIconKind(const char* raw) {
  if (!raw) return 1;  // cloud
  char low[32];
  size_t i = 0;
  for (; i + 1 < sizeof(low) && raw[i]; ++i) {
    low[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(raw[i])));
  }
  low[i] = '\0';
  if (strstr(low, "rain") || strstr(low, "pour") || strstr(low, "light")) return 2;
  if (strstr(low, "sun") || strstr(low, "clear")) return 0;
  return 1;
}

inline int weatherIconKind(uint8_t wmoCode) {
  if (wmoCode <= 1u) return 0;   // sun
  if (wmoCode >= 51u) return 2;  // rain/storm
  return 1;                      // cloud
}

inline const BitmapIcon16& weatherIcon16(int kind) {
  return (kind == 0) ? kIconSun16 : ((kind == 2) ? kIconRain16 : kIconCloud16);
}

inline const BitmapIcon16& weatherIcon16(const char* raw) {
  return weatherIcon16(weatherIconKind(raw));
}

inline const BitmapIcon20& weatherIcon20(int kind) {
  return (kind == 0) ? kIconSun20 : ((kind == 2) ? kIconRain20 : kIconCloud20);
}

// Clip UTF-8 string to exact pixel limit using supplied width measurment callback, appending "..."
template <typename MeasureFn>
inline std::string clipTextUtf8(const char* src, int maxPx, MeasureFn measurePx) {
  if (!src || maxPx <= 0) return "";
  std::string s(src);
  if (measurePx(s.c_str()) <= maxPx) return s;
  const int ellW = measurePx("...");
  if (maxPx <= ellW) return "...";
  std::string out;
  size_t i = 0;
  while (i < s.size()) {
    unsigned char c = static_cast<unsigned char>(s[i]);
    size_t clen = 1;
    if ((c & 0xE0) == 0xC0) clen = 2;
    else if ((c & 0xF0) == 0xE0) clen = 3;
    else if ((c & 0xF8) == 0xF0) clen = 4;
    if (i + clen > s.size()) clen = s.size() - i;
    std::string cand = out + s.substr(i, clen) + "...";
    if (measurePx(cand.c_str()) > maxPx) break;
    out += s.substr(i, clen);
    i += clen;
  }
  return out + "...";
}

}  // namespace sticky_ui_theme
