#pragma once

// Zero-dependency ISO/IEC 18004 QR Code encoder (Versions 1..6, Byte mode, ECC Level L).
// Capacity: up to 134 UTF-8 bytes — tailored for Wi-Fi onboarding payloads like:
//   WIFI:T:WPA;S:<SSID>;P:<PASS>;H:<true|false>;;
// All math uses compact stack buffers (max 41x41 modules), zero heap allocation.

#include <cstdint>
#include <cstring>

namespace sticky_qr {

static constexpr int kMaxVersion = 6;
static constexpr int kMaxSize = 17 + 4 * kMaxVersion;  // 41

struct QrMatrix {
  int size = 0;
  uint8_t bits[(kMaxSize * kMaxSize + 7) / 8]{};

  bool get(int x, int y) const {
    if (x < 0 || y < 0 || x >= size || y >= size) return false;
    const int idx = y * size + x;
    return (bits[idx >> 3] & (1u << (idx & 7))) != 0;
  }

  void set(int x, int y, bool black) {
    if (x < 0 || y < 0 || x >= size || y >= size) return;
    const int idx = y * size + x;
    if (black) bits[idx >> 3] |= static_cast<uint8_t>(1u << (idx & 7));
    else bits[idx >> 3] &= static_cast<uint8_t>(~(1u << (idx & 7)));
  }
};

namespace detail {

struct VerSpec {
  uint8_t dataBytes;
  uint8_t ecBytes;  // Single block for Versions 1..5; 2 equal blocks for Version 6
  uint8_t blocks;
  uint8_t alignCenter;  // 0 for Version 1; otherwise single inner alignment center
};

// Exact ISO/IEC 18004 Table 9 specs for ECC Level L, Versions 1..6
static constexpr VerSpec kVerSpecs[kMaxVersion] = {
    {19, 7, 1, 0},    // V1: 21x21, max 17 payload bytes
    {34, 10, 1, 18},  // V2: 25x25, max 32 payload bytes
    {55, 15, 1, 22},  // V3: 29x29, max 53 payload bytes
    {80, 20, 1, 26},  // V4: 33x33, max 78 payload bytes
    {108, 26, 1, 30}, // V5: 37x37, max 106 payload bytes
    {136, 18, 2, 34}, // V6: 41x41, 2 blocks x (68 data + 18 ec), max 134 payload bytes
};

inline uint8_t gfMul(uint8_t a, uint8_t b) {
  uint8_t r = 0;
  for (int i = 0; i < 8; ++i) {
    if (b & 1u) r ^= a;
    const bool hi = (a & 0x80u) != 0;
    a = static_cast<uint8_t>(a << 1);
    if (hi) a ^= 0x1Du;  // x^8 + x^4 + x^3 + x^2 + 1 (0x11D)
    b >>= 1;
  }
  return r;
}

inline void rsComputeRemainder(const uint8_t* data, int dataLen, uint8_t* ecOut, int ecLen) {
  uint8_t gen[32]{};
  gen[ecLen - 1] = 1;
  uint8_t root = 1;
  for (int i = 0; i < ecLen; ++i) {
    for (int j = 0; j < ecLen; ++j) {
      gen[j] = gfMul(gen[j], root);
      if (j + 1 < ecLen) gen[j] ^= gen[j + 1];
    }
    root = gfMul(root, 0x02u);
  }
  std::memset(ecOut, 0, static_cast<size_t>(ecLen));
  for (int i = 0; i < dataLen; ++i) {
    const uint8_t factor = static_cast<uint8_t>(data[i] ^ ecOut[0]);
    std::memmove(ecOut, ecOut + 1, static_cast<size_t>(ecLen - 1));
    ecOut[ecLen - 1] = 0;
    for (int j = 0; j < ecLen; ++j) {
      ecOut[j] ^= gfMul(gen[j], factor);
    }
  }
}

inline uint16_t formatBitsEccL(int mask) {
  // ECC Level L = 01b -> 5-bit data = (0b01 << 3) | mask
  const uint16_t data = static_cast<uint16_t>((1u << 3) | (mask & 7));
  uint16_t rem = data;
  for (int i = 0; i < 10; ++i) {
    rem = static_cast<uint16_t>((rem << 1) ^ ((rem >> 9) * 0x537u));
  }
  return static_cast<uint16_t>(((data << 10) | rem) ^ 0x5412u);
}

inline void setFunc(QrMatrix& qr, QrMatrix& isFunc, int x, int y, bool black) {
  if (x < 0 || y < 0 || x >= qr.size || y >= qr.size) return;
  qr.set(x, y, black);
  isFunc.set(x, y, true);
}

inline void drawFinder(QrMatrix& qr, QrMatrix& isFunc, int cx, int cy) {
  for (int dy = -4; dy <= 4; ++dy) {
    for (int dx = -4; dx <= 4; ++dx) {
      const int adx = dx < 0 ? -dx : dx;
      const int ady = dy < 0 ? -dy : dy;
      const int dist = adx > ady ? adx : ady;
      setFunc(qr, isFunc, cx + dx, cy + dy, dist != 2 && dist != 4);
    }
  }
}

inline void drawAlignment(QrMatrix& qr, QrMatrix& isFunc, int cx, int cy) {
  for (int dy = -2; dy <= 2; ++dy) {
    for (int dx = -2; dx <= 2; ++dx) {
      const int adx = dx < 0 ? -dx : dx;
      const int ady = dy < 0 ? -dy : dy;
      const int dist = adx > ady ? adx : ady;
      setFunc(qr, isFunc, cx + dx, cy + dy, dist != 1);
    }
  }
}

inline void drawFormat(QrMatrix& qr, QrMatrix& isFunc, int mask) {
  const uint16_t bits = formatBitsEccL(mask);
  const int n = qr.size;
  for (int i = 0; i <= 5; ++i) setFunc(qr, isFunc, 8, i, ((bits >> i) & 1u) != 0);
  setFunc(qr, isFunc, 8, 7, ((bits >> 6) & 1u) != 0);
  setFunc(qr, isFunc, 8, 8, ((bits >> 7) & 1u) != 0);
  setFunc(qr, isFunc, 7, 8, ((bits >> 8) & 1u) != 0);
  for (int i = 9; i < 15; ++i) setFunc(qr, isFunc, 14 - i, 8, ((bits >> i) & 1u) != 0);

  for (int i = 0; i < 8; ++i) setFunc(qr, isFunc, n - 1 - i, 8, ((bits >> i) & 1u) != 0);
  for (int i = 8; i < 15; ++i) setFunc(qr, isFunc, 8, n - 15 + i, ((bits >> i) & 1u) != 0);
  setFunc(qr, isFunc, 8, n - 8, true);  // Dark module
}

inline bool maskPred(int mask, int x, int y) {
  switch (mask) {
    case 0: return ((x + y) % 2) == 0;
    case 1: return (y % 2) == 0;
    case 2: return (x % 3) == 0;
    case 3: return ((x + y) % 3) == 0;
    case 4: return (((y / 2) + (x / 3)) % 2) == 0;
    case 5: return (((x * y) % 2) + ((x * y) % 3)) == 0;
    case 6: return ((((x * y) % 2) + ((x * y) % 3)) % 2) == 0;
    default: return ((((x + y) % 2) + ((x * y) % 3)) % 2) == 0;
  }
}

inline int scorePenalty(const QrMatrix& qr) {
  const int n = qr.size;
  int pen = 0;
  // Adjacent same-color runs (rows & cols)
  for (int y = 0; y < n; ++y) {
    int run = 1;
    bool prev = qr.get(0, y);
    for (int x = 1; x < n; ++x) {
      bool cur = qr.get(x, y);
      if (cur == prev) {
        ++run;
        if (run == 5) pen += 3;
        else if (run > 5) pen += 1;
      } else {
        run = 1;
        prev = cur;
      }
    }
  }
  for (int x = 0; x < n; ++x) {
    int run = 1;
    bool prev = qr.get(x, 0);
    for (int y = 1; y < n; ++y) {
      bool cur = qr.get(x, y);
      if (cur == prev) {
        ++run;
        if (run == 5) pen += 3;
        else if (run > 5) pen += 1;
      } else {
        run = 1;
        prev = cur;
      }
    }
  }
  // 2x2 uniform blocks
  for (int y = 0; y < n - 1; ++y) {
    for (int x = 0; x < n - 1; ++x) {
      const bool c = qr.get(x, y);
      if (c == qr.get(x + 1, y) && c == qr.get(x, y + 1) && c == qr.get(x + 1, y + 1)) pen += 3;
    }
  }
  // Balance penalty
  int dark = 0;
  for (int y = 0; y < n; ++y) {
    for (int x = 0; x < n; ++x) {
      if (qr.get(x, y)) ++dark;
    }
  }
  const int total = n * n;
  int diff = dark * 20 - total * 10;
  if (diff < 0) diff = -diff;
  pen += (diff / total) * 10;
  return pen;
}

}  // namespace detail

inline bool encodeText(const char* text, QrMatrix& out) {
  if (!text) return false;
  const size_t len = std::strlen(text);
  int ver = 0;
  for (int v = 1; v <= kMaxVersion; ++v) {
    // Byte mode overhead: 4-bit mode + 8-bit count + 4-bit terminator = 2 bytes
    if (len + 2 <= detail::kVerSpecs[v - 1].dataBytes) {
      ver = v;
      break;
    }
  }
  if (ver == 0) return false;

  const auto& spec = detail::kVerSpecs[ver - 1];
  uint8_t dataBuf[136]{};
  int bitPos = 0;
  auto pushBits = [&](uint32_t val, int nBits) {
    for (int i = nBits - 1; i >= 0; --i) {
      if ((val >> i) & 1u) {
        dataBuf[bitPos >> 3] |= static_cast<uint8_t>(0x80u >> (bitPos & 7));
      }
      ++bitPos;
    }
  };

  pushBits(0x4u, 4);  // Byte mode
  pushBits(static_cast<uint32_t>(len), 8);
  for (size_t i = 0; i < len; ++i) {
    pushBits(static_cast<uint8_t>(text[i]), 8);
  }
  const int capBits = spec.dataBytes * 8;
  const int termBits = (capBits - bitPos < 4) ? (capBits - bitPos) : 4;
  pushBits(0, termBits);
  if (bitPos & 7) pushBits(0, 8 - (bitPos & 7));
  static constexpr uint8_t kPad[2] = {0xECu, 0x11u};
  int padIdx = 0;
  while (bitPos < capBits) {
    pushBits(kPad[padIdx & 1], 8);
    ++padIdx;
  }

  // Compute Reed-Solomon blocks and interleave
  uint8_t codewords[172]{};
  int cwLen = 0;
  const int blkData = spec.dataBytes / spec.blocks;
  uint8_t ecBlocks[2][32]{};
  for (int b = 0; b < spec.blocks; ++b) {
    detail::rsComputeRemainder(dataBuf + b * blkData, blkData, ecBlocks[b], spec.ecBytes);
  }
  for (int i = 0; i < blkData; ++i) {
    for (int b = 0; b < spec.blocks; ++b) {
      codewords[cwLen++] = dataBuf[b * blkData + i];
    }
  }
  for (int i = 0; i < spec.ecBytes; ++i) {
    for (int b = 0; b < spec.blocks; ++b) {
      codewords[cwLen++] = ecBlocks[b][i];
    }
  }

  // Place function patterns
  const int n = 17 + 4 * ver;
  QrMatrix base{};
  QrMatrix isFunc{};
  base.size = n;
  isFunc.size = n;

  for (int i = 0; i < n; ++i) {
    detail::setFunc(base, isFunc, 6, i, (i & 1) == 0);
    detail::setFunc(base, isFunc, i, 6, (i & 1) == 0);
  }
  detail::drawFinder(base, isFunc, 3, 3);
  detail::drawFinder(base, isFunc, n - 4, 3);
  detail::drawFinder(base, isFunc, 3, n - 4);
  if (spec.alignCenter > 0) {
    detail::drawAlignment(base, isFunc, spec.alignCenter, spec.alignCenter);
  }
  detail::drawFormat(base, isFunc, 0);  // Reserve format modules

  // Place data & ECC bits in standard upward/downward zigzag
  int bitIdx = 0;
  const int totalBits = cwLen * 8;
  for (int right = n - 1; right >= 1; right -= 2) {
    if (right == 6) right = 5;
    for (int vert = 0; vert < n; ++vert) {
      const int y = (((right + 1) & 2) == 0) ? (n - 1 - vert) : vert;
      for (int j = 0; j < 2; ++j) {
        const int x = right - j;
        if (!isFunc.get(x, y)) {
          bool dark = false;
          if (bitIdx < totalBits) {
            dark = ((codewords[bitIdx >> 3] >> (7 - (bitIdx & 7))) & 1u) != 0;
            ++bitIdx;
          }
          base.set(x, y, dark);
        }
      }
    }
  }

  // Select optimal mask (0..7)
  int bestScore = 0x7FFFFFFF;
  out.size = n;
  for (int m = 0; m < 8; ++m) {
    QrMatrix cand = base;
    for (int y = 0; y < n; ++y) {
      for (int x = 0; x < n; ++x) {
        if (!isFunc.get(x, y) && detail::maskPred(m, x, y)) {
          cand.set(x, y, !cand.get(x, y));
        }
      }
    }
    detail::drawFormat(cand, isFunc, m);
    const int sc = detail::scorePenalty(cand);
    if (sc < bestScore) {
      bestScore = sc;
      out = cand;
    }
  }
  return true;
}

}  // namespace sticky_qr
