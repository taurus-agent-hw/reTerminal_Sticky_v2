#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

namespace sticky_utf8 {

inline uint32_t nextUtf8(const char*& p) {
  const uint8_t c0 = static_cast<uint8_t>(*p);
  if (c0 == 0) return 0;
  if (c0 < 0x80u) {
    ++p;
    return c0;
  }
  uint32_t cp = '?';
  if ((c0 & 0xE0u) == 0xC0u && p[1]) {
    cp = ((c0 & 0x1Fu) << 6) | (static_cast<uint8_t>(p[1]) & 0x3Fu);
    p += 2;
  } else if ((c0 & 0xF0u) == 0xE0u && p[1] && p[2]) {
    cp = ((c0 & 0x0Fu) << 12) | ((static_cast<uint8_t>(p[1]) & 0x3Fu) << 6) |
         (static_cast<uint8_t>(p[2]) & 0x3Fu);
    p += 3;
  } else if ((c0 & 0xF8u) == 0xF0u && p[1] && p[2] && p[3]) {
    cp = ((c0 & 0x07u) << 18) | ((static_cast<uint8_t>(p[1]) & 0x3Fu) << 12) |
         ((static_cast<uint8_t>(p[2]) & 0x3Fu) << 6) | (static_cast<uint8_t>(p[3]) & 0x3Fu);
    p += 4;
  } else {
    ++p;
  }
  return cp;
}

inline std::string utf8Truncate(const std::string& s, const size_t maxBytes) {
  if (s.size() <= maxBytes) return s;
  size_t len = maxBytes;
  while (len > 0 && (static_cast<uint8_t>(s[len]) & 0xC0u) == 0x80u) {
    --len;
  }
  return s.substr(0, len);
}

inline std::string stripMarkdownAndTruncate(const std::string& s, const size_t maxBytes) {
  std::string out;
  out.reserve(std::min(maxBytes + 4, s.size()));
  for (size_t i = 0; i < s.size();) {
    const char ch = s[i];
    if (ch == '*' || ch == '#' || ch == '`') {
      ++i;
      continue;
    }
    const char mapped = (ch == '\n' || ch == '\r') ? ' ' : ch;
    const uint8_t b = static_cast<uint8_t>(mapped);
    size_t clen = 1;
    if ((b & 0xE0u) == 0xC0u) clen = 2;
    else if ((b & 0xF0u) == 0xE0u) clen = 3;
    else if ((b & 0xF8u) == 0xF0u) clen = 4;
    if (i + clen > s.size()) break;
    if (out.size() + clen > maxBytes) break;
    if (clen == 1) {
      out.push_back(mapped);
    } else {
      out.append(s, i, clen);
    }
    i += clen;
  }
  return out;
}

}  // namespace sticky_utf8
